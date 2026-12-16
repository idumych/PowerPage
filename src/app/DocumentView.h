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
#include <string>
#include <vector>

#include "Journal.h"


class BGroupView;
class BOutlineListView;
class BSlider;
class BSplitView;
class BStringView;
class BTabView;
class JournalView;
class LayersView;
class Renderer;
class ThumbnailView;


// One open journal: the sidebar (Pages, Outline, Layers, laid out as
// Xournal++'s), the canvas (JournalView) and PowerPage's straighten bar.
// Carries out the Journal menu's page, paper and layer commands, undoably
// through the canvas's undo history, and runs the jobs on the background
// PDF (OCR, straightening) and its searches off the window thread. Tells
// the window about changes with kMsgDocumentChanged, kMsgSearchDone and
// kMsgStatusText (all with "source" = this).
class DocumentView : public BView {
public:
								DocumentView(
									std::unique_ptr<pp::Journal> journal,
									const char* title);
	virtual						~DocumentView();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			pp::Journal*		Journal() const { return fJournal.get(); }
			JournalView*		Canvas() const { return fCanvas; }
	// The tab's name, with "*" in front while there are unsaved changes
			BString				Title() const;
			void				SetTitle(const char* title)
									{ fTitle = title; }
	// The name without "*" or an extension ("Untitled", "lecture")
			BString				BaseName() const;
			bool				IsBusy() const { return fBusy; }

			int32				CurrentPage() const;
			int32				PageCount() const;
	// The current page's layer that new elements go to
			int32				CurrentLayer() const;

			void				ShowSidePane(bool show);
			bool				IsSidePaneShown() const;

	// Searching the background PDF's text (with its recognised text):
	// hits for query, starting at the current page; Next/Previous step
	// through them.
			void				Find(const BString& query, bool caseSensitive,
									bool backwards);
			void				ClearFind();
			int32				HitCount() const { return fHits.size(); }
			int32				CurrentHit() const { return fCurrentHit; }
			bool				IsSearching() const { return fSearching; }

	// Images as new pages from index on (scans: added to the background
	// PDF, so that they can be straightened and recognised), or as image
	// elements on the current page
			void				InsertImagePages(
									const std::vector<BString>& paths,
									int32 index);
			void				InsertImages(
									const std::vector<BString>& paths);

	// Saves as .xopp (path NULL: where it came from)
			status_t			Save(const char* path);
			void				ExportPdf(const char* path);
			void				Print();

	// Journal pages -> the background PDF's pages they show, and back
			std::vector<int>	PdfPages(const std::vector<int>& pages) const;
			int32				JournalPage(int pdfPage) const;

private:
			void				_Notify(uint32 what);
			void				_Report(const BString& text);
			void				_Changed(bool structural);
			void				_UpdateLayers();
			void				_LoadOutline();
			void				_PageOperation(const char* label,
									std::function<void()> change,
									int32 goTo = -1);
			void				_PageEdit(int32 page, const char* label,
									std::function<void(pp::JournalPage&)>
										change,
									bool relayout = false);
			void				_PdfChanged();
			void				_StartStraighten(int32 page, float angle);
			void				_EndStraighten(bool apply);
			void				_RunJob(const char* title, uint32 kind,
									std::function<pp::Status(
										pp::ProgressFunc)> work,
									BMessage* extra = NULL);
			void				_JobDone(BMessage* message);
			std::function<pp::Status(pp::ProgressFunc)>
									_KeepingTrackOfText(
										const std::vector<int>& pdfPages,
										std::function<pp::Status(
											pp::ProgressFunc)> work);

			std::unique_ptr<pp::Journal> fJournal;
			Renderer*			fRenderer;
			BString				fTitle;

			BSplitView*			fSplit;
			BTabView*			fSideTabs;
			ThumbnailView*		fThumbnails;
			BView*				fPagesPane;
			BOutlineListView*	fOutline;
			LayersView*			fLayers;
			JournalView*		fCanvas;

			BGroupView*			fStraightenBar;
			BStringView*		fStraightenLabel;
			BSlider*			fStraightenSlider;
			BStringView*		fStraightenValue;
			int32				fStraightenPage;

			bool				fBusy;
			uint64				fJobRevision;	// the PDF's, at the job's start
			bool				fSearching;
			int32				fSearchGeneration;
			BString				fQuery;
			bool				fQueryCase;
			std::vector<pp::SearchHit> fHits;
			int32				fCurrentHit;
			bool				fPendingBackwards;
			// PDF pages whose OCR text the last straightening removed
			std::shared_ptr<std::vector<int> > fLostText;
			// the OCR job's new document ("Create a new document")
			std::shared_ptr<std::shared_ptr<pp::Document> > fOcrCopy;
			int32				fOcrCopies;		// for their tabs' names
};


#endif	// POWERPAGE_DOCUMENT_VIEW_H
