/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_ENGINE_H
#define POWERPAGE_ENGINE_H

// The PowerPage engine API: everything the app needs from the PDF engine
// (MuPDF), OCR (Tesseract + Leptonica) and the page clean-up tools
// (orientation, deskew). Portable C++17, no BeAPI types, so it builds and
// is tested on any host. The app (src/app) talks to the engine only through
// this header; MuPDF/Tesseract types never appear here.
//
// Conventions used throughout:
// - Page indexes are 0-based. The UI shows them 1-based.
// - Lengths are PDF points (1/72 inch) unless named otherwise.
// - Page coordinates: origin top-left of the page AS DISPLAYED, i.e. after
//   the page's own rotation (/Rotate) is applied, x to the right, y down.
//   PageSize(), text boxes, search hits and RenderPage() all use this space,
//   so a hit rectangle times the render scale is a pixel rectangle in the
//   rendered bitmap.
// - Angles are degrees, positive = clockwise as seen on screen.
// - Pixels: Bitmap holds 32-bit pixels 0xAARRGGBB, which is B_RGBA32's
//   memory layout (bytes B, G, R, A) on little-endian machines, rows top to
//   bottom, no padding. Rendered pages are opaque (A = 255).
// - Threads: a Document may be used from several threads at once. Every
//   method takes the document's own lock; long operations (OcrDocument,
//   AutoStraighten) take it per page, so rendering keeps going while they
//   run. Revision()/PageRevision() let the app's render cache notice
//   changes made by another thread.
// - Long operations take a ProgressFunc and stop soon after it returns
//   false; they then return kStatusCancelled, keeping the pages already
//   done.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>


namespace pp {


// #pragma mark - Status


enum StatusCode {
	kStatusOk = 0,
	kStatusError,				// anything not covered below
	kStatusBadValue,			// an argument is out of range
	kStatusNotFound,			// file, page or language not found
	kStatusIOError,				// read or write failed
	kStatusFormatError,			// not a PDF/image, or damaged beyond repair
	kStatusNeedsPassword,		// encrypted; Open() again with a password
	kStatusWrongPassword,
	kStatusNoMemory,
	kStatusCancelled,			// the ProgressFunc returned false
	kStatusUnsupported,			// this build can't do it (e.g. no OCR)
	kStatusOcrUnavailable,		// OCR engine or tessdata missing
	kStatusLanguageMissing		// a requested OCR language isn't installed
};


// A status code plus a message for the user, in plain words ("The file
// is not a PDF document."), never an engine stack trace.
class Status {
public:
								Status() : fCode(kStatusOk) {}
								Status(StatusCode code,
									const std::string& message = "")
									: fCode(code), fMessage(message) {}

			bool				Ok() const { return fCode == kStatusOk; }
			StatusCode			Code() const { return fCode; }
			// The message given, or a generic one for the code.
			std::string			Message() const;

private:
			StatusCode			fCode;
			std::string			fMessage;
};

// A generic message for a code, e.g. "The operation was cancelled."
const char* StatusCodeString(StatusCode code);


// #pragma mark - Basic types


struct SizeF {
	float width = 0;
	float height = 0;
};

struct RectF {
	float left = 0;
	float top = 0;
	float right = 0;
	float bottom = 0;

	float Width() const { return right - left; }
	float Height() const { return bottom - top; }
};

struct Bitmap {
	int width = 0;
	int height = 0;
	std::vector<uint32_t> pixels;	// width * height, 0xAARRGGBB
};

// Called with done/total units and a short stage label for the progress
// window ("Recognising page 3 of 12"). Return false to cancel. May be
// called from the worker thread that runs the operation; must not block.
typedef std::function<bool(int done, int total, const std::string& stage)>
	ProgressFunc;


// #pragma mark - Document content


struct OutlineItem {
	std::string title;
	int page = -1;					// -1: no destination in this document
	std::vector<OutlineItem> children;
};

struct TextWord {
	std::string text;				// UTF-8
	RectF box;
	bool fromOcr = false;			// from PowerPage's OCR text layer
};

struct TextLine {
	std::vector<TextWord> words;	// in reading order
	RectF box;
};

struct PageText {
	std::vector<TextLine> lines;	// in reading order
};

struct SearchOptions {
	bool caseSensitive = false;
	bool wholeWords = false;
	int maxHits = 1000;				// stop after this many, 0 = no limit
};

struct SearchHit {
	int page = -1;
	// One rectangle per line the match covers.
	std::vector<RectF> boxes;
};

struct RenderOptions {
	// Rotation added to the page's own, for "rotate view" (0/90/180/270);
	// the bitmap and the coordinates are rotated accordingly.
	int extraRotation = 0;
	// Render only this part of the page, in points in the rendered
	// (displayed) space: after the page's own rotation AND extraRotation,
	// origin top left; the bitmap then covers just this rectangle, i.e.
	// it is the whole render's pixels from clip * scale. Empty = the whole
	// page. For the visible part at high zoom.
	RectF clip;
	bool annotations = true;
	// Set by another thread to abandon the render (returns kStatusCancelled).
	const volatile bool* cancel = nullptr;
};

struct SaveOptions {
	// Write only the changes after the original bytes (fast, keeps
	// signatures valid). Ignored for a new document or a Save As to
	// another file when the engine can't do it there.
	bool incremental = false;
	// Drop unused objects and compress streams (smaller file).
	bool garbageCollect = true;
};


// #pragma mark - Document


class Document {
public:
								~Document();

