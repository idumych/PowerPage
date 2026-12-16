/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The portable journal: geometry, the eraser, undo, page operations and
// paper rulings. Runs with either engine.

#include <cmath>

#include "Journal.h"
#include "Test.h"

using namespace pp;


namespace {


bool
Near(float a, float b, float tolerance = 0.01f)
{
	return std::fabs(a - b) <= tolerance;
}


Stroke
Line(float x0, float y0, float x1, float y1, int segments = 10)
{
	Stroke stroke;
	for (int i = 0; i <= segments; i++) {
		float t = (float)i / segments;
		stroke.points.push_back({x0 + t * (x1 - x0), y0 + t * (y1 - y0)});
	}
	return stroke;
}


const Stroke&
StrokeAt(const JournalPage& page, size_t index)
{
	return std::get<Stroke>(page.layers[0].elements[index]);
}


}	// namespace


// #pragma mark - Geometry


TEST(JournalElementBounds)
{
	Stroke stroke = Line(10, 20, 110, 20, 2);
	stroke.width = 2;
	RectF box = ElementBounds(stroke);
	CHECK(Near(box.left, 9) && Near(box.right, 111));
	CHECK(Near(box.top, 19) && Near(box.bottom, 21));
	// The widest segment counts.
	stroke.widths = {1, 6};
	box = ElementBounds(stroke);
	CHECK(Near(box.top, 17) && Near(box.bottom, 23));

	TextElement text;
	text.text = "abc\nde";
	text.origin = {5, 6};
	box = ElementBounds(text);
	CHECK(Near(box.left, 5) && Near(box.top, 6));
	CHECK(box.right > 5 + 12 && box.bottom > 6 + 24);

	ImageElement image;
	image.rect = {50, 40, 10, 0};		// reversed corners
	box = ElementBounds(image);
	CHECK(Near(box.left, 10) && Near(box.right, 50) && Near(box.top, 0));
}


TEST(JournalHitTest)
{
	Stroke stroke = Line(0, 0, 100, 0, 1);
	stroke.width = 4;
	CHECK(HitTest(stroke, {50, 2.5f}, 1));
	CHECK(!HitTest(stroke, {50, 3.5f}, 1));
	CHECK(!HitTest(stroke, {104, 0}, 1));
	CHECK(HitTest(stroke, {102.5f, 0}, 1));
}


TEST(JournalTransformElement)
{
	Element element = Line(0, 0, 10, 10, 1);
	std::get<Stroke>(element).width = 2;
	std::get<Stroke>(element).widths = {4};
	TransformElement(element, {5, 5}, {2, 4});
	const Stroke& stroke = std::get<Stroke>(element);
	CHECK(Near(stroke.points[1].x, 25) && Near(stroke.points[1].y, 45));
	CHECK(Near(stroke.width, 6) && Near(stroke.widths[0], 12));

	Element text = TextElement();
	TransformElement(text, {1, 2}, {2, 2});
	CHECK(Near(std::get<TextElement>(text).size, 24));
	CHECK(Near(std::get<TextElement>(text).origin.y, 2));

	ImageElement picture;
	picture.rect = {0, 0, 10, 10};
	Element image = picture;
	TransformElement(image, {0, 0}, {-1, 1});		// mirrored
	RectF rect = std::get<ImageElement>(image).rect;
	CHECK(Near(rect.left, -10) && Near(rect.right, 0));
}


// #pragma mark - Eraser


TEST(JournalEraseMiddle)
{
	Stroke stroke = Line(0, 0, 100, 0);
	stroke.color = 0xffff0000;
	for (int i = 0; i < 10; i++)
		stroke.widths.push_back(1 + i);
	std::vector<Stroke> pieces = EraseFromStroke(stroke, {50, 0}, 5);
	CHECK_EQ(pieces.size(), (size_t)2);
	if (pieces.size() != 2)
		return;
	const Stroke& left = pieces[0];
	const Stroke& right = pieces[1];
	// Cut within the radius plus half the segment's width (5 there, 6 here).
	CHECK(Near(left.points.front().x, 0) && Near(left.points.back().x, 42.5f));
	CHECK(Near(right.points.front().x, 58) && Near(right.points.back().x, 100));
	CHECK_EQ(left.color, stroke.color);
	// Per-segment widths kept: the cut segment (40..50) keeps width 5.
	CHECK_EQ(left.widths.size() + 1, left.points.size());
	CHECK_EQ(right.widths.size() + 1, right.points.size());
	CHECK(Near(left.widths.back(), 5));
	CHECK(Near(right.widths.front(), 6));
	CHECK(Near(right.widths.back(), 10));
}


