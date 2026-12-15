/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// WriteOcrOutput(): what each OcrOutput does to a page, with recognition's
// result made by hand from truth.txt's words of clean.pdf (so these tests
// don't need Tesseract).

#include <algorithm>
#include <cmath>
#include <cstring>

#include "Engine.h"
#include "EngineInternal.h"
#include "Test.h"
#include "engine/Fixtures.h"

using namespace pp;


namespace {


const float kScale = 2;		// pixels per point of the renders


// clean.pdf's first page's words in lines (truth.txt has no line ids).
std::vector<std::vector<fixtures::Word>>
TruthLines()
{
	std::vector<std::vector<fixtures::Word>> lines;
	float previous = -1000;
	for (const fixtures::Word& word : fixtures::Load("clean.pdf").words) {
		if (word.page != 0)
			continue;
		float centre = (word.box.top + word.box.bottom) / 2;
		if (lines.empty() || fabsf(centre - previous) > word.box.Height() / 2)
			lines.emplace_back();
		lines.back().push_back(word);
		previous = centre;
	}
	return lines;
}


void
AddLine(OcrPageContent& content, const std::vector<fixtures::Word>& line,
	const char* replacement = nullptr)
{
	int id = content.words.empty() ? 1 : content.words.back().line + 1;
	for (const fixtures::Word& truth : line) {
		OcrWord word;
		word.text = replacement != nullptr ? replacement : truth.text;
		word.box = truth.box;
		word.line = id;
		word.confidence = 95;
		content.words.push_back(word);
	}
}


RectF
LineBox(const std::vector<fixtures::Word>& line, float pad = 0)
{
	RectF box = line.front().box;
	for (const fixtures::Word& word : line) {
		box.left = std::min(box.left, word.box.left);
		box.top = std::min(box.top, word.box.top);
		box.right = std::max(box.right, word.box.right);
		box.bottom = std::max(box.bottom, word.box.bottom);
	}
	box.left -= pad;
	box.top -= pad;
	box.right += pad;
	box.bottom += pad;
	return box;
}


RectF
Inset(RectF box, float by)
{
	box.left += by;
	box.top += by;
	box.right -= by;
	box.bottom -= by;
	return box;
}


Bitmap
Render(const Document& document, int page = 0)
{
	Bitmap bitmap;
	CHECK(document.RenderPage(page, kScale, &bitmap).Ok());
	return bitmap;
}


int
Luminance(uint32_t pixel)
{
	return (((pixel >> 16) & 0xff) + ((pixel >> 8) & 0xff) + (pixel & 0xff))
		/ 3;
}


// Over the pixels of a page box: how many differ between a and b by more
// than a little, and how many of b's are darker than "dark".
struct Pixels {
	int total = 0;
	int changed = 0;
	int darkBefore = 0;
	int darkAfter = 0;
};


Pixels
Compare(const Bitmap& a, const Bitmap& b, RectF box, int dark = 128)
{
	Pixels result;
	int x0 = std::max(0, (int)ceilf(box.left * kScale));
	int y0 = std::max(0, (int)ceilf(box.top * kScale));
	int x1 = std::min(b.width, (int)(box.right * kScale));
	int y1 = std::min(b.height, (int)(box.bottom * kScale));
	for (int y = y0; y < y1; y++) {
		for (int x = x0; x < x1; x++) {
			int before = Luminance(a.pixels[y * a.width + x]);
			int after = Luminance(b.pixels[y * b.width + x]);
			result.total++;
			if (abs(before - after) > 8)
				result.changed++;
			if (before < dark)
				result.darkBefore++;
			if (after < dark)
				result.darkAfter++;
		}
	}
	return result;
}


int
ContentStreamCount(Document& document, int page)
{
	fz_context* ctx = ThreadContext();
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	pdf_obj* object = impl->PageObject(ctx, page);
	int count = 0;
	Mu(ctx, [&] {
		pdf_obj* contents = pdf_dict_get(ctx, object, PDF_NAME(Contents));
		count = pdf_is_array(ctx, contents) ? pdf_array_len(ctx, contents) : 1;
	});
	return count;
}


// The resource names of the page's OCR fonts.
std::vector<std::string>
OcrFonts(Document& document, int page)
{
	fz_context* ctx = ThreadContext();
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	pdf_obj* object = impl->PageObject(ctx, page);
	std::vector<const char*> names;
	Mu(ctx, [&] {
		pdf_obj* fonts = pdf_dict_getp(ctx, object, "Resources/Font");
		for (int i = 0; i < pdf_dict_len(ctx, fonts); i++)
			names.push_back(pdf_to_name(ctx, pdf_dict_get_key(ctx, fonts, i)));
	});
	std::vector<std::string> result;
	for (const char* name : names) {
		if (strncmp(name, kOcrFontPrefix, strlen(kOcrFontPrefix)) == 0)
			result.push_back(name);
	}
	return result;
}


Status
Write(Document& document, const OcrPageContent& content, OcrOutput output,
	int page = 0)
{
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	Status status = WriteOcrOutput(ThreadContext(), *impl, page, content,
		output);
	// As recognition does: the caller marks the page changed.
	if (status.Ok())
		impl->Touch(page);
	return status;
}


std::vector<SearchHit>
Find(const Document& document, const std::string& text,
	bool caseSensitive = false)
{
	SearchOptions options;
	options.caseSensitive = caseSensitive;
	std::vector<SearchHit> hits;
	CHECK(document.Search(text, options, &hits).Ok());
	return hits;
}


// The hit for a word is one box over it.
bool
FoundAt(const Document& document, const std::string& text, RectF where,
	float overlap = 0.5f)
{
	std::vector<SearchHit> hits = Find(document, text);
	if (hits.size() != 1 || hits[0].boxes.size() != 1 || hits[0].page != 0) {
		printf("      \"%s\": %d hits\n", text.c_str(), (int)hits.size());
		return false;
	}
	float found = fixtures::Overlap(hits[0].boxes[0], where);
	if (found < overlap)
		printf("      \"%s\": hit overlaps the word by %.2f\n", text.c_str(),
			found);
	return found >= overlap;
}


std::vector<std::string>
PageWords(const Document& document, int page, bool* _allFromOcr = nullptr)
{
	PageText text;
	CHECK(document.GetPageText(page, &text).Ok());
	std::vector<std::string> words;
	bool all = true;
	for (const TextLine& line : text.lines) {
		for (const TextWord& word : line.words) {
			words.push_back(word.text);
			all = all && word.fromOcr;
		}
	}
	if (_allFromOcr != nullptr)
		*_allFromOcr = all && !words.empty();
	return words;
}


bool
HasWord(const std::vector<std::string>& words, const std::string& word)
{
	return std::find(words.begin(), words.end(), word) != words.end();
}


// The axis-aligned bounds of an upright box turned by degrees (clockwise)
// about its centre.
RectF
TurnedBounds(RectF box, float degrees)
{
	float radians = degrees * (float)M_PI / 180;
	float c = fabsf(cosf(radians));
	float s = fabsf(sinf(radians));
	float cx = (box.left + box.right) / 2;
	float cy = (box.top + box.bottom) / 2;
	float w = (box.Width() * c + box.Height() * s) / 2;
	float h = (box.Width() * s + box.Height() * c) / 2;
	RectF out;
	out.left = cx - w;
	out.right = cx + w;
	out.top = cy - h;
	out.bottom = cy + h;
	return out;
}


std::unique_ptr<Document>
OpenCopy(const char* as)
{
	return fixtures::Open(fixtures::Copy("clean.pdf", as));
}


}	// namespace


