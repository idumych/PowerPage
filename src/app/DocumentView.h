/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_DOCUMENT_VIEW_H
#define POWERPAGE_DOCUMENT_VIEW_H

#include <Entry.h>
#include <String.h>
#include <View.h>

#include <functional>
#include <memory>
#include <vector>

#include "Engine.h"


class BButton;
class BGroupView;
class BOutlineListView;
class BSlider;
class BSplitView;
class BStringView;
class BTabView;
class BTextView;
class PageView;
class Renderer;
class ThumbnailView;


// One open document: the side pane (thumbnails, bookmarks, recognised
// text), the page view and the straighten bar. Runs the document's jobs
// (OCR, straightening, rotation, saving) and its searches off the window
// thread. Tells the window about changes with kMsgPageChanged,
// kMsgZoomChanged, kMsgDocumentChanged, kMsgSelectionChanged and
// kMsgStatusText (all with "source" = this).
class DocumentView : public BView {
public:
								DocumentView(
									std::shared_ptr<pp::Document> document,
									const char* name);
	virtual						~DocumentView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			std::shared_ptr<pp::Document> Document() const
									{ return fDocument; }
			PageView*			Pages() const { return fPageView; }
			BString				Title() const;
			void				SetTitle(const char* title)
									{ fTitle = title; }
			bool				IsBusy() const { return fBusy; }

			void				ShowSidePane(bool show);
			bool				IsSidePaneShown() const;
			void				ShowPaneTab(int32 tab);

	// Searching: hits for query, starting at the current page; Next/
	// Previous step through them.
			void				Find(const BString& query, bool caseSensitive,
									bool backwards);
			void				ClearFind();
			int32				HitCount() const { return fHits.size(); }
			int32				CurrentHit() const { return fCurrentHit; }
			bool				IsSearching() const { return fSearching; }

	// "3 of 4 pages have text" etc. for the status bar
			BString				TextState() const;

			void				InsertImages(const std::vector<BString>& paths,
									int32 index);
			status_t			Save(const char* path);

private:
			void				_Notify(uint32 what);
			void				_DocumentChanged(bool pagesMoved);
			void				_UpdateTextPane();
			void				_LoadOutline();
			void				_StartStraighten(int32 page, float angle);
			void				_EndStraighten(bool apply);
			void				_RunJob(const char* title, uint32 kind,
									std::function<pp::Status(
										pp::ProgressFunc)> work,
									bool pagesMoved = false);
			void				_JobDone(BMessage* message);
			void				_Report(const BString& text);
			std::function<pp::Status(pp::ProgressFunc)>
									_KeepingTrackOfText(
										const std::vector<int>& pages,
										std::function<pp::Status(
											pp::ProgressFunc)> work);

			std::shared_ptr<pp::Document> fDocument;
			Renderer*			fRenderer;
			BString				fTitle;

			BSplitView*			fSplit;
			BTabView*			fSideTabs;
			ThumbnailView*		fThumbnails;
			BOutlineListView*	fOutline;
			BTextView*			fTextView;
			BStringView*		fTextInfo;
			PageView*			fPageView;

			BGroupView*			fStraightenBar;
			BStringView*		fStraightenLabel;
			BSlider*			fStraightenSlider;
			BStringView*		fStraightenValue;
			int32				fStraightenPage;

			bool				fBusy;
			bool				fSearching;
			int32				fSearchGeneration;
			BString				fQuery;
			bool				fQueryCase;
			std::vector<pp::SearchHit> fHits;
			int32				fCurrentHit;
			bool				fPendingBackwards;
			// pages whose OCR text the last straightening removed
			std::shared_ptr<std::vector<int> > fLostText;
};


#endif	// POWERPAGE_DOCUMENT_VIEW_H
