/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Text recognition with Tesseract: finding tessdata, recognising a page
// (or an upright, level copy of it) and handing its words and pictures to
// WriteOcrOutput(); orientation with Tesseract's OSD; engine information.
//
// Built with PP_NO_TESSERACT (where only an old Tesseract exists, e.g.
// HaikuPorts' 3.05), recognition and orientation return
// kStatusOcrUnavailable and the rest of the engine works as usual.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <dirent.h>
#include <memory>
#include <sys/stat.h>

#if defined(__HAIKU__)
#include <FindDirectory.h>
#endif

#include <leptonica/allheaders.h>
#ifndef PP_NO_TESSERACT
#include <tesseract/baseapi.h>
#include <tesseract/ocrclass.h>
#include <tesseract/resultiterator.h>
#endif


namespace pp {


namespace {


bool
IsDirectory(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}


std::vector<std::string>
TrainedDataIn(const std::string& dir)
{
	std::vector<std::string> codes;
	DIR* d = opendir(dir.c_str());
	if (d == nullptr)
		return codes;
	static const std::string kSuffix = ".traineddata";
	while (dirent* entry = readdir(d)) {
		std::string name = entry->d_name;
		if (name.size() > kSuffix.size()
			&& name.compare(name.size() - kSuffix.size(), kSuffix.size(),
				kSuffix) == 0)
			codes.push_back(name.substr(0, name.size() - kSuffix.size()));
	}
	closedir(d);
	std::sort(codes.begin(), codes.end());
	return codes;
}


// Where tessdata may be, in order. TESSDATA_PREFIX first (Tesseract 4+
// takes it as the tessdata folder itself; older setups pointed at its
// parent), then an AppImage's or a Haiku package's own copy, then each
// platform's usual places.
std::vector<std::string>
TessdataCandidates()
{
	std::vector<std::string> dirs;
	if (const char* prefix = getenv("TESSDATA_PREFIX")) {
		if (prefix[0] != '\0') {
			std::string p = prefix;
			while (p.size() > 1 && p.back() == '/')
				p.pop_back();
			dirs.push_back(p);
			dirs.push_back(p + "/tessdata");
		}
	}
	if (const char* appdir = getenv("APPDIR")) {
		if (appdir[0] != '\0') {
			std::string a = appdir;
			dirs.push_back(a + "/usr/share/tessdata");
			dirs.push_back(a + "/usr/share/tesseract-ocr/5/tessdata");
		}
	}
#if defined(__HAIKU__)
	// The package's own English and orientation data
	// (data/PowerPage/tessdata), wherever the package is installed.
	char bundled[B_PATH_NAME_LENGTH];
	if (find_path(B_APP_IMAGE_SYMBOL, B_FIND_PATH_DATA_DIRECTORY,
			"PowerPage/tessdata", bundled, sizeof(bundled)) == B_OK)
		dirs.push_back(bundled);
	dirs.push_back("/boot/home/config/non-packaged/data/tessdata");
	dirs.push_back("/boot/home/config/data/tessdata");
	dirs.push_back("/boot/system/non-packaged/data/tessdata");
	dirs.push_back("/boot/system/data/tessdata");
#endif
	dirs.push_back("/usr/share/tesseract-ocr/5/tessdata");
	dirs.push_back("/usr/share/tesseract-ocr/4.00/tessdata");
	dirs.push_back("/usr/share/tessdata");
	dirs.push_back("/usr/local/share/tessdata");
	dirs.push_back("/usr/local/share/tesseract-ocr/5/tessdata");
	dirs.push_back("/usr/share/tesseract/tessdata");
	dirs.push_back("/opt/homebrew/share/tessdata");
	return dirs;
}


struct PixDeleter {
	void operator()(PIX* pix) const { pixDestroy(&pix); }
};
typedef std::unique_ptr<PIX, PixDeleter> PixPtr;


// Strokes thicker than this part of the capitals' height are bold: on the
// test scans (200 and 300 dpi) regular words measure 0.10-0.21 (short ones
// highest), bold ones 0.23-0.30.
const float kBoldStroke = 0.22f;


// How thick a word's strokes are, pixels: the median length of the black
// runs along the rows of its box in a 1-bit image (mostly crossing stems).
float
StrokeWidth(PIX* binary, int left, int top, int right, int bottom)
{
	int width = pixGetWidth(binary);
	left = std::max(left, 0);
	right = std::min(right, width);
	top = std::max(top, 0);
	bottom = std::min(bottom, (int)pixGetHeight(binary));
	std::vector<int> runs;
	for (int y = top; y < bottom; y++) {
		l_uint32* row = pixGetData(binary) + y * pixGetWpl(binary);
		int run = 0;
		for (int x = left; x <= right; x++) {
			if (x < right && GET_DATA_BIT(row, x))
				run++;
			else if (run > 0) {
				runs.push_back(run);
				run = 0;
			}
		}
	}
	if (runs.empty())
		return 0;
	std::nth_element(runs.begin(), runs.begin() + runs.size() / 2,
		runs.end());
	return runs[runs.size() / 2];
}


#ifndef PP_NO_TESSERACT


struct TessDeleter {
	void operator()(tesseract::TessBaseAPI* api) const
	{
		api->End();
		delete api;
	}
};
typedef std::unique_ptr<tesseract::TessBaseAPI, TessDeleter> TessPtr;


std::string
JoinLanguages(const std::vector<std::string>& languages)
{
	std::string joined;
	for (const std::string& code : languages) {
		if (!joined.empty())
			joined += "+";
		joined += code;
	}
	return joined;
}


Status
InitTesseract(const std::string& dir, const std::string& languages,
	TessPtr* _api)
{
	// Leptonica's too: Tesseract's start and its layout analysis ask it for
	// debug fonts and PNGs, which a build without TIFF and PNG (Renku's)
	// reports as errors.
	setMsgSeverity(L_SEVERITY_NONE);
	TessPtr api(new tesseract::TessBaseAPI);
	// osd is legacy-only: asking it for LSTM prints an error before the
	// fallback below.
	tesseract::OcrEngineMode mode = languages == "osd"
		? tesseract::OEM_TESSERACT_ONLY : tesseract::OEM_LSTM_ONLY;
	if (api->Init(dir.c_str(), languages.c_str(), mode) != 0) {
		// The models might be legacy-only (osd is); try the default mode.
		if (api->Init(dir.c_str(), languages.c_str()) != 0)
			return Status(kStatusOcrUnavailable, "Text recognition could not "
				"start with the language data in " + dir + ".");
	}
	// Keep Tesseract's chatter out of the terminal.
	api->SetVariable("debug_file", "/dev/null");
	*_api = std::move(api);
	return Status();
}


// The cancel hook Tesseract calls while it recognises words.
struct MonitorState {
	ProgressFunc* progress;
	tesseract::ETEXT_DESC* monitor;
	int base;
	int total;
	std::string stage;
	bool cancelled = false;
};


bool
CancelHook(void* cookie, int /*words*/)
{
	MonitorState* state = (MonitorState*)cookie;
	if (state->progress == nullptr || !*state->progress)
		return false;
	int percent = std::max(0, std::min(100, (int)state->monitor->progress));
	if (!(*state->progress)(state->base + percent, state->total,
			state->stage)) {
		state->cancelled = true;
		return true;
	}
	return false;
}


// Turns a raster clockwise by degrees about its centre onto a canvas that
// holds all of it, and adds that turn (pixels before -> pixels after) to
// *_transform.
Raster
TurnRaster(const Raster& raster, float degrees, fz_matrix* _transform)
{
	fz_rect bounds = fz_make_rect(0, 0, raster.width, raster.height);
	fz_matrix turn = fz_concat(fz_translate(-raster.width / 2.0f,
		-raster.height / 2.0f), fz_rotate(degrees));
	fz_rect turned = fz_transform_rect(bounds, turn);
	// Quarter turns come out a hair off a whole pixel.
	int width = (int)std::ceil(turned.x1 - turned.x0 - 0.01f);
	int height = (int)std::ceil(turned.y1 - turned.y0 - 0.01f);
	turn = fz_concat(turn, fz_translate(width / 2.0f, height / 2.0f));
	*_transform = fz_concat(*_transform, turn);
	return ResampleAffine(raster, width, height, fz_invert_matrix(turn));
}


// Finds the orientation and skew of the page's raster and turns it upright
// and level, for recognising without changing the page (fixPage false).
// Sets _transform to the turn (page raster pixels -> corrected pixels) and
// _angle to the angle, clockwise, that the text has on the page.
Status
CorrectRaster(Raster& raster, int dpi, const OcrOptions& options,
	fz_matrix* _transform, float* _angle)
{
	// The thresholds AutoStraighten() uses by default.
	const AutoStraightenOptions limits;
	*_transform = fz_identity;
	*_angle = 0;
	float degrees = 0;
	if (options.detectRotation) {
		OrientationResult orientation;
		Status status = DetectOrientationOfRaster(raster, dpi, &orientation);
		// Without osd.traineddata, level the skew anyway (as
		// AutoStraighten() does).
		if (!status.Ok() && status.Code() != kStatusOcrUnavailable)
			return status;
		if (status.Ok() && orientation.degrees != 0
			&& orientation.confidence >= limits.minConfidence) {
			raster = TurnRaster(raster, orientation.degrees, _transform);
			degrees = orientation.degrees;
		}
	}
	if (options.detectSkew) {
		SkewResult skew;
		Status status = DetectSkewOfRaster(raster, &skew);
		if (!status.Ok())
			return status;
		float magnitude = std::fabs(skew.degrees);
		if (skew.confidence >= limits.minConfidence
			&& magnitude >= limits.minSkew && magnitude <= limits.maxSkew) {
			raster = TurnRaster(raster, skew.degrees, _transform);
			degrees += skew.degrees;
		}
	}
	// The page was turned by degrees to make it upright, so its text lies
	// at -degrees; within -180..180.
	*_angle = -degrees;
	if (*_angle <= -180)
		*_angle += 360;
	return Status();
}


// A box Tesseract found on the corrected raster, as an upright box on the
// page that is turned by the page's angle about its centre (OcrWord::box):
// the centre moves back with the raster, the size stays.
RectF
BoxOnPage(int left, int top, int right, int bottom, fz_matrix toCorrected,
	float scale)
{
	fz_point centre = fz_transform_point_xy((left + right) / 2.0f,
		(top + bottom) / 2.0f, fz_invert_matrix(toCorrected));
	float halfWidth = (right - left) / 2.0f;
	float halfHeight = (bottom - top) / 2.0f;
	RectF box;
	box.left = (centre.x - halfWidth) * scale;
	box.top = (centre.y - halfHeight) * scale;
	box.right = (centre.x + halfWidth) * scale;
	box.bottom = (centre.y + halfHeight) * scale;
	return box;
}


// Recognises the page as it is (as displayed, without what the options
// leave out) into content, in page space. Sets _revision to the page's
// revision it saw. The result stays in api until api->Clear().
Status
RecogniseContent(const Document& document, int page,
	const OcrOptions& options, tesseract::TessBaseAPI* api,
	ProgressFunc* progress, int base, int total, const std::string& stage,
	OcrPageContent* _content, uint64_t* _revision)
{
	Document::Impl* impl = document.GetImpl();
	fz_context* ctx = ThreadContext();
	int omit = (options.ignoreExistingText ? kRenderNoText : 0)
		| (options.ignoreComments ? kRenderNoComments : 0)
		| (options.ignoreFormFields ? kRenderNoFormFields : 0);
	int dpi = options.dpi;
	Raster raster;
	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (!impl->ValidPage(page))
			return Status(kStatusBadValue);
		*_revision = impl->pageRevisions[page];
		if (dpi == 0) {
			// A scan at its own resolution, within what reads well and
			// stays quick.
			int own = PageImageDpi(ctx, *impl, page);
			dpi = own > 0 ? std::max(200, std::min(own, 600)) : 300;
		}
		dpi = std::max(70, std::min(dpi, 1200));
		raster = RenderRaster(ctx, *impl, page, (float)dpi, true, omit);
		dpi = (int)raster.dpi;
	}