TEST(OcrOutputSearchable)
{
	auto document = OpenCopy("ocr-out-searchable.pdf");
	if (!document)
		return;
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	CHECK(lines.size() > 6);
	OcrPageContent content;
	for (const auto& line : lines)
		AddLine(content, line);
	Bitmap before = Render(*document);
	CHECK(Write(*document, content, kOcrSearchableImage).Ok());
	CHECK(document->IsModified());

	Bitmap after = Render(*document);
	CHECK(before.pixels == after.pixels);
	bool fromOcr = false;
	std::vector<std::string> words = PageWords(*document, 0, &fromOcr);
	CHECK_EQ(words.size(), content.words.size());
	CHECK(fromOcr);
	CHECK(FoundAt(*document, "recognition", lines[2][5].box));
	CHECK(FoundAt(*document, "typeface", lines[2][1].box));
}


TEST(OcrOutputAngledWords)
{
	// A crooked line of two words, as recognition reports it for a page
	// recognised straightened but left as it is.
	const float angle = 10;
	float radians = angle * (float)M_PI / 180;
	OcrPageContent content;
	content.angle = angle;
	float cx = 200, cy = 650;
	const char* texts[] = {"Crooked", "words"};
	float widths[] = {100, 70};
	float along = 0;
	for (int i = 0; i < 2; i++) {
		OcrWord word;
		word.text = texts[i];
		word.angle = angle;
		word.line = 1;
		float centre = along + widths[i] / 2;
		float x = cx + centre * cosf(radians);
		float y = cy + centre * sinf(radians);
		word.box.left = x - widths[i] / 2;
		word.box.right = x + widths[i] / 2;
		word.box.top = y - 12;
		word.box.bottom = y + 12;
		content.words.push_back(word);
		along += widths[i] + 15;
	}

	for (OcrOutput output : {kOcrSearchableImage, kOcrEditableText}) {
		auto document = OpenCopy("ocr-out-angled.pdf");
		if (!document)
			return;
		CHECK(Write(*document, content, output).Ok());
		PageText text;
		CHECK(document->GetPageText(0, &text).Ok());
		int found = 0;
		for (const TextLine& line : text.lines) {
			for (const TextWord& word : line.words) {
				for (const OcrWord& placed : content.words) {
					if (word.text != placed.text)
						continue;
					found++;
					float overlap = fixtures::Overlap(word.box,
						TurnedBounds(placed.box, angle));
					// Visible text's boxes are its font's, a little taller.
					float least = output == kOcrSearchableImage ? 0.6f : 0.5f;
					if (overlap < least)
						printf("      output %d, \"%s\": overlap %.2f\n",
							(int)output, word.text.c_str(), overlap);
					CHECK(overlap >= least);
				}
			}
		}
		CHECK_EQ(found, 2);
		// Upright, the words would be well off.
		CHECK(fixtures::Overlap(content.words[1].box,
			TurnedBounds(content.words[1].box, angle)) < 0.8f);
		std::vector<SearchHit> hits = Find(*document, "crooked words");
		CHECK_EQ(hits.size(), 1u);
	}
}