	// Opens a PDF. With an encrypted file, returns kStatusNeedsPassword
	// first; call again with the password.
	static	Status				Open(const std::string& path,
									std::unique_ptr<Document>* _document,
									const std::string& password = "");
	// A new, unsaved document with one page per image (PNG, JPEG, TIFF,
	// BMP...), each page the image's size at its resolution (72 dpi if it
	// has none). "Create PDF from images" and drops of images.
	static	Status				CreateFromImages(
									const std::vector<std::string>& paths,
									std::unique_ptr<Document>* _document);

	// The file it was opened from or last saved to; empty for a new one.
			std::string			Path() const;
			std::string			Title() const;	// metadata, may be empty
			bool				IsModified() const;

			Status				Save(const SaveOptions& options
									= SaveOptions());
			// Writes to another file; afterwards Path() is that file.
			Status				SaveAs(const std::string& path,
									const SaveOptions& options
										= SaveOptions());

	// Increases on any change to the document; PageRevision() on a change
	// to that page (rotation, straightening, OCR text, its image).
			uint64_t			Revision() const;
			uint64_t			PageRevision(int page) const;

	// Pages

			int					PageCount() const;
	// Size as displayed (its own rotation applied), in points.
			Status				PageSize(int page, SizeF* _size) const;
	// The page's own rotation (/Rotate): 0, 90, 180 or 270.
			int					PageRotation(int page) const;
	// Sets it absolutely (any multiple of 90; normalised to 0..270).
			Status				SetPageRotation(int page, int degrees);
	// Adds delta (a multiple of 90) to each page's rotation.
			Status				RotatePages(const std::vector<int>& pages,
									int delta);

	// Moves one page so that it ends up at index "to".
			Status				MovePage(int from, int to);
			Status				DeletePages(const std::vector<int>& pages);
	// A new, unsaved document with copies of these pages of source, in
	// this order ("Create a new document" in the OCR dialog).
	static	Status				CreateFromPages(const Document& source,
									const std::vector<int>& pages,
									std::unique_ptr<Document>* _document);
	// Inserts a page made from an image before index (PageCount() =
	// append).
			Status				InsertImagePage(int index,
									const std::string& imagePath);

	// Rendering

	// scale = pixels per point (1.0 = 72 dpi, 96/72 = 100 % on a 96 dpi
	// screen). The bitmap is ceil(size * scale) of the (clipped) page.
			Status				RenderPage(int page, float scale,
									Bitmap* _bitmap,
									const RenderOptions& options
										= RenderOptions()) const;
	// The whole page fitted inside maxSize x maxSize pixels.
			Status				RenderThumbnail(int page, int maxSize,
									Bitmap* _bitmap) const;

	// Structure and text

			Status				GetOutline(
									std::vector<OutlineItem>* _items) const;
	// The page's text: its own text plus PowerPage's OCR layer.
			Status				GetPageText(int page, PageText* _text) const;
	// True if the page has any text (own or OCR) - "skip pages that already
	// have text".
			bool				PageHasText(int page) const;
	// Searches pages [firstPage, end) and wraps round to the start; hits come
	// in document order starting at firstPage.
			Status				Search(const std::string& query,
									const SearchOptions& options,
									std::vector<SearchHit>* _hits,
									int firstPage = 0,
									ProgressFunc progress = nullptr) const;

	// For the engine implementation only.
			struct Impl;
			Impl*				GetImpl() const { return fImpl.get(); }

private:
								Document();
								Document(const Document&) = delete;
			Document&			operator=(const Document&) = delete;