	// The rest without the lock: this is the slow part.
	fz_matrix toCorrected = fz_identity;
	float angle = 0;
	if (!options.fixPage && (options.detectSkew || options.detectRotation)) {
		Status status = CorrectRaster(raster, dpi, options, &toCorrected,
			&angle);
		if (!status.Ok())
			return status;
	}
	PixPtr pix(PixFromRaster(raster));
	if (!pix)
		return Status(kStatusNoMemory);
	raster = Raster();
	// Full layout analysis, so that pictures are found (and not read as
	// text) and columns are read one after the other.
	api->SetPageSegMode(tesseract::PSM_AUTO);
	api->SetImage(pix.get());
	api->SetSourceResolution(dpi);

	tesseract::ETEXT_DESC monitor;
	MonitorState state;
	state.progress = progress;
	state.monitor = &monitor;
	state.base = base;
	state.total = total;
	state.stage = stage;
	monitor.cancel = CancelHook;
	monitor.cancel_this = &state;
	if (progress != nullptr && *progress
		&& !(*progress)(base, total, stage))
		return Status(kStatusCancelled);
	int failed = api->Recognize(&monitor);
	if (state.cancelled)
		return Status(kStatusCancelled);
	if (failed != 0)
		return Status(kStatusError, "Text recognition failed on page "
			+ std::to_string(page + 1) + ".");

