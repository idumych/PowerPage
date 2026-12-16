/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Journal files and PDF export on the MuPDF engine: .xopp round trips, a
// file saved by xournalpp 1.3.8, a hand-written pressure file, background
// PDFs (saved changes, missing files) and exports that stay searchable.

#include <cmath>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <sys/stat.h>

#include "EngineInternal.h"
#include "Journal.h"
#include "Test.h"
#include "engine/Fixtures.h"

using namespace pp;


namespace {


const std::string kWork = "obj/host-work/";

// A 4 x 3 red PNG.
const std::string kPng(
	"\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52"
	"\x00\x00\x00\x04\x00\x00\x00\x03\x08\x02\x00\x00\x00\x3b\x96\x39"
	"\x91\x00\x00\x00\x11\x49\x44\x41\x54\x78\x9c\x63\xf8\xcf\xc0\x00"
	"\x47\x08\x16\x3a\x07\x00\xf5\x31\x0b\xf5\x5b\x93\x71\xad\x00\x00"
	"\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82", 74);


bool
Near(float a, float b, float tolerance = 0.01f)
{
	return std::fabs(a - b) <= tolerance;
}


bool
Exists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0;
}


std::string
ReadFile(const std::string& path)
{
	std::ifstream in(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(in),
		std::istreambuf_iterator<char>());
}


std::shared_ptr<Document>
OpenShared(const std::string& path)
{
	return std::shared_ptr<Document>(fixtures::Open(path));
}


std::unique_ptr<Journal>
LoadJournal(const std::string& path)
{
	std::unique_ptr<Journal> journal;
	Status status = Journal::Load(path, &journal);
	if (!status.Ok())
		fprintf(stderr, "cannot load %s: %s\n", path.c_str(),
			status.Message().c_str());
	return journal;
}


const Element&
ElementAt(const Journal& journal, int page, int layer, int index)
{
	return journal.Pages()[page].layers[layer].elements[index];
}


int
Hits(const Document& document, const std::string& query,
	std::vector<SearchHit>* _hits = nullptr)
{
	std::vector<SearchHit> hits;
	document.Search(query, SearchOptions(), &hits);
	if (_hits != nullptr)
		*_hits = hits;
	return (int)hits.size();
}


// Every kind of element.
void
Decorate(JournalPage& page)
{
	Stroke pen;
	pen.color = 0xff3333cc;
	pen.width = 1.41f;
	pen.points = {{10.5f, 20.25f}, {30, 40}, {50.125f, 45}};
	page.layers[0].elements.push_back(pen);

	Stroke pressure = pen;
	pressure.widths = {0.5f, 2.75f};
	pressure.cap = kCapButt;
	pressure.style = kLineDashDot;
	page.layers[0].elements.push_back(pressure);

	Stroke highlighter;
	highlighter.tool = kStrokeHighlighter;
	highlighter.color = 0x7fffff00;
	highlighter.width = 8.5f;
	highlighter.points = {{100, 100}, {200, 100}};
	page.layers[0].elements.push_back(highlighter);

	Stroke filled;
	filled.fillAlpha = 128;
	filled.cap = kCapSquare;
	filled.style = kLineDot;
	filled.points = {{300, 300}, {350, 300}, {350, 350}, {300, 300}};
	page.layers[0].elements.push_back(filled);

	Stroke whiteout;
	whiteout.tool = kStrokeWhiteout;
	whiteout.color = 0xffffffff;
	whiteout.width = 5;
	whiteout.style = kLineDash;
	whiteout.points = {{0, 0}, {1, 1}};
	page.layers[0].elements.push_back(whiteout);

	Layer top;
	top.name = "Notes & \"things\"";
	TextElement text;
	text.text = "Gr\xc3\xbc\xc3\x9f" "e <&> \"x\"\n  second line ";
	text.font = "Serif";
	text.size = 14.5f;
	text.origin = {72, 96.5f};
	text.color = 0xff008000;
	top.elements.push_back(text);
	ImageElement image;
	image.rect = {10, 500, 50, 530};
	image.png = kPng;
	top.elements.push_back(image);
	page.layers.push_back(top);
}


