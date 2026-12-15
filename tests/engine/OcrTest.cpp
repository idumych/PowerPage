/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Text recognition, orientation, skew and straightening on the generated
// scans (tools/make-test-pdfs.py), checked against truth.txt.

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <thread>

#include "Engine.h"
#include "EngineInternal.h"
#include "Test.h"
#include "engine/Fixtures.h"

using namespace pp;


namespace {


// Longest common subsequence of two word lists / length of the first: the
// share of the known words recognised, in order.
float
WordAccuracy(const std::vector<std::string>& truth,
	const std::vector<std::string>& found)
{
	if (truth.empty())
		return 0;
	std::vector<int> previous(found.size() + 1, 0);
	std::vector<int> current(found.size() + 1, 0);
	for (size_t i = 1; i <= truth.size(); i++) {
		for (size_t j = 1; j <= found.size(); j++) {
			current[j] = truth[i - 1] == found[j - 1] ? previous[j - 1] + 1
				: std::max(previous[j], current[j - 1]);
		}
		std::swap(previous, current);
	}
	return previous[found.size()] / (float)truth.size();
}


std::vector<std::string>
OcrWords(const Document& document, int page, bool* _allFromOcr = nullptr)
{
	std::vector<std::string> words;
	PageText text;
	document.GetPageText(page, &text);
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


std::vector<std::string>
TruthWords(const fixtures::Truth& truth, int page)
{
	std::vector<std::string> words;
	for (const fixtures::Word& word : truth.words) {
		if (word.page == page)
			words.push_back(word.text);
	}
	return words;
}


bool
SameBitmap(const Bitmap& a, const Bitmap& b)
{
	return a.width == b.width && a.height == b.height
		&& a.pixels == b.pixels;
}


// The filter and bits per component of the page's (first) image.
std::string
PageImageFormat(Document& document, int page)
{
	fz_context* ctx = ThreadContext();
	Document::Impl* impl = document.GetImpl();
	std::string format;
	pdf_obj* object = impl->PageObject(ctx, page);
	Mu(ctx, [&] {
		pdf_obj* resources = pdf_dict_get_inheritable(ctx, object,
			PDF_NAME(Resources));
		pdf_obj* xobjects = pdf_dict_get(ctx, resources, PDF_NAME(XObject));
		for (int i = 0; i < pdf_dict_len(ctx, xobjects); i++) {
			pdf_obj* x = pdf_dict_get_val(ctx, xobjects, i);
			if (!pdf_name_eq(ctx, pdf_dict_get(ctx, x, PDF_NAME(Subtype)),
					PDF_NAME(Image)))
				continue;
			format = pdf_to_name(ctx, pdf_dict_get(ctx, x, PDF_NAME(Filter)));
			format += "/";
			format += std::to_string(pdf_dict_get_int(ctx, x,
				PDF_NAME(BitsPerComponent)));
			break;
		}
	});
	return format;
}


// The page's content streams: object numbers and their decoded bytes.
std::vector<std::pair<int, std::string>>
ContentStreams(Document& document, int page)
{
	fz_context* ctx = ThreadContext();
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	pdf_obj* object = impl->PageObject(ctx, page);
	std::vector<std::pair<int, std::string>> streams;
	std::vector<pdf_obj*> refs;
	Mu(ctx, [&] {
		pdf_obj* contents = pdf_dict_get(ctx, object, PDF_NAME(Contents));
		if (pdf_is_array(ctx, contents)) {
			for (int i = 0; i < pdf_array_len(ctx, contents); i++)
				refs.push_back(pdf_array_get(ctx, contents, i));
		} else
			refs.push_back(contents);
	});
	for (pdf_obj* ref : refs) {
		BufferRef buffer;
		int number = 0;
		Mu(ctx, [&] {
			number = pdf_to_num(ctx, ref);
			*buffer.Out() = pdf_load_stream(ctx, ref);
		});
		unsigned char* data = nullptr;
		size_t length = fz_buffer_storage(ctx, buffer.Get(), &data);
		streams.push_back({number, std::string((char*)data, length)});
	}
	return streams;
}


// Without OCR (a build without Tesseract 4+, or no tessdata) the OCR tests
// only check that it says so.
bool
NoOcr(const char* test)
{
	if (OcrAvailable())
		return false;
	printf("      %s: no text recognition here, checking it says so\n", test);
	auto document = fixtures::Open(fixtures::Path("clean.pdf"));
	if (document) {
		OcrPageResult result;
		CHECK_EQ(OcrPage(*document, 0, OcrOptions(), nullptr, &result).Code(),
			kStatusOcrUnavailable);
		OrientationResult orientation;
		CHECK_EQ(DetectOrientation(*document, 0, &orientation).Code(),
			kStatusOcrUnavailable);
	}
	return true;
}


}	// namespace


TEST(OcrTessdata)
{
	if (NoOcr("OcrTessdata"))
		return;
	CHECK(OcrAvailable());
	std::string dir = DefaultTessdataDir();
	CHECK(!dir.empty());
	std::vector<std::string> languages;
	CHECK(AvailableOcrLanguages(dir, &languages).Ok());
	CHECK(std::find(languages.begin(), languages.end(), "eng")
		!= languages.end());
	CHECK(std::find(languages.begin(), languages.end(), "osd")
		== languages.end());
	CHECK(!AvailableOcrLanguages("/nonexistent", &languages).Ok());
	printf("      tessdata: %s\n", dir.c_str());
}


TEST(OcrCleanScan)
{
	if (NoOcr("OcrCleanScan"))
		return;
	std::string path = fixtures::Copy("clean.pdf", "ocr-clean.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	fixtures::Truth truth = fixtures::Load("clean.pdf");
	CHECK(!truth.words.empty());
	CHECK(!document->PageHasText(0));

	// Rendered at the scan's own resolution: at smaller scales MuPDF may
	// use a subsampled copy of the image or a cached full one, which
	// differ by a grey level here and there.
	const float kNative = 300 / 72.0f;
	Bitmap before;
	CHECK(document->RenderPage(0, kNative, &before).Ok());
	auto originalStreams = ContentStreams(*document, 0);
	CHECK_EQ(originalStreams.size(), (size_t)1);

	OcrOptions options;
	std::vector<OcrPageResult> results;
	int calls = 0;
	int lastDone = -1;
	bool monotonic = true;
	Status status = OcrDocument(*document, {0, 1}, options,
		[&](int done, int total, const std::string&) {
			calls++;
			monotonic = monotonic && done >= lastDone && done <= total;
			lastDone = done;
			return true;
		}, &results);
	CHECK(status.Ok());
	if (!status.Ok())
		fprintf(stderr, "OCR: %s\n", status.Message().c_str());
	CHECK(calls >= 2 && monotonic);
	CHECK_EQ(results.size(), (size_t)2);

	for (int page = 0; page < 2; page++) {
		bool allOcr = false;
		std::vector<std::string> found = OcrWords(*document, page, &allOcr);
		float accuracy = WordAccuracy(TruthWords(truth, page), found);
		printf("      clean page %d: %zu words, accuracy %.1f %%, mean "
			"confidence %.0f\n", page + 1, found.size(), accuracy * 100,
			results.size() == 2 ? results[page].meanConfidence : 0.0f);
		CHECK(accuracy >= 0.97f);
		CHECK(allOcr);
		CHECK(document->PageHasText(page));
	}

	// Invisible: the page looks exactly as before.
	Bitmap after;
	CHECK(document->RenderPage(0, kNative, &after).Ok());
	CHECK(SameBitmap(before, after));
	// The original content stream is still there, byte for byte, between
	// our "q" and the text layer.
	auto streams = ContentStreams(*document, 0);
	CHECK_EQ(streams.size(), (size_t)3);
	if (streams.size() == 3 && originalStreams.size() == 1) {
		CHECK(streams[1] == originalStreams[0]);
		CHECK_EQ(streams[0].second, std::string("q\n"));
		CHECK(streams[2].second.compare(0, 9, "Q\nBT\n3 Tr") == 0);
	}

	// The words are found where they are in the image.
	int checked = 0;
	int placed = 0;
	std::map<std::pair<int, std::string>, int> counts;
	for (const fixtures::Word& word : truth.words)
		counts[{word.page, word.text}]++;
	for (const fixtures::Word& word : truth.words) {
		if (word.text.size() < 6 || counts[{word.page, word.text}] != 1
			|| !isalpha((unsigned char)word.text.back()))
			continue;
		std::vector<SearchHit> hits;
		SearchOptions search;
		search.caseSensitive = true;
		document->Search(word.text, search, &hits, word.page);
		checked++;
		for (const SearchHit& hit : hits) {
			if (hit.page == word.page && hit.boxes.size() == 1
				&& fixtures::Overlap(hit.boxes[0], word.box) > 0.5f) {
				placed++;
				break;
			}
		}
	}
	printf("      text layer: %d of %d unique words found in place\n",
		placed, checked);
	CHECK(checked > 20);
	CHECK(placed >= checked * 95 / 100);

	// A phrase across words.
	std::vector<SearchHit> hits;
	CHECK(document->Search("the quick brown fox", SearchOptions(),
		&hits).Ok());
	CHECK_EQ(hits.size(), (size_t)2);

	// Saved and opened again, the layer is still there.
	CHECK(document->Save().Ok());
	auto reopened = fixtures::Open(path);
	CHECK(reopened != nullptr);
	if (!reopened)
		return;
	CHECK(reopened->Search("giraffe", SearchOptions(), &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)2);

	// Skipped when it has text; replaced (not doubled) when asked again.
	OcrPageResult result;
	CHECK(OcrPage(*reopened, 0, options, nullptr, &result).Ok());
	CHECK(result.skipped);
	options.skipPagesWithText = false;
	CHECK(OcrPage(*reopened, 0, options, nullptr, &result).Ok());
	CHECK(!result.skipped && result.words > 100);
	CHECK(reopened->Search("giraffe", SearchOptions(), &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)2);
	Bitmap again;
	CHECK(reopened->RenderPage(0, kNative, &again).Ok());
	CHECK(SameBitmap(before, again));
}


TEST(OcrSkipsBornDigital)
{
	if (NoOcr("OcrSkipsBornDigital"))
		return;
	auto document = fixtures::Open(fixtures::Path("text.pdf"));
	if (!document)
		return;
	OcrPageResult result;
	CHECK(OcrPage(*document, 1, OcrOptions(), nullptr, &result).Ok());
	CHECK(result.skipped);
	CHECK(!document->IsModified());
}


TEST(OcrOptionsChecked)
{
	if (NoOcr("OcrOptionsChecked"))
		return;
	auto document = fixtures::Open(fixtures::Path("clean.pdf"));
	if (!document)
		return;
	OcrOptions options;
	options.languages = {"xyz"};
	OcrPageResult result;
	CHECK_EQ(OcrPage(*document, 0, options, nullptr, &result).Code(),
		kStatusLanguageMissing);
	options.languages = {"eng"};
	options.tessdataDir = "/nonexistent";
	CHECK_EQ(OcrPage(*document, 0, options, nullptr, &result).Code(),
		kStatusOcrUnavailable);
	options.tessdataDir = "";
	CHECK(!OcrPage(*document, 7, options, nullptr, &result).Ok());
	options.output = kOcrFinePageContent;
	CHECK_EQ(OcrPage(*document, 0, options, nullptr, &result).Code(),
		kStatusUnsupported);
	CHECK(!document->IsModified());
}


TEST(OcrCancel)
{
	if (NoOcr("OcrCancel"))
		return;
	auto document = fixtures::Open(fixtures::Path("clean.pdf"));
	if (!document)
		return;
	// Cancelled at once: nothing done.
	std::vector<OcrPageResult> results;
	Status status = OcrDocument(*document, {0, 1}, OcrOptions(),
		[](int, int, const std::string&) { return false; }, &results);
	CHECK_EQ(status.Code(), kStatusCancelled);
	CHECK(results.empty());
	CHECK(!document->PageHasText(0));

	// Cancelled in the middle of the second page: the first stays done.
	status = OcrDocument(*document, {0, 1}, OcrOptions(),
		[](int done, int, const std::string&) { return done < 120; },
		&results);
	CHECK_EQ(status.Code(), kStatusCancelled);
	CHECK_EQ(results.size(), (size_t)1);
	CHECK(document->PageHasText(0));
	CHECK(!document->PageHasText(1));
}


TEST(OrientationDetected)
{
	if (NoOcr("OrientationDetected"))
		return;
	auto document = fixtures::Open(fixtures::Path("orient.pdf"));
	if (!document)
		return;
	fixtures::Truth truth = fixtures::Load("orient.pdf");
	CHECK_EQ(truth.orientation.size(), (size_t)4);
	for (auto& expected : truth.orientation) {
		OrientationResult result;
		CHECK(DetectOrientation(*document, expected.first, &result).Ok());
		printf("      orient page %d: expected %d, found %d (confidence "
			"%.2f)\n", expected.first + 1, expected.second, result.degrees,
			result.confidence);
		CHECK_EQ(result.degrees, expected.second);
		CHECK(result.confidence >= 0.5f);
	}

	// Applying it as /Rotate makes the page read upright.
	std::string path = fixtures::Copy("orient.pdf", "orient-fixed.pdf");
	auto fixed = fixtures::Open(path);
	if (!fixed)
		return;
	std::vector<StraightenResult> results;
	AutoStraightenOptions options;
	options.fixSkew = false;
	CHECK(AutoStraighten(*fixed, {0, 1, 2, 3}, options, nullptr,
		&results).Ok());
	for (int page = 0; page < 4; page++) {
		OrientationResult result;
		CHECK(DetectOrientation(*fixed, page, &result).Ok());
		CHECK_EQ(result.degrees, 0);
		CHECK_EQ(fixed->PageRotation(page),
			truth.orientation[page].second);
	}
}


TEST(SkewDetectedAndStraightened)
{
	std::string path = fixtures::Copy("skew.pdf", "skew-fixed.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	fixtures::Truth truth = fixtures::Load("skew.pdf");
	CHECK_EQ(truth.skew.size(), (size_t)12);
	float worst = 0;
	float worstOwn = 0;
	float worstAfter = 0;
	for (auto& expected : truth.skew) {
		int page = expected.first;
		SkewResult skew;
		CHECK(DetectSkew(*document, page, &skew).Ok());
		float error = std::fabs(skew.degrees - expected.second);
		worst = std::max(worst, error);

		// Our own projection-profile method, for comparison.
		float ownScore = 0;
		float own;
		{
			std::lock_guard<std::recursive_mutex> _(
				document->GetImpl()->lock);
			Raster raster = RenderRaster(ThreadContext(),
				*document->GetImpl(), page, 300, true);
			own = ProjectionProfileSkew(raster, 15, &ownScore);
		}
		worstOwn = std::max(worstOwn, std::fabs(own - expected.second));

		CHECK(error <= 0.2f);
		CHECK(skew.confidence >= 0.5f);
		CHECK(StraightenPage(*document, page, skew.degrees).Ok());
		SkewResult after;
		CHECK(DetectSkew(*document, page, &after).Ok());
		worstAfter = std::max(worstAfter, std::fabs(after.degrees));
		CHECK(std::fabs(after.degrees) < 0.2f);
		printf("      skew page %2d: expected %+.1f, Leptonica %+.2f "
			"(confidence %.2f), own %+.2f; after straightening %+.2f\n",
			page + 1, expected.second, skew.degrees, skew.confidence, own,
			after.degrees);
	}
	printf("      worst error: Leptonica %.2f, own %.2f, after %.2f\n",
		worst, worstOwn, worstAfter);

	// JPEG stays JPEG, same size; the result survives a save.
	CHECK_EQ(PageImageFormat(*document, 0), std::string("DCTDecode/8"));
	CHECK(document->Save().Ok());
	auto reopened = fixtures::Open(path);
	CHECK(reopened != nullptr);
	if (reopened) {
		SkewResult after;
		CHECK(DetectSkew(*reopened, 4, &after).Ok());
		CHECK(std::fabs(after.degrees) < 0.2f);
	}
}


TEST(StraightenBilevel)
{
	std::string path = fixtures::Copy("bilevel.pdf", "bilevel-fixed.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	CHECK_EQ(PageImageFormat(*document, 0), std::string("CCITTFaxDecode/1"));
	SkewResult skew;
	CHECK(DetectSkew(*document, 0, &skew).Ok());
	CHECK(std::fabs(skew.degrees - 2) <= 0.2f);
	CHECK(StraightenPage(*document, 0, skew.degrees).Ok());
	CHECK_EQ(PageImageFormat(*document, 0), std::string("CCITTFaxDecode/1"));
	SkewResult after;
	CHECK(DetectSkew(*document, 0, &after).Ok());
	CHECK(std::fabs(after.degrees) < 0.2f);
	printf("      bilevel: found %+.2f, after %+.2f\n", skew.degrees,
		after.degrees);
	CHECK(document->Save().Ok());
}


TEST(StraightenVectorPage)
{
	// A born-digital page turns as a whole (matrix), text and all.
	std::string path = fixtures::Copy("text.pdf", "text-turned.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	CHECK(StraightenPage(*document, 0, 3).Ok());
	SkewResult skew;
	CHECK(DetectSkew(*document, 0, &skew).Ok());
	CHECK(std::fabs(skew.degrees + 3) <= 0.2f);
	std::vector<SearchHit> hits;
	CHECK(document->Search("giraffe", SearchOptions(), &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)3);
	CHECK(!StraightenPage(*document, 0, 60).Ok());

	// AutoStraighten leaves born-digital pages alone by default.
	std::vector<StraightenResult> results;
	CHECK(AutoStraighten(*document, {1}, AutoStraightenOptions(), nullptr,
		&results).Ok());
	CHECK(results.size() == 1 && results[0].skipped);
}


TEST(AutoStraightenScan)
{
	// scan.pdf: tilted (Pillow) +3.5 and -2 degrees, upside down, straight.
	std::string path = fixtures::Copy("scan.pdf", "scan-fixed.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	std::vector<StraightenResult> results;
	int calls = 0;
	CHECK(AutoStraighten(*document, {0, 1, 2, 3}, AutoStraightenOptions(),
		[&](int, int, const std::string&) { calls++; return true; },
		&results).Ok());
	CHECK_EQ(results.size(), (size_t)4);
	CHECK(calls >= 4);
	if (results.size() == 4) {
		for (const StraightenResult& r : results)
			printf("      auto page %d: rotation %d, skew %+.2f%s\n",
				r.page + 1, r.rotationApplied, r.skewApplied,
				r.skipped ? " (skipped)" : "");
		CHECK(std::fabs(results[0].skewApplied - 3.5f) <= 0.2f);
		CHECK(std::fabs(results[1].skewApplied + 2.0f) <= 0.2f);
		CHECK_EQ(results[2].rotationApplied, OcrAvailable() ? 180 : 0);
		CHECK_EQ(results[3].rotationApplied, 0);
		CHECK(results[3].skewApplied == 0);
	}

	// Then OCR reads the straightened pages.
	if (!OcrAvailable())
		return;
	OcrOptions options;
	std::vector<OcrPageResult> ocr;
	CHECK(OcrDocument(*document, {0, 2}, options, nullptr, &ocr).Ok());
	std::vector<SearchHit> hits;
	CHECK(document->Search("lantern", SearchOptions(), &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)2);

	// Cancel.
	CHECK_EQ(AutoStraighten(*document, {0}, AutoStraightenOptions(),
		[](int, int, const std::string&) { return false; }, &results).Code(),
		kStatusCancelled);
}


TEST(OcrStraightenFirst)
{
	if (NoOcr("OcrStraightenFirst"))
		return;
	auto document = fixtures::Open(fixtures::Path("skew.pdf"));
	if (!document)
		return;
	fixtures::Truth clean = fixtures::Load("clean.pdf");
	OcrOptions options;
	options.detectSkew = options.detectRotation = true;
	OcrPageResult result;
	// Page 11: tilted 7 degrees, noisy.
	CHECK(OcrPage(*document, 10, options, nullptr, &result).Ok());
	CHECK(std::fabs(result.skewApplied - 7) <= 0.2f);
	// The same text as clean.pdf apart from the heading's page number.
	std::vector<std::string> truth = TruthWords(clean, 0);
	std::vector<std::string> found = OcrWords(*document, 10);
	float accuracy = WordAccuracy(truth, found);
	printf("      7-degree noisy page after straightening: accuracy %.1f %%\n",
		accuracy * 100);
	CHECK(accuracy >= 0.93f);
}


TEST(RenderWhileRecognising)
{
	if (NoOcr("RenderWhileRecognising"))
		return;
	// The UI renders while OCR runs on its own thread.
	auto document = fixtures::Open(fixtures::Path("clean.pdf"));
	if (!document)
		return;
	std::atomic<bool> done(false);
	std::atomic<int> renders(0);
	std::atomic<int> failures(0);
	std::thread renderer([&] {
		while (!done) {
			Bitmap bitmap;
			if (document->RenderPage(1, 0.5f, &bitmap).Ok())
				renders++;
			else
				failures++;
		}
	});
	OcrPageResult result;
	Status status = OcrPage(*document, 0, OcrOptions(), nullptr, &result);
	done = true;
	renderer.join();
	CHECK(status.Ok());
	CHECK(renders > 2);
	CHECK_EQ(failures.load(), 0);
}