	OcrPageContent content;
	content.angle = angle;
	float scale = 72.0f / dpi;
	PixPtr binary(api->GetThresholdedImage());
	std::unique_ptr<tesseract::ResultIterator> it(api->GetIterator());
	int line = 0;
	if (it) {
		do {
			if (it->IsAtBeginningOf(tesseract::RIL_TEXTLINE))
				line++;
			std::unique_ptr<char[]> text(it->GetUTF8Text(
				tesseract::RIL_WORD));
			if (!text)
				continue;
			int left, top, right, bottom;
			if (!it->BoundingBox(tesseract::RIL_WORD, &left, &top, &right,
					&bottom))
				continue;
			OcrWord word;
			for (const char* c = text.get(); *c; c++) {
				if (*c != ' ' && *c != '\n' && *c != '\t' && *c != '\r')
					word.text += *c;
			}
			if (word.text.empty())
				continue;
			word.box = BoxOnPage(left, top, right, bottom, toCorrected,
				scale);
			word.angle = angle;
			word.line = line;
			word.confidence = it->Confidence(tesseract::RIL_WORD);
			int x1, y1, x2, y2;
			float rowHeight, descenders, ascenders;
			if (it->Baseline(tesseract::RIL_WORD, &x1, &y1, &x2, &y2)) {
				it->RowAttributes(&rowHeight, &descenders, &ascenders);
				// rowHeight is x-height + ascenders - descenders
				word.capHeight = (rowHeight + descenders) * scale;
				word.descent = (bottom - (y1 + y2) / 2.0f) * scale;
				float stroke = binary ? StrokeWidth(binary.get(), left, top,
					right, bottom) : 0;
				word.bold = stroke > kBoldStroke * (rowHeight + descenders);
			}
			content.words.push_back(std::move(word));
		} while (it->Next(tesseract::RIL_WORD));
	}
	// The picture blocks layout analysis found (word iteration passes
	// over them: they have no words).
	it.reset(api->GetIterator());
	if (it) {
		do {
			int left, top, right, bottom;
			if (tesseract::PTIsImageType(it->BlockType())
				&& it->BoundingBox(tesseract::RIL_BLOCK, &left, &top, &right,
					&bottom))
				content.pictures.push_back(BoxOnPage(left, top, right,
					bottom, toCorrected, scale));
		} while (it->Next(tesseract::RIL_BLOCK));
	}
	it.reset();
	*_content = std::move(content);
	return Status();
}


Status
RecognisePage(Document& document, int page, const OcrOptions& options,
	tesseract::TessBaseAPI* api, ProgressFunc* progress, int base, int total,
	const std::string& stage, OcrPageResult* _result)
{
	Document::Impl* impl = document.GetImpl();
	fz_context* ctx = ThreadContext();
	OcrPageResult result;
	result.page = page;

	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (!impl->ValidPage(page))
			return Status(kStatusBadValue);
	}
	if (options.skipPagesWithText && document.PageHasText(page)) {
		result.skipped = true;
		*_result = result;
		return Status();
	}
	// An earlier result in visible text or on white would be read instead
	// of the scan under it, so it comes off; but it is put back unless a
	// new one replaces it, so that a cancelled or failed run loses no text.
	ObjRef saved;
	uint64_t removed = 0;
	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		pdf_obj* object = impl->PageObject(ctx, page);
		Mu(ctx, [&] {
			*saved.Out() = pdf_deep_copy_obj(ctx,
				pdf_resolve_indirect(ctx, object));
		});
		if (RemoveOcrLayer(ctx, *impl, page)) {
			impl->Touch(page);
			removed = impl->pageRevisions[page];
		}
	}
	auto fail = [&](const Status& status) {
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (removed == 0 || !impl->ValidPage(page)
			|| impl->pageRevisions[page] != removed)
			return status;
		pdf_obj* object = impl->PageObject(ctx, page);
		Mu(ctx, [&] {
			for (int i = pdf_dict_len(ctx, object) - 1; i >= 0; i--)
				pdf_dict_del(ctx, object, pdf_dict_get_key(ctx, object, i));
			for (int i = 0; i < pdf_dict_len(ctx, saved.Get()); i++)
				pdf_dict_put(ctx, object, pdf_dict_get_key(ctx, saved.Get(),
					i), pdf_dict_get_val(ctx, saved.Get(), i));
		});
		impl->Touch(page);
		return status;
	};

	if (options.fixPage && (options.detectSkew || options.detectRotation)) {
		AutoStraightenOptions straighten;
		straighten.fixSkew = options.detectSkew;
		straighten.fixOrientation = options.detectRotation;
		std::vector<StraightenResult> done;
		Status status = AutoStraighten(document, {page}, straighten, nullptr,
			&done);
		if (!status.Ok())
			return fail(status);
		if (!done.empty()) {
			result.rotationApplied = done[0].rotationApplied;
			result.skewApplied = done[0].skewApplied;
		}
	}

	OcrPageContent content;
	uint64_t revision;
	Status status = RecogniseContent(document, page, options, api, progress,
		base, total, stage, &content, &revision);
	if (!status.Ok())
		return fail(status);
	result.words = (int)content.words.size();
	result.meanConfidence = content.words.empty() ? 0
		: (float)api->MeanTextConf();
	api->Clear();

	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (!impl->ValidPage(page) || impl->pageRevisions[page] != revision)
			return fail(Status(kStatusError, "Page "
				+ std::to_string(page + 1) + " changed while its text was "
				"being recognised."));
		status = WriteOcrOutput(ctx, *impl, page, content, options.output);
		if (!status.Ok())
			return fail(status);
		impl->Touch(page);
	}
	*_result = result;
	return Status();
}