void
CheckSamePages(const Journal& a, const Journal& b)
{
	CHECK_EQ(a.Pages().size(), b.Pages().size());
	if (a.Pages().size() != b.Pages().size())
		return;
	for (size_t p = 0; p < a.Pages().size(); p++) {
		const JournalPage& x = a.Pages()[p];
		const JournalPage& y = b.Pages()[p];
		CHECK(Near(x.size.width, y.size.width));
		CHECK(Near(x.size.height, y.size.height));
		CHECK_EQ(x.background.kind, y.background.kind);
		CHECK_EQ(x.background.style, y.background.style);
		CHECK_EQ(x.background.color, y.background.color);
		CHECK_EQ(x.background.config, y.background.config);
		CHECK_EQ(x.background.pdfPage, y.background.pdfPage);
		CHECK(x.background.png == y.background.png);
		CHECK_EQ(x.layers.size(), y.layers.size());
		if (x.layers.size() != y.layers.size())
			continue;
		for (size_t l = 0; l < x.layers.size(); l++) {
			CHECK_EQ(x.layers[l].name, y.layers[l].name);
			const std::vector<Element>& ex = x.layers[l].elements;
			const std::vector<Element>& ey = y.layers[l].elements;
			CHECK_EQ(ex.size(), ey.size());
			if (ex.size() != ey.size())
				continue;
			for (size_t e = 0; e < ex.size(); e++) {
				CHECK_EQ(ex[e].index(), ey[e].index());
				if (ex[e].index() != ey[e].index())
					continue;
				if (const Stroke* s = std::get_if<Stroke>(&ex[e])) {
					const Stroke& t = std::get<Stroke>(ey[e]);
					CHECK_EQ(s->tool, t.tool);
					CHECK_EQ(s->color, t.color);
					CHECK(Near(s->width, t.width));
					CHECK_EQ(s->style, t.style);
					CHECK_EQ(s->cap, t.cap);
					CHECK_EQ(s->fillAlpha, t.fillAlpha);
					CHECK_EQ(s->points.size(), t.points.size());
					for (size_t i = 0; i < s->points.size()
							&& i < t.points.size(); i++) {
						CHECK(s->points[i].x == t.points[i].x);
						CHECK(s->points[i].y == t.points[i].y);
					}
					CHECK(s->widths == t.widths);
				} else if (const TextElement* s
						= std::get_if<TextElement>(&ex[e])) {
					const TextElement& t = std::get<TextElement>(ey[e]);
					CHECK_EQ(s->text, t.text);
					CHECK_EQ(s->font, t.font);
					CHECK(Near(s->size, t.size));
					CHECK(Near(s->origin.x, t.origin.x));
					CHECK(Near(s->origin.y, t.origin.y));
					CHECK_EQ(s->color, t.color);
				} else {
					const ImageElement& i = std::get<ImageElement>(ex[e]);
					const ImageElement& j = std::get<ImageElement>(ey[e]);
					CHECK(Near(i.rect.left, j.rect.left));
					CHECK(Near(i.rect.bottom, j.rect.bottom));
					CHECK(i.png == j.png);
				}
			}
		}
	}
}


}	// namespace


// #pragma mark - Reading