TEST(JournalEraseEdges)
{
	Stroke stroke = Line(0, 0, 100, 0);
	// Missed: the stroke itself.
	std::vector<Stroke> pieces = EraseFromStroke(stroke, {50, 20}, 5);
	CHECK(pieces.size() == 1 && pieces[0].points.size() == 11);
	// All of it.
	CHECK(EraseFromStroke(stroke, {50, 0}, 80).empty());
	// One end.
	pieces = EraseFromStroke(stroke, {100, 0}, 15);
	CHECK(pieces.size() == 1
		&& Near(pieces[0].points.back().x, 85 - stroke.width / 2));
	CHECK(pieces[0].widths.empty());
	// A dot (both points the same).
	Stroke dot = Line(10, 10, 10, 10, 1);
	CHECK(EraseFromStroke(dot, {10, 11}, 2).empty());
	CHECK_EQ(EraseFromStroke(dot, {20, 20}, 2).size(), (size_t)1);
	Stroke click = dot;
	click.points.resize(1);
	CHECK(EraseFromStroke(click, {10, 11}, 2).empty());
	CHECK_EQ(EraseFromStroke(click, {20, 20}, 2).size(), (size_t)1);
	// The edge of a thick stroke, where HitTest() hits it, is cut too.
	Stroke thick = Line(0, 0, 100, 0);
	thick.width = 10;
	CHECK(HitTest(thick, {50, 5.5f}, 1));
	CHECK_EQ(EraseFromStroke(thick, {50, 5.5f}, 1).size(), (size_t)2);
}


// #pragma mark - Undo


TEST(JournalUndoStack)
{
	Journal journal;
	UndoStack undo;
	CHECK(!undo.CanUndo() && !undo.CanRedo());
	CHECK(undo.UndoLabel().empty() && undo.RedoLabel().empty());

	undo.Begin(journal, {0}, "pen stroke");
	journal.Pages()[0].layers[0].elements.push_back(Line(0, 0, 10, 10));
	undo.Commit(journal);
	CHECK(undo.CanUndo());
	CHECK_EQ(undo.UndoLabel(), std::string("Undo pen stroke"));

	bool structural = true;
	std::vector<int> changed = undo.Undo(journal, &structural);
	CHECK(changed.size() == 1 && changed[0] == 0);
	CHECK(!structural);
	CHECK(journal.Pages()[0].layers[0].elements.empty());
	// back where it started, which counts as saved
	CHECK(!journal.IsModified());
	CHECK(undo.CanRedo());
	CHECK_EQ(undo.RedoLabel(), std::string("Redo pen stroke"));
	undo.Redo(journal);
	CHECK_EQ(journal.Pages()[0].layers[0].elements.size(), (size_t)1);

	// Structural steps restore the page list.
	undo.BeginStructural(journal, "new page");
	journal.InsertPage(1, 0);
	undo.Commit(journal);
	CHECK_EQ(journal.Pages().size(), (size_t)2);
	changed = undo.Undo(journal, &structural);
	CHECK(structural);
	CHECK_EQ(journal.Pages().size(), (size_t)1);
	CHECK_EQ(changed.size(), (size_t)1);

	// A new step drops the redo history.
	undo.Begin(journal, {0}, "eraser");
	undo.Commit(journal);
	CHECK(!undo.CanRedo());

	// The oldest steps go past the limit.
	undo.Clear();
	undo.limit = 3;
	for (int i = 0; i < 5; i++) {
		undo.Begin(journal, {0}, "step " + std::to_string(i));
		undo.Commit(journal);
	}
	int steps = 0;
	while (undo.CanUndo()) {
		undo.Undo(journal);
		steps++;
	}
	CHECK_EQ(steps, 3);
	CHECK_EQ(undo.RedoLabel(), std::string("Redo step 2"));
}


