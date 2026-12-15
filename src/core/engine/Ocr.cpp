/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Text recognition with Tesseract: finding tessdata, recognising a page
// and handing its words to the text layer; orientation with Tesseract's
// OSD; engine information.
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


bool
IsFile(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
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
	TessPtr api(new tesseract::TessBaseAPI);
	if (api->Init(dir.c_str(), languages.c_str(),
			tesseract::OEM_LSTM_ONLY) != 0) {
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

	if (options.fixPage && (options.detectSkew || options.detectRotation)) {
		AutoStraightenOptions straighten;
		straighten.fixSkew = options.detectSkew;
		straighten.fixOrientation = options.detectRotation;
		std::vector<StraightenResult> done;
		Status status = AutoStraighten(document, {page}, straighten, nullptr,
			&done);
		if (!status.Ok())
			return status;
		if (!done.empty()) {
			result.rotationApplied = done[0].rotationApplied;
			result.skewApplied = done[0].skewApplied;
		}
	}

	int dpi = std::max(70, std::min(options.dpi, 1200));
	Raster raster;
	uint64_t revision;
	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		revision = impl->pageRevisions[page];
		raster = RenderRaster(ctx, *impl, page, (float)dpi, true);
	}

	// Recognise without the lock: this is the slow part.
	PixPtr pix(PixFromRaster(raster));
	if (!pix)
		return Status(kStatusNoMemory);
	raster = Raster();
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

	std::vector<OcrWord> words;
	float scale = 72.0f / dpi;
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
			word.box.left = left * scale;
			word.box.top = top * scale;
			word.box.right = right * scale;
			word.box.bottom = bottom * scale;
			word.line = line;
			words.push_back(std::move(word));
		} while (it->Next(tesseract::RIL_WORD));
	}
	result.words = (int)words.size();
	result.meanConfidence = words.empty() ? 0 : (float)api->MeanTextConf();
	api->Clear();

	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (!impl->ValidPage(page) || impl->pageRevisions[page] != revision)
			return Status(kStatusError, "Page "
				+ std::to_string(page + 1) + " changed while its text was "
				"being recognised.");
		AddOcrLayer(ctx, *impl, page, words);
		impl->Touch(page);
	}
	*_result = result;
	return Status();
}


#endif	// !PP_NO_TESSERACT


const char* const kNoTesseract = "This version of PowerPage was built "
	"without text recognition (it needs Tesseract 4 or later).";


}	// namespace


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
			|| !IsFile(dir + "/" + code + ".traineddata")) {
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
	if (options.output != kOcrSearchableImage)
		return Status(kStatusUnsupported, "This kind of OCR output is not "
			"supported yet.");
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