TEST(JournalLoadXournalppSample)
{
	auto journal = LoadJournal("tests/data/xournalpp-1.3.8.xopp");
	CHECK(journal != nullptr);
	if (!journal)
		return;
	CHECK_EQ(journal->Path(), std::string("tests/data/xournalpp-1.3.8.xopp"));
	CHECK(!journal->IsModified());
	CHECK(journal->Pdf() == nullptr);
	CHECK_EQ(journal->Pages().size(), (size_t)1);
	const JournalPage& page = journal->Pages()[0];
	CHECK(Near(page.size.width, 595.27559f));
	CHECK(Near(page.size.height, 841.88976f));
	CHECK_EQ(page.background.kind, kBackgroundPaper);
	CHECK_EQ(page.background.style, kPaperGraph);
	CHECK_EQ(page.background.color, 0xffffffffu);
	CHECK_EQ(page.background.config, std::string("m1=20,rm=1,bli=5,blw=1"));
	CHECK_EQ(page.layers.size(), (size_t)1);
	const std::vector<Element>& elements = page.layers[0].elements;
	CHECK_EQ(elements.size(), (size_t)7);
	if (elements.size() != 7)
		return;
	const Stroke& pen = std::get<Stroke>(elements[0]);
	CHECK_EQ(pen.tool, kStrokePen);
	CHECK_EQ(pen.color, 0xff3333ccu);
	CHECK(Near(pen.width, 1.41f));
	CHECK_EQ(pen.points.size(), (size_t)16);
	CHECK(Near(pen.points[0].x, 113.88515f) && Near(pen.points[0].y, 272.14113f));
	CHECK(pen.widths.empty());
	CHECK_EQ(pen.cap, kCapRound);
	const Stroke& highlighter = std::get<Stroke>(elements[1]);
	CHECK_EQ(highlighter.tool, kStrokeHighlighter);
	CHECK_EQ(highlighter.color, 0x7fffff00u);
	CHECK(Near(highlighter.width, 8.5f));
	const TextElement& text = std::get<TextElement>(elements[2]);
	CHECK_EQ(text.text, std::string("Hello <&> world"));
	CHECK_EQ(text.font, std::string("Sans"));
	CHECK(Near(text.size, 12) && Near(text.origin.y, 362.24298f));
	const Stroke& dot = std::get<Stroke>(elements[3]);
	CHECK(dot.points.size() == 2 && dot.points[0].x == dot.points[1].x);
	CHECK_EQ(std::get<Stroke>(elements[6]).color, 0xff000000u);
}


TEST(JournalLoadPressureFile)
{
	auto journal = LoadJournal("tests/data/pressure.xopp");
	CHECK(journal != nullptr);
	if (!journal)
		return;
	const JournalPage& page = journal->Pages()[0];
	CHECK(Near(page.size.width, 612));
	CHECK_EQ(page.background.color, 0xffffc0d4u);	// "pink" paper
	CHECK_EQ(page.background.style, kPaperRuled);
	CHECK_EQ(page.layers.size(), (size_t)2);
	CHECK_EQ(page.layers[0].name, std::string("Ink"));
	CHECK(page.layers[1].elements.empty());
	const std::vector<Element>& elements = page.layers[0].elements;
	CHECK_EQ(elements.size(), (size_t)5);
	if (elements.size() != 5)
		return;

	const Stroke& pressure = std::get<Stroke>(elements[0]);
	CHECK_EQ(pressure.color, 0xff3333ccu);			// "blue" ink
	CHECK(Near(pressure.width, 2));
	CHECK_EQ(pressure.points.size(), (size_t)6);
	CHECK_EQ(pressure.widths.size(), (size_t)5);
	if (pressure.widths.size() == 5) {
		CHECK(Near(pressure.widths[0], 0.5f));
		CHECK(Near(pressure.widths[4], 2.5f));
		CHECK(Near(pressure.SegmentWidth(2), 1.5f));
	}
	const Stroke& filled = std::get<Stroke>(elements[1]);
	CHECK_EQ(filled.color, 0x80ff0000u);
	CHECK_EQ(filled.fillAlpha, 64);
	CHECK_EQ(filled.cap, kCapSquare);
	CHECK_EQ(filled.style, kLineDashDot);
	CHECK_EQ(std::get<Stroke>(elements[2]).color, 0xffffff00u);
	const Stroke& whiteout = std::get<Stroke>(elements[3]);
	CHECK_EQ(whiteout.tool, kStrokeWhiteout);
	CHECK_EQ(whiteout.cap, kCapButt);
	const TextElement& text = std::get<TextElement>(elements[4]);
	CHECK_EQ(text.text, std::string("two\nlines"));
	CHECK_EQ(text.font, std::string("Serif"));
	CHECK_EQ(text.color, 0xff008000u);
}


