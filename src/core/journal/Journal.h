/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_JOURNAL_H
#define POWERPAGE_JOURNAL_H

// The journal: PowerPage's document model since it became a Xournal++-style
// note-taking and PDF-annotation app. A journal is a list of pages; each page
// has a background (paper, a page of a PDF, or an image) and layers of
// elements (pen and highlighter strokes, text, images) drawn over it.
//
// Clean-room: designed from Xournal++'s user documentation, its documented
// .xopp file format and screenshots only; no Xournal++ code was read.
//
// Portable C++17, no BeAPI types. Same conventions as Engine.h: lengths in
// points (1/72 inch), page coordinates with the origin top left of the page
// as displayed, colours 0xAARRGGBB.
//
// The background PDF is a pp::Document, so OCR, rotation and straightening
// (Engine.h) work on it unchanged; the journal follows those changes
// through SyncWithPdf().

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "Engine.h"


namespace pp {


// #pragma mark - Elements


struct PointF {
	float x = 0;
	float y = 0;
};

enum StrokeTool {
	kStrokePen = 0,
	kStrokeHighlighter,				// drawn translucent (alpha 0x7f)
	kStrokeWhiteout					// the eraser's whiteout mode
};

enum CapStyle {
	kCapRound = 0,
	kCapButt,
	kCapSquare
};

enum LineStyle {
	kLineSolid = 0,
	kLineDash,
	kLineDot,
	kLineDashDot
};

struct Stroke {
	StrokeTool tool = kStrokePen;
	uint32_t color = 0xff000000;
	float width = 1.41f;			// nominal width, points
	LineStyle style = kLineSolid;
	CapStyle cap = kCapRound;
	// Fill the closed outline with this alpha (0 = not filled).
	uint8_t fillAlpha = 0;
	std::vector<PointF> points;		// at least 2
	// Pressure strokes: the width of each segment (points.size() - 1
	// entries, all > 0), as .xopp stores them; empty = width throughout.
	// The canvas turns stylus pressure into these when drawing.
	std::vector<float> widths;

	float SegmentWidth(size_t i) const
		{ return widths.empty() ? width : widths[i]; }
};

struct TextElement {
	std::string text;				// UTF-8, may contain '\n'
	std::string font = "Sans";		// family name
	float size = 12;				// points
	PointF origin;					// top left of the first line
	uint32_t color = 0xff000000;
};

struct ImageElement {
	RectF rect;						// where it is drawn on the page
	std::string png;				// the image, PNG-encoded bytes
};

typedef std::variant<Stroke, TextElement, ImageElement> Element;

// Bounding box of an element, strokes including half their width.
RectF ElementBounds(const Element& element);
// Is the point within radius of the stroke's line (and its width)?
bool HitTest(const Stroke& stroke, PointF point, float radius);
// Distance from p to the segment ab, for PointF or any {x, y} type.
template<typename Point>
double
SegmentDistance(Point p, Point a, Point b)
{
	double dx = b.x - a.x;
	double dy = b.y - a.y;
	double length2 = dx * dx + dy * dy;
	double t = 0;
	if (length2 > 0)
		t = std::min(1.0, std::max(0.0,
			((p.x - a.x) * dx + (p.y - a.y) * dy) / length2));
	return std::hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
}
// Moves and scales an element: p' = p * scale + offset, per axis.
// Stroke widths and text sizes scale by the mean of the two factors.
void TransformElement(Element& element, PointF offset, PointF scale);


// #pragma mark - Pages


enum BackgroundKind {
	kBackgroundPaper = 0,			// a colour and a ruling style
	kBackgroundPdf,					// a page of the journal's background PDF
	kBackgroundImage				// a bitmap stretched over the page
};

// The .xopp style names, in brackets.
enum PaperStyle {
	kPaperPlain = 0,				// "plain"
	kPaperRuled,					// "ruled": horizontal lines
	kPaperLined,					// "lined": lines plus a margin line
	kPaperStaves,					// "staves": music staves
	kPaperGraph,					// "graph": squares
	kPaperDotted,					// "dotted"
	kPaperIsoDotted,				// "isodotted"
	kPaperIsoGraph					// "isograph"
};

struct Background {
	BackgroundKind kind = kBackgroundPaper;
	PaperStyle style = kPaperPlain;
	uint32_t color = 0xffffffff;	// paper colour
	// .xopp's "config": "key=value,..." (r1 spacing, m1 margin, lw line
	// width, f1/f2 colours, rm, bli/blw bold lines), kept as read.
	std::string config;
	int pdfPage = -1;				// kBackgroundPdf: 0-based page of the PDF
	std::string png;				// kBackgroundImage: PNG-encoded bytes
};

struct Layer {
	std::string name;				// empty = "Layer N"
	bool visible = true;
	std::vector<Element> elements;	// in drawing order
};

struct JournalPage {
	SizeF size = {595.27559f, 841.88976f};	// A4 portrait
	Background background;
	std::vector<Layer> layers = {Layer()};	// bottom to top, at least one
};


// #pragma mark - Journal


class Journal {
public:
	// A new journal of one blank page.
								Journal();
	// One kBackgroundPdf page per page of the PDF, at its size.
	static	Status				FromPdf(std::shared_ptr<Document> pdf,
									std::unique_ptr<Journal>* _journal);
	// Reads a .xopp (or old .xoj) file. A background PDF it names is
	// opened from the path it gives, then next to the journal file; or
	// from pdfPath when given (a PDF the user found after it moved). A
	// missing PDF returns kStatusNotFound, its Message() naming the path.
	static	Status				Load(const std::string& path,
									std::unique_ptr<Journal>* _journal,
									const std::string& pdfPath
										= std::string());

