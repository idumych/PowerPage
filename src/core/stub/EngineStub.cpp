/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// A placeholder engine, so the app builds and runs before the real one
// (MuPDF + Tesseract, src/core/engine) exists. It does not parse PDFs: it
// counts "/Type /Page" objects to guess the page count, makes every page
// A4, and renders grey "text lines" instead of the content. OCR is
// unavailable unless POWERPAGE_STUB_OCR=1 is set, which simulates it
// (slowly, with made-up words) so the progress and cancel UI can be tried.
// Build with ENGINE=stub (the default until the real engine lands).

#include "Engine.h"
#include "Journal.h"

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>


namespace pp {


struct StubPage {
	SizeF size = {595, 842};		// A4, unrotated
	int rotation = 0;
	float skew = 0;
	uint64_t revision = 1;
	bool hasText = false;
	std::vector<TextLine> ocrLines;	// unrotated page coordinates
};


struct Document::Impl {
	mutable std::recursive_mutex lock;
	std::string path;
	std::string title;
	bool modified = false;
	uint64_t revision = 1;
	std::vector<StubPage> pages;

	bool Valid(int page) const
		{ return page >= 0 && page < (int)pages.size(); }
	void Touch(int page)
	{
		revision++;
		modified = true;
		if (Valid(page))
			pages[page].revision = revision;
	}
};


static bool
SimulateOcr()
{
	const char* value = getenv("POWERPAGE_STUB_OCR");
	return value != nullptr && value[0] == '1';
}


static int
NormaliseRotation(int degrees)
{
	return ((degrees % 360) + 360) % 360;
}


// #pragma mark - Document


Document::Document()
	:
	fImpl(new Impl)
{
}


Document::~Document()
{
}


Status
Document::Open(const std::string& path, std::unique_ptr<Document>* _document,
	const std::string& password)
{
	std::ifstream file(path, std::ios::binary);
	if (!file)
		return Status(kStatusNotFound, "The file could not be opened.");
	std::string data((std::istreambuf_iterator<char>(file)),
		std::istreambuf_iterator<char>());
	if (data.compare(0, 5, "%PDF-") != 0)
		return Status(kStatusFormatError);

	int count = 0;
	for (size_t at = data.find("/Type"); at != std::string::npos;
			at = data.find("/Type", at + 5)) {
		size_t name = data.find_first_not_of(" \r\n\t", at + 5);
		if (name != std::string::npos && data.compare(name, 5, "/Page") == 0
			&& (name + 5 >= data.size() || data[name + 5] != 's'))
			count++;
	}
	if (count == 0)
		count = 1;

	std::unique_ptr<Document> document(new Document);
	document->fImpl->path = path;
	document->fImpl->pages.resize(count);
	*_document = std::move(document);
	return Status();
}


Status
Document::CreateFromImages(const std::vector<std::string>& paths,
	std::unique_ptr<Document>* _document)
{
	if (paths.empty())
		return Status(kStatusBadValue, "No images given.");
	std::unique_ptr<Document> document(new Document);
	document->fImpl->pages.resize(paths.size());
	document->fImpl->modified = true;
	*_document = std::move(document);
	return Status();
}


Status
Document::CreateFromPages(const Document& source,
	const std::vector<int>& pages, std::unique_ptr<Document>* _document)
{
	if (_document == nullptr || pages.empty())
		return Status(kStatusBadValue);
	std::unique_ptr<Document> document(new Document);
	{
		std::lock_guard<std::recursive_mutex> _(source.fImpl->lock);
		for (int page : pages) {
			if (!source.fImpl->Valid(page))
				return Status(kStatusBadValue);
			document->fImpl->pages.push_back(source.fImpl->pages[page]);
			document->fImpl->pages.back().revision = 1;
		}
	}
	document->fImpl->modified = true;
	*_document = std::move(document);
	return Status();
}


std::string
Document::Path() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->path;
}


std::string
Document::Title() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->title;
}


bool
Document::IsModified() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->modified;
}


Status
Document::Save(const SaveOptions& options)
{
	return Status(kStatusUnsupported,
		"The placeholder engine cannot save documents.");
}


Status
Document::SaveAs(const std::string& path, const SaveOptions& options)
{
	return Save(options);
}


uint64_t
Document::Revision() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->revision;
}


uint64_t
Document::PageRevision(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->Valid(page) ? fImpl->pages[page].revision : 0;
}


int
Document::PageCount() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return (int)fImpl->pages.size();
}