namespace {


// An edit as the app makes it: a step, then the modified flag.
void
Edit(Journal& journal, UndoStack& undo)
{
	undo.Begin(journal, {0}, "pen stroke");
	journal.Pages()[0].layers[0].elements.push_back(Line(0, 0, 10, 10));
	undo.Commit(journal);
	journal.SetModified();
}


}	// namespace


TEST(JournalUndoSavedState)
{
	Journal journal;
	UndoStack undo;
	Edit(journal, undo);
	journal.SetModified(false);
	undo.SetSaved();

	Edit(journal, undo);
	CHECK(journal.IsModified());
	undo.Undo(journal);
	CHECK(!journal.IsModified());
	undo.Redo(journal);
	CHECK(journal.IsModified());
	undo.Undo(journal);
	undo.Undo(journal);
	CHECK(journal.IsModified());
	undo.Redo(journal);
	CHECK(!journal.IsModified());

	// A new step after undoing past the save: no way back to it.
	undo.Undo(journal);
	Edit(journal, undo);
	undo.Undo(journal);
	CHECK(journal.IsModified());
	undo.Redo(journal);
	CHECK(journal.IsModified());

	// Saved, then the history goes (a PDF change): every step differs
	// from the file now.
	journal.SetModified(false);
	undo.SetSaved();
	Edit(journal, undo);
	undo.Clear();
	Edit(journal, undo);
	undo.Undo(journal);
	CHECK(journal.IsModified());

	// The saved step falls off the bottom of the history.
	undo.Clear();
	undo.limit = 2;
	journal.SetModified(false);
	undo.SetSaved();
	for (int i = 0; i < 3; i++)
		Edit(journal, undo);
	while (undo.CanUndo()) {
		undo.Undo(journal);
		CHECK(journal.IsModified());
	}

	// A journal that starts modified (made in memory, never saved): its
	// start is not a saved state.
	Journal unsaved;
	unsaved.SetModified();
	UndoStack fresh;
	Edit(unsaved, fresh);
	fresh.Undo(unsaved);
	CHECK(unsaved.IsModified());
}


// #pragma mark - Pages


TEST(JournalPageOperations)
{
	Journal journal;
	CHECK_EQ(journal.Pages().size(), (size_t)1);
	journal.Pages()[0].size = {300, 200};
	journal.Pages()[0].background.style = kPaperGraph;

	journal.InsertPage(1, 0);
	CHECK(journal.IsModified());
	CHECK_EQ(journal.Pages().size(), (size_t)2);
	CHECK(Near(journal.Pages()[1].size.width, 300));
	CHECK_EQ(journal.Pages()[1].background.style, kPaperGraph);
	CHECK_EQ(journal.Pages()[1].layers.size(), (size_t)1);
	journal.InsertPage(0);
	CHECK(Near(journal.Pages()[0].size.width, 595.27559f));
	CHECK_EQ(journal.Pages()[0].background.style, kPaperPlain);

	journal.Pages()[0].layers[0].name = "first";
	journal.MovePage(0, 2);
	CHECK_EQ(journal.Pages()[2].layers[0].name, std::string("first"));
	journal.DeletePage(2);
	journal.DeletePage(0);
	CHECK_EQ(journal.Pages().size(), (size_t)1);
	journal.DeletePage(0);		// the last page stays
	CHECK_EQ(journal.Pages().size(), (size_t)1);
}