#endif	// !PP_NO_TESSERACT


const char* const kNoTesseract = "This version of PowerPage was built "
	"without text recognition (it needs Tesseract 4 or later).";


}	// namespace


Status
RecognisePageContent(const Document& document, int page,
	const OcrOptions& options, OcrPageContent* _content)
{
#ifdef PP_NO_TESSERACT
	(void)document;
	(void)page;
	(void)options;
	(void)_content;
	return Status(kStatusOcrUnavailable, kNoTesseract);
#else
	std::string dir;
	Status status = FindTessdata(options.tessdataDir, options.languages,
		&dir);
	if (!status.Ok())
		return status;
	try {
		TessPtr api;
		status = InitTesseract(dir, JoinLanguages(options.languages), &api);
		if (!status.Ok())
			return status;
		OcrOptions copy = options;
		copy.fixPage = false;
		uint64_t revision;
		return RecogniseContent(document, page, copy, api.get(), nullptr, 0,
			100, "", _content, &revision);
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
#endif
}


PIX*
PixFromRaster(const Raster& raster)
{
	PIX* pix = pixCreate(raster.width, raster.height,
		raster.channels == 1 ? 8 : 32);
	if (pix == nullptr)
		return nullptr;
	l_uint32* data = pixGetData(pix);
	int wpl = pixGetWpl(pix);
	for (int y = 0; y < raster.height; y++) {
		l_uint32* line = data + (size_t)y * wpl;
		const uint8_t* in = raster.Row(y);
		if (raster.channels == 1) {
			for (int x = 0; x < raster.width; x++)
				SET_DATA_BYTE(line, x, in[x]);
		} else {
			for (int x = 0; x < raster.width; x++, in += 3) {
				l_uint32 pixel;
				composeRGBPixel(in[0], in[1], in[2], &pixel);
				line[x] = pixel;
			}
		}
	}
	return pix;
}


std::string
DefaultTessdataDir()
{
	for (const std::string& dir : TessdataCandidates()) {
		if (!IsDirectory(dir))
			continue;
		for (const std::string& code : TrainedDataIn(dir)) {
			if (code != "osd")
				return dir;
		}
	}
	return "";
}


Status
FindTessdata(const std::string& requested,
	const std::vector<std::string>& languages, std::string* _dir)
{
	std::string dir = requested.empty() ? DefaultTessdataDir() : requested;
	if (dir.empty() || !IsDirectory(dir))
		return Status(kStatusOcrUnavailable);
	for (const std::string& code : languages) {
		if (code.empty() || code.find('/') != std::string::npos
			|| !FileExists(dir + "/" + code + ".traineddata")) {
			return Status(code == "osd" ? kStatusOcrUnavailable
					: kStatusLanguageMissing,
				code == "osd"
					? "Orientation detection needs osd.traineddata, which "
						"is not installed in " + dir + "."
					: "The language data for " + OcrLanguageName(code)
						+ " (" + code + ") is not installed.");
		}
	}
	*_dir = dir;
	return Status();
}


bool
OcrAvailable()
{
#ifdef PP_NO_TESSERACT
	return false;
#else
	return !DefaultTessdataDir().empty();
#endif
}


Status
AvailableOcrLanguages(const std::string& tessdataDir,
	std::vector<std::string>* _languages)
{
	if (_languages == nullptr)
		return Status(kStatusBadValue);
	_languages->clear();
	std::string dir = tessdataDir.empty() ? DefaultTessdataDir()
		: tessdataDir;
	if (dir.empty() || !IsDirectory(dir))
		return Status(kStatusOcrUnavailable);
	for (const std::string& code : TrainedDataIn(dir)) {
		if (code != "osd")
			_languages->push_back(code);
	}
	return Status();
}


std::string
OcrLanguageName(const std::string& code)
{
	static const struct { const char* code; const char* name; } kNames[] = {
		{"afr", "Afrikaans"}, {"ara", "Arabic"}, {"bel", "Belarusian"},
		{"ben", "Bengali"}, {"bul", "Bulgarian"}, {"cat", "Catalan"},
		{"ces", "Czech"}, {"chi_sim", "Chinese (simplified)"},
		{"chi_tra", "Chinese (traditional)"}, {"dan", "Danish"},
		{"deu", "German"}, {"ell", "Greek"}, {"eng", "English"},
		{"enm", "Middle English"}, {"epo", "Esperanto"}, {"est", "Estonian"},
		{"eus", "Basque"}, {"fin", "Finnish"}, {"fra", "French"},
		{"frk", "German (Fraktur)"}, {"gle", "Irish"}, {"glg", "Galician"},
		{"heb", "Hebrew"}, {"hin", "Hindi"}, {"hrv", "Croatian"},
		{"hun", "Hungarian"}, {"ind", "Indonesian"}, {"isl", "Icelandic"},
		{"ita", "Italian"}, {"jpn", "Japanese"}, {"kor", "Korean"},
		{"lat", "Latin"}, {"lav", "Latvian"}, {"lit", "Lithuanian"},
		{"nld", "Dutch"}, {"nor", "Norwegian"}, {"pol", "Polish"},
		{"por", "Portuguese"}, {"ron", "Romanian"}, {"rus", "Russian"},
		{"slk", "Slovak"}, {"slv", "Slovenian"}, {"spa", "Spanish"},
		{"srp", "Serbian"}, {"swe", "Swedish"}, {"tha", "Thai"},
		{"tur", "Turkish"}, {"ukr", "Ukrainian"}, {"vie", "Vietnamese"},
	};
	for (const auto& entry : kNames) {
		if (code == entry.code)
			return entry.name;
	}
	return code;
}


Status
OcrPage(Document& document, int page, const OcrOptions& options,
	ProgressFunc progress, OcrPageResult* _result)
{
	std::vector<OcrPageResult> results;
	Status status = OcrDocument(document, {page}, options, progress,
		&results);
	if (_result != nullptr && !results.empty())
		*_result = results[0];
	return status;
}


Status
OcrDocument(Document& document, const std::vector<int>& pages,
	const OcrOptions& options, ProgressFunc progress,
	std::vector<OcrPageResult>* _results)
{
	if (_results != nullptr)
		_results->clear();
	if (options.languages.empty())
		return Status(kStatusBadValue, "No language is chosen for text "
			"recognition.");
	for (int page : pages) {
		if (page < 0 || page >= document.PageCount())
			return Status(kStatusBadValue);
	}
#ifdef PP_NO_TESSERACT
	(void)progress;
	return Status(kStatusOcrUnavailable, kNoTesseract);
#else

	std::string dir;
	Status status = FindTessdata(options.tessdataDir, options.languages,
		&dir);
	if (!status.Ok())
		return status;

	try {
		TessPtr api;
		status = InitTesseract(dir, JoinLanguages(options.languages), &api);
		if (!status.Ok())
			return status;

		int total = (int)pages.size() * 100;
		for (size_t i = 0; i < pages.size(); i++) {
			std::string stage = "Recognising page "
				+ std::to_string(pages[i] + 1);
			if (pages.size() > 1)
				stage = "Recognising page " + std::to_string(i + 1) + " of "
					+ std::to_string(pages.size());
			OcrPageResult result;
			status = RecognisePage(document, pages[i], options, api.get(),
				&progress, (int)i * 100, total, stage, &result);
			if (!status.Ok())
				return status;
			if (_results != nullptr)
				_results->push_back(result);
		}
		if (progress)
			progress(total, total, "Done");
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
#endif
}


Status
DetectOrientationOfRaster(const Raster& raster, int dpi,
	OrientationResult* _result)
{
#ifdef PP_NO_TESSERACT
	(void)raster;
	(void)dpi;
	(void)_result;
	return Status(kStatusOcrUnavailable, kNoTesseract);
#else
	std::string dir;
	Status status = FindTessdata("", {"osd"}, &dir);
	if (!status.Ok())
		return status;
	TessPtr api;
	status = InitTesseract(dir, "osd", &api);
	if (!status.Ok())
		return status;
	api->SetPageSegMode(tesseract::PSM_OSD_ONLY);
	PixPtr pix(PixFromRaster(raster));
	if (!pix)
		return Status(kStatusNoMemory);
	api->SetImage(pix.get());
	api->SetSourceResolution(dpi);

	int degrees = 0;
	float confidence = 0;
	const char* script = nullptr;
	float scriptConfidence = 0;
	if (!api->DetectOrientationScript(&degrees, &confidence, &script,
			&scriptConfidence)) {
		// Too little text to tell.
		_result->degrees = 0;
		_result->confidence = 0;
		return Status();
	}
	// Tesseract reports how far the page is turned (clockwise); we want
	// the turn that undoes it.
	_result->degrees = (360 - (degrees % 360)) % 360;
	// Its confidence is an open-ended score; around 2 is "probably", 10
	// and more is certain. Squash it into 0..1.
	_result->confidence = confidence > 0
		? 1.0f - std::exp(-confidence / 3.0f) : 0.0f;
	return Status();
#endif
}


std::string
EngineDescription()
{
	std::string description = "MuPDF " FZ_VERSION ", Tesseract ";
#ifdef PP_NO_TESSERACT
	description += "not built in";
#else
	description += tesseract::TessBaseAPI::Version();
#endif
	char* leptonica = getLeptonicaVersion();
	if (leptonica != nullptr) {
		// "leptonica-1.84.1" -> "Leptonica 1.84.1"
		std::string name = leptonica;
		lept_free(leptonica);
		if (name.compare(0, 10, "leptonica-") == 0)
			name = name.substr(10);
		description += ", Leptonica " + name;
	}
	return description;
}


}	// namespace pp
