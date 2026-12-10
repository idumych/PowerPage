/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The MuPDF engine's documents: open, render, text, search, pages, save.

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>

#include "Engine.h"
#include "Test.h"
#include "engine/Fixtures.h"

using namespace pp;


namespace {


std::string
ReadFile(const std::string& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in),
		std::istreambuf_iterator<char>());
}


bool
HasInk(const Bitmap& bitmap)
{
	for (uint32_t pixel : bitmap.pixels) {
		if ((pixel & 0xffffff) != 0xffffff)
			return true;
	}
	return false;
}


}	// namespace


TEST(DocumentOpenText)
{
	auto document = fixtures::Open(fixtures::Path("text.pdf"));
	CHECK(document != nullptr);
	if (!document)
		return;
	CHECK_EQ(document->PageCount(), 3);
	CHECK_EQ(document->Title(), std::string("PowerPage test document"));
	CHECK(!document->IsModified());
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());
	CHECK(std::fabs(size.width - 595) < 0.5f);
	CHECK(std::fabs(size.height - 842) < 0.5f);
	CHECK(!document->PageSize(3, &size).Ok());

	std::vector<OutlineItem> outline;
	CHECK(document->GetOutline(&outline).Ok());
	CHECK_EQ(outline.size(), (size_t)3);
	if (outline.size() == 3) {
		CHECK_EQ(outline[2].title, std::string("Page 3"));
		CHECK_EQ(outline[2].page, 2);
	}

	PageText text;
	CHECK(document->GetPageText(1, &text).Ok());
	bool giraffe = false;
	for (const TextLine& line : text.lines) {
		for (const TextWord& word : line.words) {
			if (word.text == "giraffe,")
				giraffe = true;
			CHECK(!word.fromOcr);
		}
	}
	CHECK(giraffe);
	CHECK(document->PageHasText(0));
}


TEST(DocumentSearch)
{
	auto document = fixtures::Open(fixtures::Path("text.pdf"));
	if (!document)
		return;
	std::vector<SearchHit> hits;
	SearchOptions options;
	CHECK(document->Search("GIRAFFE", options, &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)3);
	if (hits.size() == 3) {
		CHECK_EQ(hits[0].page, 0);
		CHECK_EQ(hits[0].boxes.size(), (size_t)1);
		CHECK(hits[0].boxes[0].Width() > 20);
	}
	// Wraps round from the first page given.
	CHECK(document->Search("giraffe", options, &hits, 1).Ok());
	CHECK(hits.size() == 3 && hits[0].page == 1 && hits[2].page == 0);

	options.caseSensitive = true;
	CHECK(document->Search("GIRAFFE", options, &hits).Ok());
	CHECK(hits.empty());

	options.caseSensitive = false;
	CHECK(document->Search("quick", options, &hits).Ok());
	size_t partial = hits.size();
	options.wholeWords = true;
	CHECK(document->Search("quic", options, &hits).Ok());
	CHECK(hits.empty());
	CHECK(document->Search("quick", options, &hits).Ok());
	CHECK_EQ(hits.size(), partial);

	// Across a word gap.
	options.wholeWords = false;
	CHECK(document->Search("lazy   dog", options, &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)3);

	options.maxHits = 2;
	CHECK(document->Search("giraffe", options, &hits).Ok());
	CHECK_EQ(hits.size(), (size_t)2);

	// Cancel.
	options.maxHits = 0;
	Status status = document->Search("giraffe", options, &hits, 0,
		[](int, int, const std::string&) { return false; });
	CHECK_EQ(status.Code(), kStatusCancelled);
	CHECK(!document->Search("   ", options, &hits).Ok());
}