TEST(OcrOutputEditableText)
{
	auto document = OpenCopy("ocr-out-editable.pdf");
	if (!document)
		return;
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	if (lines.size() < 7)
		return;
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());
	int rotation = document->PageRotation(0);

	// Line 4 is a picture; line 5's words are recognised as "." each, so
	// that what is above their baseline shows the white-out.
	OcrPageContent content;
	RectF picture = LineBox(lines[4], 3);
	content.pictures.push_back(picture);
	for (size_t i = 0; i < lines.size(); i++) {
		if (i != 4)
			AddLine(content, lines[i], i == 5 ? "." : nullptr);
	}
	for (OcrWord& word : content.words)
		word.bold = word.line == 1;		// the title, in Helvetica-Bold
	Bitmap before = Render(*document);
	CHECK(Write(*document, content, kOcrEditableText).Ok());
	Bitmap after = Render(*document);

	Pixels kept = Compare(before, after, Inset(picture, 1));
	CHECK(kept.darkBefore > 100);
	CHECK_EQ(kept.changed, 0);
	RectF margin = {5, 5, 60, size.height - 5};
	CHECK_EQ(Compare(before, after, margin).changed, 0);

	RectF dots = LineBox(lines[5]);
	dots.bottom = dots.top + dots.Height() * 0.5f;
	Pixels whited = Compare(before, after, dots, 200);
	CHECK(whited.darkBefore > 100);
	CHECK_EQ(whited.darkAfter, 0);

	// The new text is drawn, dark, where the old was.
	Pixels word = Compare(before, after, lines[2][5].box, 100);
	CHECK(word.darkAfter > word.darkBefore / 4);
	CHECK(word.changed > 0);

	bool fromOcr = true;
	std::vector<std::string> words = PageWords(*document, 0, &fromOcr);
	CHECK(HasWord(words, "PowerPage's"));
	CHECK(!HasWord(words, "PowerPage's") || !fromOcr);
	CHECK(FoundAt(*document, "recognition", lines[2][5].box));
	CHECK(FoundAt(*document, "typeface", lines[2][1].box));
	CHECK(Find(*document, "common typeface so").size() == 1);

	SizeF sizeAfter;
	CHECK(document->PageSize(0, &sizeAfter).Ok());
	CHECK_EQ(sizeAfter.width, size.width);
	CHECK_EQ(sizeAfter.height, size.height);
	CHECK_EQ(document->PageRotation(0), rotation);
	CHECK_EQ(OcrFonts(*document, 0).size(), 2u);
}