TEST(JournalLoadErrors)
{
	(void)system("mkdir -p obj/host-work");
	std::unique_ptr<Journal> journal;
	CHECK_EQ(Journal::Load(kWork + "nothing.xopp", &journal).Code(),
		kStatusNotFound);
	std::ofstream(kWork + "notxml.xopp") << "hello";
	CHECK_EQ(Journal::Load(kWork + "notxml.xopp", &journal).Code(),
		kStatusFormatError);
	std::ofstream(kWork + "nopages.xopp") << "<xournal></xournal>";
	CHECK_EQ(Journal::Load(kWork + "nopages.xopp", &journal).Code(),
		kStatusFormatError);
	// Uncompressed XML is read too.
	std::ofstream(kWork + "plain.xopp") << "<?xml version=\"1.0\"?>\n"
		"<xournal><page width=\"100\" height=\"50\"><background "
		"type=\"solid\" color=\"#ff0000ff\" style=\"dotted\"/><layer>"
		"<stroke tool=\"pen\" color=\"red\" width=\"1\">1 2 3 4</stroke>"
		"</layer></page></xournal>";
	CHECK(Journal::Load(kWork + "plain.xopp", &journal).Ok());
	if (journal) {
		CHECK_EQ(journal->Pages()[0].background.color, 0xffff0000u);
		CHECK_EQ(journal->Pages()[0].background.style, kPaperDotted);
		CHECK_EQ(journal->Pages()[0].layers[0].elements.size(), (size_t)1);
	}
	CHECK(journal == nullptr || journal->Pages().size() == 1);
	CHECK(journal == nullptr || journal->Path() == kWork + "plain.xopp");
	CHECK(!journal || std::get<Stroke>(ElementAt(*journal, 0, 0, 0)).color
		== 0xffff0000u);
}


TEST(JournalLoadHostileValues)
{
	(void)system("mkdir -p obj/host-work");
	std::unique_ptr<Journal> journal;
	// A page this tall would stall its paper ruling for ever.
	std::ofstream(kWork + "huge.xopp") << "<xournal><page width=\"100\" "
		"height=\"1e9\"><layer/></page></xournal>";
	CHECK_EQ(Journal::Load(kWork + "huge.xopp", &journal).Code(),
		kStatusFormatError);

	// Not a number ends the coordinates; a device is no image to read.
	std::ofstream(kWork + "nan.xopp") << "<xournal><page width=\"100\" "
		"height=\"50\"><background type=\"pixmap\" domain=\"absolute\" "
		"filename=\"/dev/zero\"/><layer><stroke tool=\"pen\" color=\"red\" "
		"width=\"inf\" fill=\"1e30\">1 2 nan 4 5 6</stroke></layer></page>"
		"</xournal>";
	CHECK(Journal::Load(kWork + "nan.xopp", &journal).Ok());
	if (!journal)
		return;
	CHECK_EQ(journal->Pages()[0].background.kind, kBackgroundPaper);
	const Stroke& stroke = std::get<Stroke>(ElementAt(*journal, 0, 0, 0));
	CHECK_EQ(stroke.points.size(), (size_t)2);
	for (const auto& point : stroke.points)
		CHECK(std::isfinite(point.x) && std::isfinite(point.y));
	CHECK(std::isfinite(stroke.width));
	CHECK_EQ(stroke.fillAlpha, 255);
}


// #pragma mark - Writing