TEST(DocumentRender)
{
	auto document = fixtures::Open(fixtures::Path("text.pdf"));
	if (!document)
		return;
	Bitmap bitmap;
	CHECK(document->RenderPage(0, 1.5f, &bitmap).Ok());
	CHECK_EQ(bitmap.width, (int)std::ceil(595 * 1.5f));
	CHECK_EQ(bitmap.height, (int)std::ceil(842 * 1.5f));
	CHECK_EQ(bitmap.pixels.size(), (size_t)bitmap.width * bitmap.height);
	CHECK(HasInk(bitmap));
	CHECK_EQ(bitmap.pixels[0], 0xffffffffu);

	// Extra rotation swaps the sides.
	Bitmap turned;
	RenderOptions options;
	options.extraRotation = 90;
	CHECK(document->RenderPage(0, 1.5f, &turned, options).Ok());
	CHECK_EQ(turned.width, bitmap.height);
	CHECK_EQ(turned.height, bitmap.width);
	// The top left of the page is now at the top right.
	CHECK_EQ(turned.pixels[(size_t)100 * turned.width + turned.width - 1
		- 120], bitmap.pixels[(size_t)120 * bitmap.width + 100]);

	// A clip is exactly those pixels of the full render.
	RenderOptions clipped;
	clipped.clip.left = 50;
	clipped.clip.top = 40;
	clipped.clip.right = 250;
	clipped.clip.bottom = 140;
	Bitmap tile;
	CHECK(document->RenderPage(0, 1.5f, &tile, clipped).Ok());
	CHECK_EQ(tile.width, 300);
	CHECK_EQ(tile.height, 150);
	int differences = 0;
	for (int y = 0; y < tile.height; y++) {
		for (int x = 0; x < tile.width; x++) {
			if (tile.pixels[(size_t)y * tile.width + x]
				!= bitmap.pixels[(size_t)(y + 60) * bitmap.width + x + 75])
				differences++;
		}
	}
	CHECK(differences < tile.width * tile.height / 100);
	CHECK(HasInk(tile));

	// With extra rotation the clip is in the turned space too.
	clipped.extraRotation = 90;
	CHECK(document->RenderPage(0, 1.5f, &tile, clipped).Ok());
	CHECK_EQ(tile.width, 300);
	CHECK_EQ(tile.height, 150);
	differences = 0;
	for (int y = 0; y < tile.height; y++) {
		for (int x = 0; x < tile.width; x++) {
			if (tile.pixels[(size_t)y * tile.width + x]
				!= turned.pixels[(size_t)(y + 60) * turned.width + x + 75])
				differences++;
		}
	}
	CHECK(differences < tile.width * tile.height / 100);

	// Cancelled before it starts.
	volatile bool cancel = true;
	RenderOptions cancelled;
	cancelled.cancel = &cancel;
	CHECK_EQ(document->RenderPage(0, 1, &tile, cancelled).Code(),
		kStatusCancelled);

	Bitmap thumbnail;
	CHECK(document->RenderThumbnail(0, 128, &thumbnail).Ok());
	CHECK_EQ(thumbnail.height, 128);
	CHECK(thumbnail.width < 128 && thumbnail.width > 80);
	CHECK(!document->RenderPage(5, 1, &bitmap).Ok());
}