			std::unique_ptr<Impl> fImpl;
};


// #pragma mark - OCR


enum OcrOutput {
	// Keep the page as it is and add invisible text over it (default):
	// searchable and selectable, nothing visible changes.
	kOcrSearchableImage = 0,
	// Put the recognised text on the page as visible, real text and white
	// out the parts of the scan it came from; pictures stay as they are.
	kOcrEditableText,
	// Replace the page by new content: the recognised text and the
	// pictures cut from the scan, on white (cleans up a scanned page).
	kOcrFinePageContent
};

struct OcrOptions {
	// Tesseract language codes, e.g. {"eng", "deu"}; must be installed.
	std::vector<std::string> languages = {"eng"};
	// The page is rendered at this resolution; 0 = automatic: a scanned
	// page's own image resolution (kept within 200..600), else 300.
	int dpi = 300;
	bool skipPagesWithText = true;	// PageHasText() pages are left alone
	// Find the skew and the orientation (DetectSkew, DetectOrientation) and
	// recognise a corrected copy of the page.
	bool detectSkew = false;
	bool detectRotation = false;
	// Also apply what was detected to the page itself (StraightenPage,
	// /Rotate). When false the page stays as it is and the text is placed
	// on it at the page's own angle.
	bool fixPage = true;
	// Leave out of what is recognised: the page's own (born-digital) text,
	// its annotations (comments), its form fields.
	bool ignoreExistingText = false;
	bool ignoreComments = false;
	bool ignoreFormFields = false;
	OcrOutput output = kOcrSearchableImage;
	// Where the *.traineddata files are; empty = DefaultTessdataDir().
	std::string tessdataDir;
};

struct OcrPageResult {
	int page = -1;
	bool skipped = false;			// had text already
	int words = 0;
	float meanConfidence = 0;		// 0..100, Tesseract's mean word confidence
	int rotationApplied = 0;		// by straightenFirst
	float skewApplied = 0;
};

// Is OCR built in (and is Tesseract's library usable)? The UI greys out its
// OCR commands when not.
bool OcrAvailable();
// The tessdata folder found on this system ($TESSDATA_PREFIX, then the
// platform's usual places); empty if none.
std::string DefaultTessdataDir();
// Installed languages in a tessdata folder (codes, sorted; "osd" excluded).
Status AvailableOcrLanguages(const std::string& tessdataDir,
	std::vector<std::string>* _languages);
// Human name for a code, "eng" -> "English"; the code itself if unknown.
std::string OcrLanguageName(const std::string& code);

// Recognises one page and adds the text layer to it. Replaces any OCR layer
// PowerPage added before.
Status OcrPage(Document& document, int page, const OcrOptions& options,
	ProgressFunc progress, OcrPageResult* _result);
// The same for several pages (in the order given); results per page.
Status OcrDocument(Document& document, const std::vector<int>& pages,
	const OcrOptions& options, ProgressFunc progress,
	std::vector<OcrPageResult>* _results);


// #pragma mark - Orientation and straightening


struct OrientationResult {
	// Clockwise rotation that makes the page upright: 0, 90, 180, 270.
	int degrees = 0;
	float confidence = 0;			// 0..1; below ~0.5 treat as unknown
};

struct SkewResult {
	// The angle to pass to StraightenPage() to level the text lines,
	// typically within +-15 degrees.
	float degrees = 0;
	float confidence = 0;			// 0..1
};

Status DetectOrientation(const Document& document, int page,
	OrientationResult* _result);
Status DetectSkew(const Document& document, int page, SkewResult* _result);

// Rotates the page's content by degrees (clockwise) about the page centre,
// keeping the page size; corners the content leaves become white. Meant for
// scanned pages (a page that is one image); on other pages the content is
// transformed as is. A multiple of 90 should use RotatePages() instead.
Status StraightenPage(Document& document, int page, float degrees);

struct AutoStraightenOptions {
	bool fixOrientation = true;		// apply DetectOrientation() (as /Rotate)
	bool fixSkew = true;			// apply DetectSkew()
	float minSkew = 0.1f;			// smaller angles are left alone
	float maxSkew = 15.0f;			// larger ones are treated as a misdetection
	float minConfidence = 0.5f;		// below it, the page is left alone
	bool onlyImagePages = true;		// leave born-digital pages alone
};

struct StraightenResult {
	int page = -1;
	int rotationApplied = 0;		// 0 if none
	float skewApplied = 0;			// 0 if none
	bool skipped = false;			// not an image page / low confidence
};

Status AutoStraighten(Document& document, const std::vector<int>& pages,
	const AutoStraightenOptions& options, ProgressFunc progress,
	std::vector<StraightenResult>* _results);


// #pragma mark - Engine information


// E.g. "MuPDF 1.20.3, Tesseract 5.3.4"; "stub" for the placeholder engine.
std::string EngineDescription();


}	// namespace pp


#endif	// POWERPAGE_ENGINE_H