TEST(JournalRoundTrip)
{
	auto pdf = OpenShared(fixtures::Copy("text.pdf", "round-bg.pdf"));
	if (!pdf)
		return;
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	Decorate(journal->Pages()[1]);
	journal->InsertPage(3);
	JournalPage& paper = journal->Pages()[3];
	paper.background.style = kPaperLined;
	paper.background.color = 0xffffffc0;
	paper.background.config = "m1=-72";
	Decorate(paper);
	// Two image pages with the same picture, a third with another.
	for (int i = 0; i < 3; i++) {
		journal->InsertPage(4 + i);
		JournalPage& page = journal->Pages()[4 + i];
		page.background.kind = kBackgroundImage;
		page.background.png = kPng;
	}
	std::string other = kPng;
	other[30] ^= 1;		// a different (damaged) image, kept as it is
	journal->Pages()[6].background.png = other;

	std::string path = kWork + "round.xopp";
	remove((path + ".bg_1.png").c_str());
	CHECK(journal->Save(path).Ok());
	CHECK_EQ(journal->Path(), path);
	CHECK(!journal->IsModified());
	std::string data = ReadFile(path);
	CHECK(data.size() > 2 && (unsigned char)data[0] == 0x1f
		&& (unsigned char)data[1] == 0x8b);
	CHECK(Exists(path + ".bg_1.png"));
	CHECK(Exists(path + ".bg_2.png"));
	CHECK(!Exists(path + ".bg_3.png"));		// the repeat is a clone
	CHECK(!Exists(path + ".powerpage-tmp"));

	auto loaded = LoadJournal(path);
	CHECK(loaded != nullptr);
	if (!loaded)
		return;
	CHECK(loaded->Pdf() != nullptr);
	CHECK(loaded->Pdf() && loaded->Pdf()->PageCount() == 3);
	CheckSamePages(*journal, *loaded);

	// Saving again gives the same file.
	std::string again = kWork + "round-again.xopp";
	CHECK(loaded->Save(again).Ok());
	auto reloaded = LoadJournal(again);
	if (reloaded)
		CheckSamePages(*loaded, *reloaded);
}