Status
Document::PageSize(int page, SizeF* _size) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->Valid(page))
		return Status(kStatusBadValue);
	const StubPage& p = fImpl->pages[page];
	*_size = p.size;
	if (p.rotation == 90 || p.rotation == 270)
		std::swap(_size->width, _size->height);
	return Status();
}


int
Document::PageRotation(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->Valid(page) ? fImpl->pages[page].rotation : 0;
}


Status
Document::SetPageRotation(int page, int degrees)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->Valid(page) || degrees % 90 != 0)
		return Status(kStatusBadValue);
	fImpl->pages[page].rotation = NormaliseRotation(degrees);
	fImpl->Touch(page);
	return Status();
}


Status
Document::RotatePages(const std::vector<int>& pages, int delta)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	for (int page : pages) {
		Status status = SetPageRotation(page, PageRotation(page) + delta);
		if (!status.Ok())
			return status;
	}
	return Status();
}


Status
Document::MovePage(int from, int to)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->Valid(from) || !fImpl->Valid(to))
		return Status(kStatusBadValue);
	StubPage page = fImpl->pages[from];
	fImpl->pages.erase(fImpl->pages.begin() + from);
	fImpl->pages.insert(fImpl->pages.begin() + to, page);
	fImpl->Touch(-1);
	for (StubPage& p : fImpl->pages)
		p.revision = fImpl->revision;
	return Status();
}


Status
Document::DeletePages(const std::vector<int>& pages)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	std::vector<bool> remove(fImpl->pages.size(), false);
	for (int page : pages) {
		if (!fImpl->Valid(page))
			return Status(kStatusBadValue);
		remove[page] = true;
	}
	std::vector<StubPage> kept;
	for (size_t i = 0; i < fImpl->pages.size(); i++) {
		if (!remove[i])
			kept.push_back(fImpl->pages[i]);
	}
	if (kept.empty())
		return Status(kStatusBadValue, "A document needs at least one page.");
	fImpl->pages = kept;
	fImpl->Touch(-1);
	return Status();
}


Status
Document::InsertImagePage(int index, const std::string& imagePath)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (index < 0 || index > (int)fImpl->pages.size())
		return Status(kStatusBadValue);
	fImpl->pages.insert(fImpl->pages.begin() + index, StubPage());
	fImpl->Touch(index);
	return Status();
}


// Placeholder content at unrotated point (x, y) of a w x h page: a margin,
// a heading bar, grey "text lines" and a page-number block, tilted by skew.
static uint32_t
StubPixel(float x, float y, float w, float h, int page, float skew)
{
	if (skew != 0) {
		float a = skew * (float)M_PI / 180;
		float cx = x - w / 2;
		float cy = y - h / 2;
		x = cx * cosf(a) + cy * sinf(a) + w / 2;
		y = -cx * sinf(a) + cy * cosf(a) + h / 2;
	}
	const uint32_t white = 0xffffffff;
	float margin = w * 0.1f;
	if (x < margin || x > w - margin || y < margin || y > h - margin)
		return white;
	// heading
	if (y < margin + 24)
		return x < w * 0.6f && y > margin + 6 ? 0xff303848 : white;
	// page-number block, one notch per page (mod 10), shows MovePage works
	if (y > h - margin - 16) {
		float notch = (page % 10 + 1) * 14.0f;
		return x - margin < notch && ((int)(x - margin) % 14) < 10
			? 0xff3060c0 : white;
	}
	int line = (int)((y - margin - 40) / 14);
	float inLine = fmodf(y - margin - 40, 14);
	if (y < margin + 40 || inLine < 5)
		return white;
	float lineEnd = w - margin - ((line * 37) % 5 == 0 ? w * 0.3f : 0);
	return x < lineEnd ? 0xffa0a4ac : white;
}