TEST(DocumentRotateAndSave)
{
	std::string path = fixtures::Copy("text.pdf", "rotate.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	uint64_t revision = document->Revision();
	uint64_t page1 = document->PageRevision(1);
	CHECK(document->SetPageRotation(0, 450).Ok());
	CHECK_EQ(document->PageRotation(0), 90);
	CHECK(document->Revision() > revision);
	CHECK(document->PageRevision(0) > revision);
	CHECK_EQ(document->PageRevision(1), page1);
	CHECK(document->IsModified());
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());
	CHECK(std::fabs(size.width - 842) < 0.5f);
	CHECK(document->RotatePages({0, 2}, -90).Ok());
	CHECK_EQ(document->PageRotation(0), 0);
	CHECK_EQ(document->PageRotation(2), 270);
	CHECK(!document->SetPageRotation(0, 45).Ok());

	// Incremental: the original bytes stay at the start of the file.
	std::string before = ReadFile(path);
	SaveOptions incremental;
	incremental.incremental = true;
	CHECK(document->Save(incremental).Ok());
	CHECK(!document->IsModified());
	std::string after = ReadFile(path);
	CHECK(after.size() > before.size());
	CHECK(after.compare(0, before.size(), before) == 0);
	CHECK_EQ(document->PageRotation(2), 270);

	// A second incremental save builds on the first.
	CHECK(document->SetPageRotation(1, 180).Ok());
	CHECK(document->Save(incremental).Ok());
	std::string third = ReadFile(path);
	CHECK(third.compare(0, after.size(), after) == 0);

	// Save As, full rewrite, then reopen.
	std::string other = "obj/host-work/rotate-full.pdf";
	CHECK(document->SaveAs(other).Ok());
	CHECK_EQ(document->Path(), other);
	auto reopened = fixtures::Open(other);
	CHECK(reopened != nullptr);
	if (reopened) {
		CHECK_EQ(reopened->PageCount(), 3);
		CHECK_EQ(reopened->PageRotation(1), 180);
		CHECK_EQ(reopened->PageRotation(2), 270);
		std::vector<OutlineItem> outline;
		CHECK(reopened->GetOutline(&outline).Ok() && outline.size() == 3);
	}
	auto incrementalCopy = fixtures::Open(path);
	CHECK(incrementalCopy != nullptr && incrementalCopy->PageRotation(1) == 180);
}


TEST(DocumentPages)
{
	std::string path = fixtures::Copy("text.pdf", "pages.pdf");
	auto document = fixtures::Open(path);
	if (!document)
		return;
	CHECK(document->SetPageRotation(2, 90).Ok());
	CHECK(document->MovePage(2, 0).Ok());
	CHECK_EQ(document->PageRotation(0), 90);
	CHECK_EQ(document->PageRotation(1), 0);
	CHECK(document->MovePage(0, 2).Ok());
	CHECK_EQ(document->PageRotation(2), 90);
	CHECK(!document->MovePage(0, 3).Ok());

	CHECK(document->InsertImagePage(1, fixtures::Path("page.png")).Ok());
	CHECK_EQ(document->PageCount(), 4);
	SizeF size;
	CHECK(document->PageSize(1, &size).Ok());
	CHECK(std::fabs(size.width - 8.27f * 72) < 1);
	CHECK(!document->PageHasText(1));

	CHECK(document->DeletePages({1, 3}).Ok());
	CHECK_EQ(document->PageCount(), 2);
	CHECK(!document->DeletePages({0, 1}).Ok());
	CHECK(document->SaveAs("obj/host-work/pages-saved.pdf").Ok());
	auto reopened = fixtures::Open("obj/host-work/pages-saved.pdf");
	CHECK(reopened != nullptr && reopened->PageCount() == 2);
}


TEST(DocumentFromImages)
{
	std::unique_ptr<Document> document;
	CHECK(Document::CreateFromImages({fixtures::Path("page.png"),
		fixtures::Path("page.png")}, &document).Ok());
	if (!document)
		return;
	CHECK_EQ(document->PageCount(), 2);
	CHECK(document->IsModified());
	CHECK(document->Path().empty());
	CHECK(!document->Save().Ok());
	SizeF size;
	CHECK(document->PageSize(0, &size).Ok());
	// 200 dpi A4.
	CHECK(std::fabs(size.width - 595.4f) < 1);
	Bitmap bitmap;
	CHECK(document->RenderPage(0, 0.5f, &bitmap).Ok());
	CHECK(HasInk(bitmap));
	CHECK(document->SaveAs("obj/host-work/from-images.pdf").Ok());
	CHECK(fixtures::Open("obj/host-work/from-images.pdf") != nullptr);

	CHECK(!Document::CreateFromImages({"/nonexistent.png"}, &document).Ok());
	CHECK(!Document::CreateFromImages({fixtures::Path("truth.txt")},
		&document).Ok());
}


TEST(EngineVersions)
{
	std::string description = EngineDescription();
	CHECK(description.find("MuPDF") != std::string::npos);
	CHECK(description.find("Tesseract") != std::string::npos);
	printf("      engine: %s\n", description.c_str());
}
