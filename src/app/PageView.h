/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_PAGE_VIEW_H
#define POWERPAGE_PAGE_VIEW_H

#include <Messenger.h>
#include <String.h>
#include <View.h>

#include <map>
#include <memory>
#include <vector>

#include "Engine.h"


class BBitmap;
class Renderer;


// The pages of one document, one under the other (continuous scrolling),
// rendered on the Renderer's thread and cached. Zoom (fit page, fit width,
// actual size, custom), view rotation, the hand / select text / straighten
// tools, search hit highlights and the straighten preview.
//
// Notifications go to the target (the DocumentView): kMsgPageChanged,
// kMsgZoomChanged, kMsgSelectionChanged, kMsgStraightenAngle.
class PageView : public BView {
public:
								PageView(
									std::shared_ptr<pp::Document> document,
									Renderer* renderer);
	virtual						~PageView();

			void				SetTarget(BMessenger target)
									{ fTarget = target; }

	virtual	void				AttachedToWindow();
	virtual	void				FrameResized(float width, float height);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				ScrollTo(BPoint where);

			void				SetZoom(int32 mode, float zoom = 1);
			int32				ZoomMode() const { return fZoomMode; }
			float				Zoom() const { return fZoom; }
			void				ZoomIn();
			void				ZoomOut();

			void				RotateView(int32 delta);
			int32				ViewRotation() const { return fRotation; }

			void				GoToPage(int32 page);
			int32				CurrentPage() const { return fCurrentPage; }

			void				SetTool(int32 tool);
			int32				Tool() const { return fTool; }

	// The document's pages, sizes or contents changed.
			void				DocumentChanged(bool pagesMoved);

			void				SetHighlights(
									const std::vector<pp::SearchHit>& hits,
									int32 current);
			void				ScrollToHit(int32 index);

			bool				HasSelection() const
									{ return !fSelection.empty(); }
			BString				SelectedText() const;
			void				SelectAllOnPage();
			void				ClearSelection();

	// Preview of straightening page by angle (degrees, clockwise); NAN or
	// page < 0 ends it.
			void				SetStraightenPreview(int32 page, float angle);

private:
			struct Slot {
				BRect			frame;		// in view coordinates
				pp::SizeF		size;		// engine's displayed size, points
			};
			struct CacheEntry {
				BBitmap*		bitmap = NULL;
				float			scale = 0;
				int32			rotation = 0;
				uint64			revision = 0;
				BRect			clip;		// invalid = the whole page
			};
			struct SelectedWord {
				int32			page;
				pp::RectF		box;		// engine page coordinates
				BString			text;
				bool			lineEnd;
			};

			void				_Layout(bool keepPosition);
			void				_UpdateScrollBars();
			float				_FitScale(int32 mode) const;
			float				_ScreenScale() const;
			void				_SetScale(float scale, int32 mode);
			void				_UpdateCurrentPage();
			void				_RequestVisible();
			void				_Evict();
			BRect				_VisiblePart(int32 page) const;
			int32				_PageAt(BPoint where) const;

	// engine page coordinates (displayed, without the view rotation) <->
	// view coordinates
			BPoint				_ToView(int32 page, float x, float y) const;
			BRect				_ToView(int32 page, const pp::RectF& r) const;
			pp::RectF			_ToPage(int32 page, BRect viewRect) const;

			const pp::PageText*	_Text(int32 page);
			void				_SelectInRect(BRect rect);
			void				_DrawPage(int32 page, BRect updateRect);
			void				_Notify(uint32 what);

			std::shared_ptr<pp::Document> fDocument;
			Renderer*			fRenderer;
			BMessenger			fTarget;

			std::vector<Slot>	fSlots;
			std::map<int32, CacheEntry> fCache;
			std::map<int32, std::pair<uint64, pp::PageText> > fTexts;
			float				fDocumentWidth;
			float				fDocumentHeight;
			float				fScale;
			float				fZoom;
			int32				fZoomMode;
			int32				fRotation;
			int32				fGeneration;
			int32				fCurrentPage;

			int32				fTool;
			bool				fTracking;
			BPoint				fTrackStart;		// view (or screen) point
			BPoint				fTrackNow;
			BPoint				fScrollStart;

			std::vector<pp::SearchHit> fHits;
			int32				fCurrentHit;
			std::vector<SelectedWord> fSelection;

			int32				fPreviewPage;
			float				fPreviewAngle;
};


#endif	// POWERPAGE_PAGE_VIEW_H