Status
Document::RenderPage(int page, float scale, Bitmap* _bitmap,
	const RenderOptions& options) const
{
	StubPage p;
	{
		std::lock_guard<std::recursive_mutex> _(fImpl->lock);
		if (!fImpl->Valid(page) || scale <= 0)
			return Status(kStatusBadValue);
		p = fImpl->pages[page];
	}
	int rotation = NormaliseRotation(p.rotation + options.extraRotation);
	float w = p.size.width;
	float h = p.size.height;
	bool swapped = rotation == 90 || rotation == 270;
	float shownW = swapped ? h : w;
	float shownH = swapped ? w : h;

	RectF clip = options.clip;
	if (clip.Width() <= 0 || clip.Height() <= 0)
		clip = RectF{0, 0, shownW, shownH};

	int width = (int)ceilf(clip.Width() * scale);
	int height = (int)ceilf(clip.Height() * scale);
	if (width <= 0 || height <= 0 || (int64_t)width * height > 200000000)
		return Status(kStatusBadValue);
	_bitmap->width = width;
	_bitmap->height = height;
	_bitmap->pixels.resize((size_t)width * height);

	for (int row = 0; row < height; row++) {
		if (options.cancel != nullptr && *options.cancel)
			return Status(kStatusCancelled);
		float sy = clip.top + (row + 0.5f) / scale;
		for (int col = 0; col < width; col++) {
			float sx = clip.left + (col + 0.5f) / scale;
			// shown -> unrotated page coordinates
			float x;
			float y;
			switch (rotation) {
				case 90: x = sy; y = shownW - sx; break;
				case 180: x = w - sx; y = h - sy; break;
				case 270: x = h - sy; y = sx; break;
				default: x = sx; y = sy; break;
			}
			_bitmap->pixels[(size_t)row * width + col]
				= StubPixel(x, y, w, h, page, p.skew);
		}
	}
	return Status();
}


Status
Document::RenderThumbnail(int page, int maxSize, Bitmap* _bitmap) const
{
	SizeF size;
	Status status = PageSize(page, &size);
	if (!status.Ok())
		return status;
	float scale = maxSize / std::max(size.width, size.height);
	return RenderPage(page, scale, _bitmap);
}


Status
Document::GetOutline(std::vector<OutlineItem>* _items) const
{
	_items->clear();
	return Status();
}


Status
Document::GetPageText(int page, PageText* _text) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->Valid(page))
		return Status(kStatusBadValue);
	_text->lines = fImpl->pages[page].ocrLines;
	return Status();
}


bool
Document::PageHasText(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->Valid(page) && fImpl->pages[page].hasText;
}


Status
Document::Search(const std::string& query, const SearchOptions& options,
	std::vector<SearchHit>* _hits, int firstPage, ProgressFunc progress) const
{
	_hits->clear();
	int count = PageCount();
	if (query.empty() || count == 0)
		return Status();
	auto lower = [](std::string s) {
		for (char& c : s)
			c = tolower((unsigned char)c);
		return s;
	};
	std::string needle = options.caseSensitive ? query : lower(query);
	for (int i = 0; i < count; i++) {
		int page = (firstPage + i) % count;
		if (progress && !progress(i, count, "Searching"))
			return Status(kStatusCancelled);
		PageText text;
		GetPageText(page, &text);
		for (const TextLine& line : text.lines) {
			for (const TextWord& word : line.words) {
				std::string hay = options.caseSensitive
					? word.text : lower(word.text);
				if (hay.find(needle) != std::string::npos) {
					SearchHit hit;
					hit.page = page;
					hit.boxes.push_back(word.box);
					_hits->push_back(hit);
					if (options.maxHits > 0
						&& (int)_hits->size() >= options.maxHits)
						return Status();
				}
			}
		}
	}
	return Status();
}


// #pragma mark - OCR


bool
OcrAvailable()
{
	return SimulateOcr();
}


std::string
DefaultTessdataDir()
{
	return SimulateOcr() ? "/stub/tessdata" : "";
}


Status
AvailableOcrLanguages(const std::string& tessdataDir,
	std::vector<std::string>* _languages)
{
	_languages->clear();
	if (!SimulateOcr())
		return Status(kStatusOcrUnavailable);
	*_languages = {"deu", "eng", "fra"};
	return Status();
}


