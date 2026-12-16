/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_ENGINE_INTERNAL_H
#define POWERPAGE_ENGINE_INTERNAL_H

// Shared by the engine's .cpp files: MuPDF contexts, error handling, the
// Document's private state. Never included by the app.
//
// Error handling: MuPDF reports errors with setjmp/longjmp (fz_try). A
// longjmp across C++ frames that own objects with destructors is undefined,
// so MuPDF calls are made only inside Mu(ctx, lambda) with a lambda that
// does nothing but call MuPDF (no C++ objects with destructors in it). Mu()
// turns a MuPDF error into a MuError exception, and everything else is
// ordinary C++ with RAII.

#include <cstdint>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/stat.h>

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

#include "Engine.h"


struct Pix;		// Leptonica's image


#define PP_MUPDF_VERSION (FZ_VERSION_MAJOR * 10000 + FZ_VERSION_MINOR * 100 \
	+ FZ_VERSION_PATCH)


namespace pp {


struct MuError : std::runtime_error {
	MuError(int code, const std::string& message)
		: std::runtime_error(message), code(code) {}
	int code;
};


// The context for the calling thread: a clone of one process-wide base
// context (shared store, fonts and locks), made on first use and dropped
// when the thread ends.
fz_context* ThreadContext();


template<typename F>
inline void
Mu(fz_context* ctx, F&& f)
{
	int code = 0;
	bool failed = false;
	std::string message;
	fz_try(ctx)
		f();
	fz_catch(ctx) {
		failed = true;
		code = fz_caught(ctx);
		message = fz_caught_message(ctx);
#if PP_MUPDF_VERSION >= 12400
		// Newer MuPDF wants every caught error reported or ignored; the
		// exception carries it on.
		fz_ignore_error(ctx);
#endif
	}
	if (failed)
		throw MuError(code, message);
}


// Turns an exception from the engine's own code into a Status.
Status StatusFromException(const std::exception& error,
	StatusCode fallback = kStatusError);


// RAII holders for MuPDF objects (drop with the thread's context).
template<typename T, void (*Drop)(fz_context*, T*)>
class MuRef {
public:
						MuRef(T* object = nullptr) : fObject(object) {}
						~MuRef() { Reset(); }
						MuRef(MuRef&& other) : fObject(other.fObject)
							{ other.fObject = nullptr; }
						MuRef(const MuRef&) = delete;
			MuRef&		operator=(const MuRef&) = delete;
			MuRef&		operator=(MuRef&& other)
						{
							if (this != &other) {
								Reset();
								fObject = other.fObject;
								other.fObject = nullptr;
							}
							return *this;
						}

			void		Reset(T* object = nullptr)
						{
							if (fObject != nullptr)
								Drop(ThreadContext(), fObject);
							fObject = object;
						}
			T*			Get() const { return fObject; }
			T*			operator->() const { return fObject; }
			T**			Out() { Reset(); return &fObject; }
			T*			Release()
						{ T* object = fObject; fObject = nullptr; return object; }
			explicit	operator bool() const { return fObject != nullptr; }

private:
			T*			fObject;
};

typedef MuRef<fz_page, fz_drop_page> PageRef;
typedef MuRef<fz_pixmap, fz_drop_pixmap> PixmapRef;
typedef MuRef<fz_buffer, fz_drop_buffer> BufferRef;
typedef MuRef<fz_display_list, fz_drop_display_list> DisplayListRef;
typedef MuRef<fz_stext_page, fz_drop_stext_page> STextRef;
typedef MuRef<fz_image, fz_drop_image> ImageRef;
typedef MuRef<fz_device, fz_drop_device> DeviceRef;
typedef MuRef<pdf_obj, pdf_drop_obj> ObjRef;
typedef MuRef<fz_document, fz_drop_document> FzDocumentRef;


// #pragma mark - Document::Impl


struct Document::Impl {
								Impl();
								~Impl();

	mutable std::recursive_mutex lock;
	pdf_document*				pdf = nullptr;
	std::string					path;
	std::string					password;
	bool						modified = false;
	uint64_t					revision = 1;
	std::vector<uint64_t>		pageRevisions;

			bool				ValidPage(int page) const;
	// Bumps the document's and these pages' revisions, marks it modified.
			void				Touch(int page);
			void				TouchAll();
	// After a page count change: revisions for every page, all new.
			void				ResetPageRevisions();