TEST(OcrOutputFinePageContent)
{
	auto document = OpenCopy("ocr-out-fine.pdf");
	if (!document)
		return;
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	if (lines.size() < 7)
		return;
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());

	// Line 4 is a picture, line 6 isn't recognised at all: it goes.
	OcrPageContent content;
	RectF picture = LineBox(lines[4], 3);
	content.pictures.push_back(picture);
	for (size_t i = 0; i < lines.size(); i++) {
		if (i != 4 && i != 6)
			AddLine(content, lines[i]);
	}
	Bitmap before = Render(*document);
	CHECK(Write(*document, content, kOcrFinePageContent).Ok());
	Bitmap after = Render(*document);

	Pixels kept = Compare(before, after, Inset(picture, 1));
	CHECK(kept.darkBefore > 100);
	CHECK_EQ(kept.changed, 0);
	Pixels gone = Compare(before, after, LineBox(lines[6]), 250);
	CHECK(gone.darkBefore > 100);
	CHECK_EQ(gone.darkAfter, 0);
	// The rest of the page is white: the scan's grey paper and noise go.
	RectF margin = {5, 5, 60, size.height - 5};
	CHECK_EQ(Compare(before, after, margin, 255).darkAfter, 0);
	Pixels word = Compare(before, after, lines[2][5].box, 100);
	CHECK(word.darkAfter > word.darkBefore / 4);

	CHECK(FoundAt(*document, "recognition", lines[2][5].box));
	CHECK(Find(*document, lines[6][0].text + " " + lines[6][1].text).empty());
	SizeF sizeAfter;
	CHECK(document->PageSize(0, &sizeAfter).Ok());
	CHECK_EQ(sizeAfter.width, size.width);
	CHECK_EQ(sizeAfter.height, size.height);

	// No pictures: only text on white.
	content.pictures.clear();
	CHECK(Write(*document, content, kOcrFinePageContent).Ok());
	after = Render(*document);
	CHECK_EQ(Compare(before, after, Inset(picture, 1), 250).darkAfter, 0);
}


TEST(OcrOutputReplacesEarlier)
{
	auto document = OpenCopy("ocr-out-again.pdf");
	if (!document)
		return;
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	OcrPageContent content;
	for (const auto& line : lines)
		AddLine(content, line);
	content.pictures.push_back(LineBox(lines[1], 2));
	int streams = ContentStreamCount(*document, 0);
	Bitmap original = Render(*document);

	CHECK(Write(*document, content, kOcrEditableText).Ok());
	int withOutput = ContentStreamCount(*document, 0);
	CHECK_EQ(withOutput, streams + 2);
	size_t words = PageWords(*document, 0).size();
	CHECK_EQ(words, content.words.size());
	Bitmap first = Render(*document);

	CHECK(Write(*document, content, kOcrEditableText).Ok());
	CHECK_EQ(ContentStreamCount(*document, 0), withOutput);
	CHECK_EQ(PageWords(*document, 0).size(), words);
	CHECK_EQ(Find(*document, "recognition").size(), 1u);
	CHECK_EQ(OcrFonts(*document, 0).size(), 1u);
	CHECK(Render(*document).pixels == first.pixels);

	CHECK(Write(*document, content, kOcrFinePageContent).Ok());
	CHECK_EQ(ContentStreamCount(*document, 0), withOutput);
	CHECK_EQ(Find(*document, "recognition").size(), 1u);

	CHECK(Write(*document, content, kOcrSearchableImage).Ok());
	CHECK_EQ(ContentStreamCount(*document, 0), withOutput);
	CHECK_EQ(Find(*document, "recognition").size(), 1u);
	CHECK(Render(*document).pixels == original.pixels);

	CHECK(Write(*document, content, kOcrFinePageContent).Ok());
	{
		Document::Impl* impl = document->GetImpl();
		std::lock_guard<std::recursive_mutex> _(impl->lock);
		CHECK(RemoveOcrLayer(ThreadContext(), *impl, 0));
	}
	CHECK_EQ(ContentStreamCount(*document, 0), streams);
	CHECK(OcrFonts(*document, 0).empty());
	CHECK(PageWords(*document, 0).empty());
	CHECK(Render(*document).pixels == original.pixels);

	CHECK_EQ(Write(*document, content, (OcrOutput)7).Code(),
		kStatusBadValue);
	CHECK_EQ(Write(*document, content, kOcrEditableText, 5).Code(),
		kStatusBadValue);
}