TEST(JournalSaveKeepsPermissions)
{
	(void)system("mkdir -p obj/host-work");
	Journal journal;
	std::string path = kWork + "private.xopp";
	CHECK(journal.Save(path).Ok());
	chmod(path.c_str(), 0600);
	CHECK(journal.Save(path).Ok());
	struct stat st;
	CHECK(stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
}


TEST(JournalSaveKeepsPdfChanges)
{
	std::string pdfPath = fixtures::Copy("text.pdf", "changed-bg.pdf");
	auto pdf = OpenShared(pdfPath);
	if (!pdf)
		return;
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	SizeF size = journal->Pages()[0].size;
	std::string original = ReadFile(pdfPath);
	CHECK(journal->RotatePage(0, 90).Ok());
	CHECK(pdf->IsModified());
	std::string path = kWork + "changed.xopp";
	std::string saved = kWork + "changed.bg.pdf";
	remove(saved.c_str());
	CHECK(journal->Save(path).Ok());
	CHECK(!pdf->IsModified());
	// Next to the journal, not over the original.
	CHECK_EQ(pdf->Path(), saved);
	CHECK(ReadFile(pdfPath) == original);

	// Changed again: saved over its own copy.
	CHECK(journal->RotatePage(1, 180).Ok());
	CHECK(journal->Save(path).Ok());
	CHECK_EQ(pdf->Path(), saved);
	CHECK(ReadFile(pdfPath) == original);

	auto loaded = LoadJournal(path);
	CHECK(loaded && loaded->Pdf());
	if (!loaded || !loaded->Pdf())
		return;
	CHECK(loaded->Pdf()->Path().find("/changed.bg.pdf") != std::string::npos);
	CHECK_EQ(loaded->Pdf()->PageRotation(0), 90);
	CHECK_EQ(loaded->Pdf()->PageRotation(1), 180);
	CHECK(Near(loaded->Pages()[0].size.width, size.height));

	// A PDF from no file is saved next to the journal.
	std::unique_ptr<Document> images;
	CHECK(Document::CreateFromImages({fixtures::Path("page.png")}, &images)
		.Ok());
	if (!images)
		return;
	std::shared_ptr<Document> scan(std::move(images));
	CHECK(Journal::FromPdf(scan, &journal).Ok());
	remove((kWork + "scan.bg.pdf").c_str());
	CHECK(journal->Save(kWork + "scan.xopp").Ok());
	CHECK(Exists(kWork + "scan.bg.pdf"));
	CHECK_EQ(scan->Path(), kWork + "scan.bg.pdf");
	loaded = LoadJournal(kWork + "scan.xopp");
	CHECK(loaded && loaded->Pdf() && loaded->Pdf()->PageCount() == 1);
}


TEST(JournalMissingPdf)
{
	(void)system("mkdir -p obj/host-work/elsewhere obj/host-work/moved");
	remove((kWork + "moved/lost.pdf").c_str());		// from an earlier run
	std::string pdfPath = kWork + "elsewhere/lost.pdf";
	{
		std::ifstream in(fixtures::Path("text.pdf"), std::ios::binary);
		std::ofstream out(pdfPath, std::ios::binary | std::ios::trunc);
		out << in.rdbuf();
	}
	auto pdf = OpenShared(pdfPath);
	if (!pdf)
		return;
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	std::string path = kWork + "moved/notes.xopp";
	CHECK(journal->Save(path).Ok());
	journal.reset();
	pdf.reset();
	remove(pdfPath.c_str());

	Status status = Journal::Load(path, &journal);
	CHECK_EQ(status.Code(), kStatusNotFound);
	CHECK(status.Message().find("elsewhere/lost.pdf") != std::string::npos);
	CHECK(journal == nullptr);

	// The user found it.
	std::string found = fixtures::Copy("text.pdf", "found.pdf");
	CHECK(Journal::Load(path, &journal, found).Ok());
	CHECK(journal && journal->Pdf() && journal->Pdf()->Path() == found);
	status = Journal::Load(path, &journal, kWork + "nope.pdf");
	CHECK_EQ(status.Code(), kStatusNotFound);
	CHECK(status.Message().find("nope.pdf") != std::string::npos);

	// A PDF moved along with the journal is found by its name.
	fixtures::Copy("text.pdf", "moved/lost.pdf");
	CHECK(Journal::Load(path, &journal).Ok());
}


// #pragma mark - Export


TEST(JournalExportPdf)
{
	auto pdf = OpenShared(fixtures::Copy("text.pdf", "export-bg.pdf"));
	if (!pdf)
		return;
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	SizeF pdfSize = journal->Pages()[0].size;
	Decorate(journal->Pages()[0]);
	TextElement note;
	note.text = "Zanzibar";
	note.size = 20;
	note.origin = {100, 200};
	journal->Pages()[0].layers[0].elements.push_back(note);
	journal->InsertPage(1);
	JournalPage& paper = journal->Pages()[1];
	paper.size = {400, 300};
	paper.background.style = kPaperIsoGraph;
	Decorate(paper);
	note.text = "Quokka";
	paper.layers[0].elements.push_back(note);
	// A hidden layer stays out.
	Layer hidden;
	hidden.visible = false;
	note.text = "Platypus";
	hidden.elements.push_back(note);
	paper.layers.push_back(hidden);
	journal->InsertPage(2);
	journal->Pages()[2].background.kind = kBackgroundImage;
	journal->Pages()[2].background.png = kPng;

	// The shell exports a copy on a worker thread; it shares the PDF.
	std::unique_ptr<Journal> copy(new Journal(*journal));
	CHECK(copy->Pdf() == journal->Pdf());
	std::string path = kWork + "export.pdf";
	CHECK(copy->ExportPdf(path).Ok());
	CHECK(!Exists(path + ".powerpage-tmp"));
	auto exported = fixtures::Open(path);
	CHECK(exported != nullptr);
	if (!exported)
		return;
	CHECK_EQ(exported->PageCount(), 5);
	SizeF size;
	exported->PageSize(0, &size);
	CHECK(Near(size.width, pdfSize.width, 0.5f));
	exported->PageSize(1, &size);
	CHECK(Near(size.width, 400) && Near(size.height, 300));
	// The PDF's own text and ours are both searchable.
	CHECK_EQ(Hits(*exported, "giraffe"), 3);
	std::vector<SearchHit> hits;
	CHECK_EQ(Hits(*exported, "Zanzibar", &hits), 1);
	if (hits.size() == 1) {
		CHECK_EQ(hits[0].page, 0);
		CHECK(Near(hits[0].boxes[0].left, 100, 2));
		CHECK(hits[0].boxes[0].top > 200 && hits[0].boxes[0].bottom < 230);
	}
	CHECK_EQ(Hits(*exported, "Quokka", &hits), 1);
	CHECK(hits.size() == 1 && hits[0].page == 1);
	CHECK_EQ(Hits(*exported, "Platypus"), 0);
	Bitmap bitmap;
	CHECK(exported->RenderPage(2, 1, &bitmap).Ok());
	CHECK(!bitmap.pixels.empty()
		&& (bitmap.pixels[bitmap.width * 10 + 10] & 0xffffff) == 0xff0000);

	// Some pages; never over the background PDF; bad indexes.
	CHECK(journal->ExportPdf(path, {1}).Ok());
	exported = fixtures::Open(path);
	CHECK(exported && exported->PageCount() == 1);
	CHECK_EQ(journal->ExportPdf(pdf->Path()).Code(), kStatusBadValue);
	CHECK_EQ(journal->ExportPdf("./" + pdf->Path()).Code(), kStatusBadValue);
	CHECK_EQ(journal->ExportPdf(path, {9}).Code(), kStatusBadValue);
}


TEST(JournalExportRotatedPage)
{
	auto pdf = OpenShared(fixtures::Copy("text.pdf", "rotated-bg.pdf"));
	if (!pdf)
		return;
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	CHECK(journal->RotatePage(0, 90).Ok());
	TextElement note;
	note.text = "Zanzibar";
	note.size = 20;
	note.origin = {100, 200};
	journal->Pages()[0].layers[0].elements.push_back(note);

	std::string path = kWork + "rotated.pdf";
	CHECK(journal->ExportPdf(path, {0}).Ok());
	auto exported = fixtures::Open(path);
	if (!exported)
		return;
	SizeF size;
	exported->PageSize(0, &size);
	CHECK(Near(size.width, journal->Pages()[0].size.width, 0.5f));
	CHECK(size.width > size.height);
	// Our text lands where it was put, in the page as displayed.
	std::vector<SearchHit> hits;
	CHECK_EQ(Hits(*exported, "Zanzibar", &hits), 1);
	if (hits.size() == 1) {
		CHECK(Near(hits[0].boxes[0].left, 100, 2));
		CHECK(hits[0].boxes[0].top > 200 && hits[0].boxes[0].bottom < 230);
	}
	CHECK_EQ(Hits(*exported, "giraffe"), 1);
}


TEST(JournalExportKeepsOcrLayer)
{
	auto pdf = OpenShared(fixtures::Copy("scan.pdf", "ocr-bg.pdf"));
	if (!pdf)
		return;
	{
		std::lock_guard<std::recursive_mutex> _(pdf->GetImpl()->lock);
		OcrWord word;
		word.text = "Wombat";
		word.box = {100, 100, 200, 120};
		AddOcrLayer(ThreadContext(), *pdf->GetImpl(), 0, {word});
	}
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	Stroke stroke;
	stroke.points = {{10, 10}, {100, 100}};
	journal->Pages()[0].layers[0].elements.push_back(stroke);
	std::string path = kWork + "ocr-export.pdf";
	CHECK(journal->ExportPdf(path).Ok());
	auto exported = fixtures::Open(path);
	if (!exported)
		return;
	std::vector<SearchHit> hits;
	CHECK_EQ(Hits(*exported, "Wombat", &hits), 1);
	PageText text;
	exported->GetPageText(0, &text);
	bool fromOcr = false;
	for (const TextLine& line : text.lines) {
		for (const TextWord& word : line.words)
			fromOcr = fromOcr || (word.text == "Wombat" && word.fromOcr);
	}
	CHECK(fromOcr);
}
