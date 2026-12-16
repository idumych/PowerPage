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

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Journal.h"


class BBitmap;
class Renderer;
class TextEditor;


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
	// Puts an open text box on its page, before the journal is saved,
	// closed or changed from outside the canvas.
			void				EndTextEdit() { _EndTextEdit(); }
	// An open text box differs from what it will put back on the page; the
	// tab shows "*" for it too. Notified as kMsgCanvasUndoChanged.
			bool				HasTextChanges() const;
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

	// The image kToolImage places (PNG-encoded); each click places it
	// again until another is set. "" = none, clicks do nothing.
			void				SetPlacementImage(const std::string& png);

	virtual	void				AttachedToWindow();
	virtual	void				FrameResized(float width, float height);
	virtual	void				WindowActivated(bool active);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				ScrollTo(BPoint where);

private:
			enum Action {
				kActionNone = 0,
				kActionDraw,			// pen, highlighter, whiteout
				kActionErase,
				kActionSelectRect,
				kActionSelectLasso,
				kActionMove,			// the selection
				kActionResize,
				kActionVerticalSpace,
				kActionPan,
				kActionSelectText,
				kActionStraighten
			};
			struct CacheEntry {
				BBitmap*		bitmap = NULL;
				float			scale = 0;
				uint64			revision = 0;
				BRect			clip;		// invalid = the whole page
			};
			struct SelectedWord {
				int32			page;		// journal page
				pp::RectF		box;
				BString			text;
				bool			lineEnd;
			};

	// Layout, zoom and the PDF renders
			void				_Layout(bool keepPosition);
			void				_UpdateScrollBars();
			float				_FitScale(int32 mode) const;
			void				_SetScale(float scale, int32 mode);
			void				_UpdateCurrentPage();
			int32				_PdfPage(int32 page) const;
			void				_RequestVisible();
			void				_Evict();
			void				_PageRendered(BMessage* message);

	// Coordinates
			int32				_PageAt(BPoint where) const;
			BPoint				_ToView(int32 page, pp::PointF point) const;
			BRect				_ToView(int32 page,
									const pp::RectF& rect) const;
			pp::PointF			_ToPage(int32 page, BPoint where) const;
			int32				_Layer(int32 page) const;

	// Drawing
			void				_DrawPage(int32 page, BRect updateRect);
			void				_DrawSelection(BRect updateRect);
			void				_InvalidatePage(int32 page,
									const pp::RectF& rect, float extra = 0);

	// Tools
			void				_UpdateCursor();
			float				_EraserRadius() const;
			void				_StartStroke(int32 page, BPoint where,
									bool whiteout);
			void				_ContinueStroke(BPoint where);
			void				_FinishStroke();
			float				_Pressure() const;
			void				_EraseAt(pp::PointF point,
									std::vector<pp::RectF>& bounds);
			void				_EraseAlong(pp::PointF from, pp::PointF to);
			void				_PlaceImage(int32 page, BPoint where);
			void				_StartVerticalSpace(int32 page,
									BPoint where);
			void				_SelectInArea(bool lasso, BRect rect);
			void				_SelectAt(int32 page, BPoint where);
			bool				_StartSelectionDrag(BPoint where);
			void				_DragSelection(BPoint where);
			void				_MoveSelectionBy(float dx, float dy);

	// The text tool's editor
			void				_StartTextEdit(int32 page, BPoint where);
			void				_EndTextEdit();
			void				_TextEdited();

	// Selection
			void				_Select(int32 page, int32 layer,
									const std::vector<int32>& indices);
			void				_ClearSelection();
			void				_UpdateSelectionBox();
			std::vector<pp::Element> _SelectedElements() const;
			void				_ClearTextSelection();
			const pp::PageText*	_Text(int32 page);
			void				_SelectTextInRect(BRect rect);

	// Undo: an edit made in one go, or one made live from a snapshot
			void				_EditPage(int32 page, const char* label,
									const std::function<void(
										pp::JournalPage&)>& change);
			void				_BeginLiveEdit(int32 page);
			void				_CommitLiveEdit(const char* label);
			void				_CancelLiveEdit();
			void				_AfterUndoRedo(const std::vector<int>& pages,
									bool structural);
			bool				_PageResized(int32 page) const;

			void				_Notify(uint32 what);
			void				_NotifyChanged(int32 page);

			pp::Journal*		fJournal;
			Renderer*			fRenderer;
			BMessenger			fTarget;
			ToolSettings		fSettings;
			int32				fLayer;
			pp::UndoStack		fUndo;
			std::string			fPlacementImage;

			std::vector<BRect>	fFrames;		// of the pages, view coords
			std::map<int32, CacheEntry> fCache;	// by PDF page
			std::map<int32, std::pair<uint64, pp::PageText> > fTexts;
			float				fDocumentWidth;
			float				fDocumentHeight;
			float				fScale;
			float				fZoom;
			int32				fZoomMode;
			int32				fGeneration;
			int32				fCurrentPage;

	// The gesture under way
			int32				fAction;
			int32				fActionPage;
			BPoint				fStart;			// view (screen for panning)
			BPoint				fNow;
			BPoint				fScrollStart;
			pp::PointF			fLastPoint;		// page coordinates
			pp::Stroke			fStroke;
			float				fLastPressure;	// < 0: no stylus
			std::vector<pp::PointF> fLasso;
			int32				fHandle;
			bool				fEdited;
			int32				fEditPage;
			pp::JournalPage		fBefore;
			std::vector<std::pair<int32, int32> > fMoving;	// layer, index
			std::vector<pp::Element> fMovingOriginal;

	// The element selection: elements of one layer of one page
			int32				fSelectionPage;
			int32				fSelectionLayer;
			std::vector<int32>	fSelection;		// ascending
			pp::RectF			fSelectionBox;
			pp::RectF			fSelectionStartBox;

			TextEditor*			fTextEditor;
			int32				fTextPage;
			int32				fTextLayer;
			int32				fTextIndex;		// -1: a new text
			bool				fTextChanged;	// last notified HasTextChanges()
			pp::TextElement		fText;

			std::vector<pp::SearchHit> fHits;
			int32				fCurrentHit;
			std::vector<SelectedWord> fTextSelection;

			int32				fPreviewPage;
			float				fPreviewAngle;
};


// Draws a page (background paper, a PDF render if given, visible layers)
// at scale pixels per point into view, top left at origin. For thumbnails
// and printing; the view may be a BBitmap's.
void DrawJournalPage(BView* view, const pp::JournalPage& page,
	float scale, BPoint origin, const BBitmap* pdfRender = nullptr);


#endif	// POWERPAGE_JOURNAL_VIEW_H