	// Caller holds the lock. Throws MuError.
			fz_page*			LoadPage(fz_context* ctx, int page) const;
			pdf_obj*			PageObject(fz_context* ctx, int page) const;
	// The structured text of a page (preserving images if asked).
			fz_stext_page*		LoadText(fz_context* ctx, int page,
									bool images = false) const;
	// Page space (as displayed) to PDF user space and back.
			fz_matrix			PageToUser(fz_context* ctx, int page) const;
			fz_rect				PageBounds(fz_context* ctx, int page) const;
};


// #pragma mark - Pixels


// An 8-bit grey or RGB raster, the engine's working format for scans.
struct Raster {
	int width = 0;
	int height = 0;
	int channels = 1;				// 1 = grey, 3 = RGB
	float dpi = 0;					// what RenderRaster() rendered at
	std::vector<uint8_t> data;		// rows top to bottom, no padding

	uint8_t* Row(int y) { return data.data() + (size_t)y * width * channels; }
	const uint8_t* Row(int y) const
		{ return data.data() + (size_t)y * width * channels; }
};

// Renders a page (as displayed) at dpi into a grey or RGB raster; at a
// lower one (raster.dpi) if that would take over 1 << 28 pixels.
Raster RenderRaster(fz_context* ctx, const Document::Impl& impl, int page,
	float dpi, bool grey);
// What RenderRaster() can leave out, for recognition (OcrOptions' ignore
// options).
enum {
	kRenderNoText		= 1 << 0,	// the page's own text
	kRenderNoComments	= 1 << 1,	// annotations other than form fields
	kRenderNoFormFields	= 1 << 2	// widget annotations
};
Raster RenderRaster(fz_context* ctx, const Document::Impl& impl, int page,
	float dpi, bool grey, int omit);

// Converts any MuPDF pixmap to a grey (channels 1) or RGB raster, dropping
// alpha (composited on white).
Raster RasterFromPixmap(fz_context* ctx, fz_pixmap* pixmap, bool grey);

// Inverse-maps every output pixel through "inverse" (output pixel centre ->
// source pixel coordinates) with bilinear filtering; outside the source is
// white.
Raster ResampleAffine(const Raster& source, int width, int height,
	fz_matrix inverse);


// #pragma mark - Leptonica and Tesseract


// A Leptonica image (8-bit grey or 32-bit RGB) from a raster; free it with
// pixDestroy().
::Pix* PixFromRaster(const Raster& raster);

// Checks that the tessdata folder (empty = DefaultTessdataDir()) has these
// languages; sets _dir to the folder to use.
Status FindTessdata(const std::string& requested,
	const std::vector<std::string>& languages, std::string* _dir);

// What OcrPage() would write to the page, without writing it; the page
// is left as it is (fixPage is taken as false).
struct OcrPageContent;
Status RecognisePageContent(const Document& document, int page,
	const OcrOptions& options, OcrPageContent* _content);

// Orientation of a raster with Tesseract's OSD.
Status DetectOrientationOfRaster(const Raster& raster, int dpi,
	OrientationResult* _result);

// The resolution a scanned page was scanned at: the pixels per inch of the
// image covering it, as placed; 0 when the page is not one image.
int PageImageDpi(fz_context* ctx, const Document::Impl& impl, int page);

// Skew of a grey raster: Leptonica's sweep-and-search and our own
// projection-profile method (for comparison; tests).
Status DetectSkewOfRaster(const Raster& raster, SkewResult* _result);
float ProjectionProfileSkew(const Raster& grey, float range, float* _score);


// #pragma mark - Text layer


struct OcrWord {
	std::string text;				// UTF-8, no spaces
	// Page space (as displayed), points: the word's upright box, turned by
	// angle (degrees, clockwise) about its centre to lie on the page. The
	// angle is 0 unless the page was recognised straightened but left
	// crooked (OcrOptions::fixPage false).
	RectF box;
	float angle = 0;
	int line = 0;					// words with the same line id share a line
	float confidence = 0;			// 0..100
	// Tesseract's measures of the word's line, points: how far the box's
	// bottom lies below the baseline, and the height of capitals and
	// ascenders above it. capHeight 0: not known, guessed from the boxes.
	float descent = 0;
	float capHeight = 0;
	bool bold = false;				// thick strokes for capHeight
};

// What recognition found on a page, for WriteOcrOutput().
struct OcrPageContent {
	std::vector<OcrWord> words;
	// Picture regions (Tesseract's image blocks), page space, upright boxes
	// turned by angle like the words.
	std::vector<RectF> pictures;
	float angle = 0;
};

// Name the OCR layer's font carries (/Name), how GetPageText() tells OCR
// text from the page's own.
extern const char* const kOcrFontName;

// Resource names of the fonts PowerPage's OCR output uses start with this.
extern const char* const kOcrFontPrefix;

// Removes PowerPage's OCR layer, or any other OCR output (OcrOutput.cpp),
// from a page, if it has one, giving back the page as it was before. Returns
// true if it did.
bool RemoveOcrLayer(fz_context* ctx, Document::Impl& impl, int page);
// Adds an invisible text layer with these words (after removing any old
// one). The page's own content is left as it is.
void AddOcrLayer(fz_context* ctx, Document::Impl& impl, int page,
	const std::vector<OcrWord>& words);
// Writes recognition's result to the page as the output type asks:
// kOcrSearchableImage = AddOcrLayer(); the others change what the page
// shows (OcrOutput in Engine.h, OcrOutput.cpp). Replaces an earlier OCR
// result of any type. The caller marks the page changed (Impl::Touch).
Status WriteOcrOutput(fz_context* ctx, Document::Impl& impl, int page,
	const OcrPageContent& content, OcrOutput output);

// Puts "before" in front of the page's content streams and "after" behind
// them, marked as PowerPage's OCR output for RemoveOcrLayer(). "before"
// starts with q, "after" with Q, so that the page's content can't change
// the graphics state the output is drawn with.
void AddOcrStreams(fz_context* ctx, Document::Impl& impl, int page,
	const std::string& before, const std::string& after);

// How a line of OCR words lies on the page: the line's directions (unit
// vectors, page space: u along it, v down across it, turned clockwise by
// the words' angle) and its extent along v. Coordinates "along" and
// "across" are a point's projections on u and v.
struct OcrLineFrame {
	fz_point u;
	fz_point v;
	float top = 0;
	float bottom = 0;
};
struct OcrSpan {
	float left, right;				// along
	float top, bottom;				// across
};
// The frame of each line id of these words.
std::map<int, OcrLineFrame> OcrLineFrames(const std::vector<OcrWord>& words);
// Where a word lies in its line's frame.
OcrSpan OcrWordSpan(const OcrWord& word, const OcrLineFrame& frame);
// The page point at these frame coordinates.
fz_point OcrFramePoint(const OcrLineFrame& frame, float along, float across);
// A number for a content stream: at most 3 decimals, no trailing zeros.
std::string PdfNumber(float value);

// Gives the page a Resources dictionary of its own (a shallow copy of an
// inherited or shared one), and the same for its sub-dictionary "key"
// (Font, XObject), so that changes don't leak into other pages. Returns
// that sub-dictionary.
pdf_obj* OwnResourceDict(fz_context* ctx, pdf_document* pdf, pdf_obj* page,
	pdf_obj* key);
// Appends (or prepends) a stream to the page's Contents. Returns its
// indirect reference (borrowed).
pdf_obj* AddContentStream(fz_context* ctx, pdf_document* pdf, pdf_obj* page,
	const std::string& data, bool prepend);


// #pragma mark - Small helpers


// A regular file: not a folder, a device or a FIFO, which would be read
// forever.
inline bool
FileExists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

// Renames a freshly written temporary file over path, synced first and with
// the old file's permissions; removes the temporary if that fails.
bool ReplaceFile(const std::string& temporary, const std::string& path);


inline RectF
ToRectF(fz_rect r)
{
	RectF out;
	out.left = r.x0;
	out.top = r.y0;
	out.right = r.x1;
	out.bottom = r.y1;
	return out;
}


inline fz_rect
ToFzRect(const RectF& r)
{
	return fz_make_rect(r.left, r.top, r.right, r.bottom);
}


// Appends a code point as UTF-8.
void AppendUtf8(std::string& out, int codePoint);
// Splits UTF-8 into code points (invalid bytes become U+FFFD).
std::vector<int> DecodeUtf8(const std::string& text);


}	// namespace pp


#endif	// POWERPAGE_ENGINE_INTERNAL_H