	// Writes a .xopp file (gzip-compressed XML). The background PDF is
	// referenced by its path; when it has unsaved changes (OCR,
	// straightening) it is saved first, in place, or next to the journal
	// as "<journal>.bg.pdf" when it came from no file.
			Status				Save(const std::string& path);
	// Writes a PDF: each page's background with its visible layers drawn
	// on top as vector graphics; PDF-background pages keep their text and
	// OCR layer, so the result stays searchable.
			Status				ExportPdf(const std::string& path,
									const std::vector<int>& pages
										= {}) const;	// {} = all

	// The .xopp file it was loaded from or last saved to; empty if none.
			const std::string&	Path() const { return fPath; }
			bool				IsModified() const { return fModified; }
			void				SetModified(bool modified = true);

	// The background PDF, if any. Rotation, straightening and OCR are done
	// on it through Engine.h; call SyncWithPdf() afterwards.
			std::shared_ptr<Document> Pdf() const { return fPdf; }
	// Brings the sizes of PDF-background pages in line with the PDF's
	// pages (after a rotation of a PDF page) and rotates their elements
	// with the page, about the page centre.
			void				SyncWithPdf();

			std::vector<JournalPage>& Pages() { return fPages; }
			const std::vector<JournalPage>& Pages() const { return fPages; }

	// Page operations. Inserted pages copy the size and paper of the page
	// "like" (-1: A4, plain white).
			void				InsertPage(int index, int like = -1);
			void				DeletePage(int index);
			void				MovePage(int from, int to);
	// Rotates a page and everything on it by a multiple of 90 degrees
	// (clockwise). For a PDF background the PDF page's /Rotate changes.
			Status				RotatePage(int index, int degrees);

	// Increases on every change made through this class or SetModified().
			uint64_t			Revision() const { return fRevision; }

private:
			std::string			fPath;
			bool				fModified = false;
			uint64_t			fRevision = 0;
			std::shared_ptr<Document> fPdf;
			// The /Rotate of each PDF page when last synced, so that
			// SyncWithPdf() knows which way a page turned.
			std::vector<int>	fPdfRotations;
			std::vector<JournalPage> fPages;
};


// #pragma mark - Editing helpers


// The parts of a stroke left after erasing a circle of the given radius
// ("standard" eraser): none, the stroke unchanged, or several pieces.
std::vector<Stroke> EraseFromStroke(const Stroke& stroke, PointF center,
	float radius);

// Shape recogniser: if the stroke looks like a line, rectangle, triangle,
// circle or ellipse, an idealised stroke for it; otherwise false. Keeps the
// stroke's tool, colour and width.
bool RecognizeShape(const Stroke& stroke, Stroke* _shape);

// Undo history of page snapshots. Every edit records the pages it changes
// (before and after) or a whole-journal snapshot for page operations.
// shortcut: snapshots of whole pages, memory grows with page size x steps;
// switch to per-element changes if large notebooks become slow.
class UndoStack {
public:
	// Call before changing pages; then Commit() after the change.
			void				Begin(const Journal& journal,
									const std::vector<int>& pages,
									const std::string& label);
	// Page insert/delete/move: snapshot of every page.
			void				BeginStructural(const Journal& journal,
									const std::string& label);
			void				Commit(const Journal& journal);

			bool				CanUndo() const;
			bool				CanRedo() const;
			// "Undo pen stroke"; empty when there is nothing to undo.
			std::string			UndoLabel() const;
			std::string			RedoLabel() const;
	// Return the page indexes that changed (all for a structural step).
			std::vector<int>	Undo(Journal& journal,
									bool* _structural = nullptr);
			std::vector<int>	Redo(Journal& journal,
									bool* _structural = nullptr);
	// The journal was saved here: undoing or redoing back to this step
	// leaves it unmodified.
			void				SetSaved();
			void				Clear();

			size_t				limit = 100;

private:
	struct Step {
		std::string label;
		bool structural = false;
		std::vector<int> pages;
		std::vector<JournalPage> before;
		std::vector<JournalPage> after;
	};
			std::vector<Step>	fSteps;
			size_t				fNext = 0;	// steps [0, fNext) can be undone
			size_t				fSaved = 0;	// fNext when saved, or kNotSaved
	static	const size_t		kNotSaved = (size_t)-1;
			Step				fPending;
			bool				fHavePending = false;
};


}	// namespace pp


#endif	// POWERPAGE_JOURNAL_H