TEST(JournalRotatePaperPage)
{
	Journal journal;
	JournalPage& page = journal.Pages()[0];
	page.size = {200, 100};
	page.layers[0].elements.push_back(Line(10, 20, 30, 20, 1));
	TextElement text;
	text.text = "x";
	text.origin = {50, 40};
	page.layers[0].elements.push_back(text);
	RectF before = ElementBounds(text);

	CHECK(journal.RotatePage(0, 90).Ok());
	const JournalPage& turned = journal.Pages()[0];
	CHECK(Near(turned.size.width, 100) && Near(turned.size.height, 200));
	// Clockwise: (x, y) -> (height - y, x).
	const Stroke& stroke = StrokeAt(turned, 0);
	CHECK(Near(stroke.points[0].x, 80) && Near(stroke.points[0].y, 10));
	CHECK(Near(stroke.points[1].x, 80) && Near(stroke.points[1].y, 30));
	// Text keeps its shape; its centre turns with the page.
	RectF box = ElementBounds(turned.layers[0].elements[1]);
	CHECK(Near(box.Width(), before.Width()));
	CHECK(Near((box.left + box.right) / 2,
		100 - (before.top + before.bottom) / 2));
	CHECK(Near((box.top + box.bottom) / 2, (before.left + before.right) / 2));

	CHECK(journal.RotatePage(0, -90).Ok());
	CHECK(Near(StrokeAt(journal.Pages()[0], 0).points[0].x, 10));
	CHECK(Near(StrokeAt(journal.Pages()[0], 0).points[0].y, 20));
	CHECK(journal.RotatePage(0, 180).Ok());
	CHECK(Near(StrokeAt(journal.Pages()[0], 0).points[0].x, 190));
	CHECK(Near(StrokeAt(journal.Pages()[0], 0).points[0].y, 80));
	CHECK(!journal.RotatePage(0, 45).Ok());
	CHECK(!journal.RotatePage(3, 90).Ok());
}


// Works with both engines: the stub reads page counts and rotations too.
TEST(JournalPdfPages)
{
	std::unique_ptr<Document> document;
	if (!Document::Open("tests/data/smoke.pdf", &document).Ok()) {
		CHECK(false);
		return;
	}
	std::shared_ptr<Document> pdf(std::move(document));
	std::unique_ptr<Journal> journal;
	CHECK(Journal::FromPdf(pdf, &journal).Ok());
	if (!journal)
		return;
	CHECK_EQ((int)journal->Pages().size(), pdf->PageCount());
	CHECK(journal->Pdf() == pdf);
	CHECK(journal->Path().empty());
	JournalPage& page = journal->Pages()[0];
	CHECK_EQ(page.background.kind, kBackgroundPdf);
	CHECK_EQ(page.background.pdfPage, 0);
	SizeF size;
	pdf->PageSize(0, &size);
	CHECK(Near(page.size.width, size.width));
	page.layers[0].elements.push_back(Line(10, 20, 30, 20, 1));

	// The PDF page turns, and the ink with it.
	CHECK(journal->RotatePage(0, 90).Ok());
	CHECK_EQ(pdf->PageRotation(0), 90);
	const JournalPage& turned = journal->Pages()[0];
	CHECK(Near(turned.size.width, size.height));
	CHECK(Near(turned.size.height, size.width));
	CHECK(Near(StrokeAt(turned, 0).points[0].x, size.height - 20));
	CHECK(Near(StrokeAt(turned, 0).points[0].y, 10));

	// A rotation made on the PDF directly, picked up by SyncWithPdf().
	pdf->SetPageRotation(0, 0);
	journal->SetModified(false);
	journal->SyncWithPdf();
	CHECK(journal->IsModified());
	CHECK(Near(journal->Pages()[0].size.width, size.width));
	CHECK(Near(StrokeAt(journal->Pages()[0], 0).points[0].x, 10));
	CHECK(Near(StrokeAt(journal->Pages()[0], 0).points[0].y, 20));
	journal->SetModified(false);
	journal->SyncWithPdf();
	CHECK(!journal->IsModified());

	// Pages like a PDF page are paper of its size.
	journal->InsertPage(1, 0);
	CHECK_EQ(journal->Pages()[1].background.kind, kBackgroundPaper);
	CHECK(Near(journal->Pages()[1].size.width, size.width));
}