std::string
OcrLanguageName(const std::string& code)
{
	static const struct { const char* code; const char* name; } kNames[] = {
		{"eng", "English"}, {"deu", "German"}, {"fra", "French"},
		{"spa", "Spanish"}, {"ita", "Italian"}, {"por", "Portuguese"},
		{"nld", "Dutch"}, {"pol", "Polish"}, {"rus", "Russian"},
		{"ukr", "Ukrainian"}, {"jpn", "Japanese"}, {"chi_sim",
			"Chinese (simplified)"},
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
	if (!SimulateOcr())
		return Status(kStatusOcrUnavailable);
	Document::Impl* impl = document.GetImpl();
	OcrPageResult result;
	result.page = page;
	{
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		if (!impl->Valid(page))
			return Status(kStatusBadValue);
		if (options.skipPagesWithText && impl->pages[page].hasText) {
			result.skipped = true;
			if (_result != nullptr)
				*_result = result;
			return Status();
		}
	}
	for (int step = 0; step < 10; step++) {
		if (progress && !progress(step, 10, "Recognising text"))
			return Status(kStatusCancelled);
		std::this_thread::sleep_for(std::chrono::milliseconds(80));
	}

	std::lock_guard<std::recursive_mutex> _(impl->lock);
	StubPage& p = impl->pages[page];
	static const char* kWords[] = {"PowerPage", "stub", "recognised",
		"this", "simulated", "text", "page"};
	p.ocrLines.clear();
	float margin = p.size.width * 0.1f;
	for (int line = 0; line < 3; line++) {
		TextLine textLine;
		float x = margin;
		float y = margin + 40 + line * 14;
		for (int i = 0; i < 4; i++) {
			TextWord word;
			word.text = kWords[(line * 4 + i) % 7];
			if (word.text == std::string("page"))
				word.text += std::to_string(page + 1);
			word.box = RectF{x, y + 5, x + 8.0f * word.text.size(), y + 14};
			word.fromOcr = true;
			x = word.box.right + 6;
			textLine.words.push_back(word);
		}
		textLine.box = RectF{margin, y + 5, x, y + 14};
		p.ocrLines.push_back(textLine);
	}
	p.hasText = true;
	impl->Touch(page);
	result.words = 12;
	result.meanConfidence = 90;
	if (_result != nullptr)
		*_result = result;
	return Status();
}


Status
OcrDocument(Document& document, const std::vector<int>& pages,
	const OcrOptions& options, ProgressFunc progress,
	std::vector<OcrPageResult>* _results)
{
	if (_results != nullptr)
		_results->clear();
	for (size_t i = 0; i < pages.size(); i++) {
		ProgressFunc pageProgress = [&](int done, int total,
				const std::string&) {
			if (!progress)
				return true;
			return progress((int)i * total + done, (int)pages.size() * total,
				"Recognising page " + std::to_string(pages[i] + 1));
		};
		OcrPageResult result;
		Status status = OcrPage(document, pages[i], options, pageProgress,
			&result);
		if (!status.Ok())
			return status;
		if (_results != nullptr)
			_results->push_back(result);
	}
	return Status();
}


// #pragma mark - Orientation and straightening


Status
DetectOrientation(const Document& document, int page,
	OrientationResult* _result)
{
	if (page < 0 || page >= document.PageCount())
		return Status(kStatusBadValue);
	*_result = OrientationResult();
	return Status();
}


Status
DetectSkew(const Document& document, int page, SkewResult* _result)
{
	std::lock_guard<std::recursive_mutex> _(document.GetImpl()->lock);
	Document::Impl* impl = document.GetImpl();
	if (!impl->Valid(page))
		return Status(kStatusBadValue);
	_result->degrees = -impl->pages[page].skew;
	_result->confidence = 1;
	return Status();
}


Status
StraightenPage(Document& document, int page, float degrees)
{
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	if (!impl->Valid(page))
		return Status(kStatusBadValue);
	impl->pages[page].skew += degrees;
	impl->Touch(page);
	return Status();
}


Status
AutoStraighten(Document& document, const std::vector<int>& pages,
	const AutoStraightenOptions& options, ProgressFunc progress,
	std::vector<StraightenResult>* _results)
{
	if (_results != nullptr)
		_results->clear();
	for (size_t i = 0; i < pages.size(); i++) {
		if (progress && !progress((int)i, (int)pages.size(), "Straightening"))
			return Status(kStatusCancelled);
		StraightenResult result;
		result.page = pages[i];
		SkewResult skew;
		Status status = DetectSkew(document, pages[i], &skew);
		if (!status.Ok())
			return status;
		if (options.fixSkew && fabsf(skew.degrees) >= options.minSkew
			&& fabsf(skew.degrees) <= options.maxSkew) {
			StraightenPage(document, pages[i], skew.degrees);
			result.skewApplied = skew.degrees;
		} else
			result.skipped = true;
		if (_results != nullptr)
			_results->push_back(result);
	}
	return Status();
}


std::string
EngineDescription()
{
	return "stub";
}


// #pragma mark - Journal files


// Reading and writing .xopp and exporting need MuPDF (XML, deflate, PDF
// writing); the rest of the journal is portable and works here.


Status
Journal::Load(const std::string& /*path*/,
	std::unique_ptr<Journal>* /*_journal*/, const std::string& /*pdfPath*/)
{
	return Status(kStatusUnsupported);
}


Status
Journal::Save(const std::string& /*path*/)
{
	return Status(kStatusUnsupported);
}


Status
Journal::ExportPdf(const std::string& /*path*/,
	const std::vector<int>& /*pages*/) const
{
	return Status(kStatusUnsupported);
}


}	// namespace pp