TEST(OcrOutputRotatedPage)
{
	auto document = OpenCopy("ocr-out-rotated.pdf");
	if (!document)
		return;
	SizeF upright;
	CHECK(document->PageSize(0, &upright).Ok());
	CHECK(document->SetPageRotation(0, 90).Ok());
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());
	CHECK_EQ(size.width, upright.height);

	// Shown turned a quarter clockwise, (x, y) is at (height - y, x), and
	// the words read downwards: upright boxes turned by 90 degrees.
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	OcrPageContent content;
	content.angle = 90;
	for (const auto& line : lines)
		AddLine(content, line);
	for (OcrWord& word : content.words) {
		float cx = upright.height - (word.box.top + word.box.bottom) / 2;
		float cy = (word.box.left + word.box.right) / 2;
		float w = word.box.Width() / 2;
		float h = word.box.Height() / 2;
		word.box = RectF{cx - w, cy - h, cx + w, cy + h};
		word.angle = 90;
	}
	const OcrWord& recognition = content.words[
		lines[0].size() + lines[1].size() + 5];
	CHECK_EQ(recognition.text, std::string("recognition"));
	RectF shown = TurnedBounds(recognition.box, 90);

	for (OcrOutput output : {kOcrSearchableImage, kOcrEditableText,
			kOcrFinePageContent}) {
		CHECK(Write(*document, content, output).Ok());
		CHECK(FoundAt(*document, "recognition", shown));
		CHECK_EQ(document->PageRotation(0), 90);
		SizeF after;
		CHECK(document->PageSize(0, &after).Ok());
		CHECK_EQ(after.width, size.width);
		CHECK_EQ(after.height, size.height);
	}
}


TEST(OcrOutputUnicode)
{
	auto document = OpenCopy("ocr-out-unicode.pdf");
	if (!document)
		return;
	const char* texts[] = {"café", "naïve", "Łódź", "€5", "Привет", "Ωμέγα"};
	OcrPageContent content;
	float x = 72;
	for (const char* text : texts) {
		OcrWord word;
		word.text = text;
		word.line = 1;
		word.box = RectF{x, 700, x + 60, 716};
		content.words.push_back(word);
		x += 75;
	}
	CHECK(Write(*document, content, kOcrEditableText).Ok());
	// Helvetica for WinAnsi, an embedded font for the rest.
	CHECK(OcrFonts(*document, 0).size() >= 2);
	std::string path = "obj/host-work/ocr-out-unicode-saved.pdf";
	CHECK(document->SaveAs(path).Ok());

	auto reopened = fixtures::Open(path);
	if (!reopened)
		return;
	for (Document* d : {document.get(), reopened.get()}) {
		std::vector<std::string> words = PageWords(*d, 0);
		for (const char* text : texts) {
			if (!HasWord(words, text))
				printf("      \"%s\" missing\n", text);
			CHECK(HasWord(words, text));
		}
		CHECK_EQ(Find(*d, "Привет", true).size(), 1u);
		CHECK_EQ(Find(*d, "café naïve", true).size(), 1u);
	}
}


TEST(OcrOutputSavedAndReopened)
{
	auto document = OpenCopy("ocr-out-save.pdf");
	if (!document)
		return;
	std::vector<std::vector<fixtures::Word>> lines = TruthLines();
	OcrPageContent content;
	for (const auto& line : lines)
		AddLine(content, line);
	content.pictures.push_back(LineBox(lines[3], 2));
	Bitmap original = Render(*document);
	int streams = ContentStreamCount(*document, 0);

	for (OcrOutput output : {kOcrEditableText, kOcrFinePageContent}) {
		CHECK(Write(*document, content, output).Ok());
		// A clipped scan (the fine output's pictures) renders a little
		// differently from a cached decoded image than from a fresh one.
		fz_empty_store(ThreadContext());
		Bitmap written = Render(*document);
		std::string path = "obj/host-work/ocr-out-saved-"
			+ std::to_string((int)output) + ".pdf";
		CHECK(document->SaveAs(path).Ok());

		auto reopened = fixtures::Open(path);
		if (!reopened)
			return;
		CHECK(Render(*reopened).pixels == written.pixels);
		CHECK(FoundAt(*reopened, "recognition", lines[2][5].box));
		// Found and replaced after a reload too.
		CHECK(Write(*reopened, content, output).Ok());
		CHECK_EQ(ContentStreamCount(*reopened, 0), streams + 2);
		CHECK_EQ(Find(*reopened, "recognition").size(), 1u);
		CHECK(Write(*reopened, content, kOcrSearchableImage).Ok());
		CHECK(Render(*reopened).pixels == original.pixels);
	}
}
