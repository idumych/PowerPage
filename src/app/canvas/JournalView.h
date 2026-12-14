/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_JOURNAL_VIEW_H
#define POWERPAGE_JOURNAL_VIEW_H

// The editing canvas (contract between the canvas and the window). The
// canvas owns drawing, the tools and undo; the window owns menus, toolbar,
// sidebar and dialogs and talks to the canvas only through this header.

#include <Messenger.h>
#include <String.h>
#include <View.h>

#include <memory>

#include "Journal.h"


class BBitmap;
class Renderer;


enum journal_tool {
	kToolPen = 0,
	kToolHighlighter,
	kToolEraser,
	kToolText,
	kToolImage,					// click places an image chosen in a panel
	kToolSelectRect,
	kToolSelectLasso,
	kToolSelectObject,			// click picks one element
	kToolVerticalSpace,			// drag moves everything below down/up
	kToolHand,
	kToolSelectText,			// selects the background PDF's text (and OCR
								// text); Copy copies it
	kToolStraighten				// PowerPage's straighten tool (background)
};

enum eraser_mode {
	kEraserStandard = 0,		// cuts strokes
	kEraserWhiteout,			// paints white
	kEraserDeleteStroke			// removes whole strokes it touches
};

// Xournal++'s "drawing types" for the pen and highlighter.
enum drawing_assist {
	kAssistNone = 0,
	kAssistRuler,				// straight lines
	kAssistShapes,				// shape recogniser
	kAssistRectangle,			// Ctrl (command key) from the centre,
	kAssistEllipse,				// Shift square / circle
	kAssistArrow,
	kAssistDoubleArrow
};

struct ToolSettings {
	int32				tool = kToolPen;
	uint32				color = 0xff000000;		// 0xAARRGGBB
	float				width = 1.41f;			// points
	pp::LineStyle		lineStyle = pp::kLineSolid;
	uint8				fillAlpha = 0;
	int32				eraserMode = kEraserStandard;
	int32				assist = kAssistNone;
	bool				pressure = true;		// use stylus pressure
	BString				font = "Sans";
	float				fontSize = 12;
};


enum {
	// Canvas -> target (the window). Every one carries "page" (int32, the
	// current page) and "count" (int32, pages).
	kMsgJournalChanged		= 'JnCh',	// "pages" int32[] changed, or none
										// for a structural change
	kMsgCurrentPageChanged	= 'JnPg',
	kMsgCanvasZoomChanged	= 'JnZm',	// "zoom" float, "mode" int32
	kMsgCanvasSelection		= 'JnSl',	// "has" bool
	kMsgCanvasUndoChanged	= 'JnUn',
	kMsgCanvasStraighten	= 'JnSt'	// "page" int32, "angle" float
};

enum zoom_mode {
	kZoomCustom = 0,
	kZoomFitPage,
	kZoomFitWidth
};


// The pages of a journal one under the other (continuous scrolling), PDF
// backgrounds rendered on the Renderer's thread, strokes drawn live.
class JournalView : public BView {
public:
								JournalView(pp::Journal* journal,
									Renderer* renderer);
	virtual						~JournalView();

			void				SetTarget(BMessenger target);

	// Tools
			void				SetToolSettings(const ToolSettings& settings);
			const ToolSettings&	GetToolSettings() const;
	// The layer new elements go to, on every page (clamped per page).
			void				SetCurrentLayer(int32 layer);
			int32				CurrentLayer() const;

	// Navigation and zoom
			int32				CurrentPage() const;
			void				GoToPage(int32 page);
			void				SetZoom(int32 mode, float zoom = 1);
			float				Zoom() const;
			int32				ZoomMode() const;
			void				ZoomIn();
			void				ZoomOut();

	// Edit commands (the window's Edit menu)
			bool				CanUndo() const;
			bool				CanRedo() const;
			BString				UndoLabel() const;
			BString				RedoLabel() const;
			void				Undo();
			void				Redo();
			bool				HasSelection() const;
			void				Cut();
			void				Copy();
			void				Paste();
			void				DeleteSelection();
			void				SelectAll();		// on the current page

	// The window changed the journal (page operations, layers, OCR,
	// straightening): re-layout and redraw. The window records undo for
	// its own page operations through Undo() (below).
			void				JournalChanged(bool structural);
			pp::UndoStack&		UndoHistory();

	// Find: hits from pp::Document::Search(), whose "page" is the
	// background PDF's page; the canvas shows them on the journal page that
	// has that PDF page as its background. current = the highlighted one.
			void				SetHighlights(
									const std::vector<pp::SearchHit>& hits,
									int32 current);
			void				ScrollToHit(int32 index);
	// Text selected with kToolSelectText ("" if none).
			BString				SelectedText() const;

	// Straighten tool preview (kToolStraighten): page < 0 or a NAN angle
	// ends it. The canvas reports the dragged angle as
	// kMsgCanvasStraighten; the window applies it.
			void				SetStraightenPreview(int32 page, float angle);
};


// Draws a page (background paper, a PDF render if given, visible layers)
// at scale pixels per point into view, top left at origin. For thumbnails
// and printing; the view may be a BBitmap's.
void DrawJournalPage(BView* view, const pp::JournalPage& page,
	float scale, BPoint origin, const BBitmap* pdfRender = nullptr);


#endif	// POWERPAGE_JOURNAL_VIEW_H
