/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "DocumentView.h"

#include <Alert.h>
#include <Button.h>
#include <Catalog.h>
#include <GroupView.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <OutlineListView.h>
#include <ScrollView.h>
#include <Slider.h>
#include <SplitView.h>
#include <StringView.h>
#include <TabView.h>
#include <TextView.h>
#include <Window.h>

#include <cmath>
#include <thread>

#include "Constants.h"
#include "Dialogs.h"
#include "Job.h"
#include "PageRange.h"
#include "PageView.h"
#include "Renderer.h"
#include "Settings.h"
#include "ThumbnailView.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DocumentView"


static const uint32 kMsgOutlineSelected = 'OlSl';
static const uint32 kMsgSliderMoved = 'StSl';
static const uint32 kMsgTextState = 'TxSt';
static const uint32 kMsgOcrAgain = 'OcAg';


namespace {


class BookmarkItem : public BStringItem {
public:
	BookmarkItem(const char* title, int32 page, uint32 level)
		:
		BStringItem(title, level),
		fPage(page)
	{
	}

	int32 Page() const { return fPage; }

private:
	int32 fPage;
};


}	// namespace


DocumentView::DocumentView(std::shared_ptr<pp::Document> document,
	const char* name)
	:
	BView(name, 0),
	fDocument(document),
	fRenderer(new Renderer(document)),
	fTitle(name),
	fStraightenPage(-1),
	fBusy(false),
	fSearching(false),
	fSearchGeneration(0),
	fQueryCase(false),
	fCurrentHit(-1),
	fPendingBackwards(false),
	fLostText(new std::vector<int>)
{
	fPageView = new PageView(document, fRenderer);
	BScrollView* pageScroll = new BScrollView("page scroll", fPageView, 0,
		true, true, B_NO_BORDER);

	fThumbnails = new ThumbnailView(document, fRenderer);
	BScrollView* thumbScroll = new BScrollView("thumbnail scroll",
		fThumbnails, 0, false, true, B_NO_BORDER);

	fOutline = new BOutlineListView("bookmarks");
	fOutline->SetSelectionMessage(new BMessage(kMsgOutlineSelected));
	BScrollView* outlineScroll = new BScrollView("bookmark scroll", fOutline,
		0, false, true, B_NO_BORDER);

	fTextView = new BTextView("recognised text");
	fTextView->MakeEditable(false);
	fTextView->SetWordWrap(true);
	BScrollView* textScroll = new BScrollView("text scroll", fTextView, 0,
		false, true, B_NO_BORDER);
	fTextInfo = new BStringView("text info", "");
	BGroupView* textPane = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(textPane)
		.AddGroup(B_HORIZONTAL)
			.SetInsets(B_USE_SMALL_SPACING)
			.Add(fTextInfo)
		.End()
		.Add(textScroll);

	// small minimums: a word-wrapped text view asks for its text's height
	for (BView* view : {(BView*)thumbScroll, (BView*)outlineScroll,
			(BView*)textScroll, (BView*)pageScroll})
		view->SetExplicitMinSize(BSize(60, 60));

	fSideTabs = new BTabView("side pane", B_WIDTH_FROM_LABEL);
	fSideTabs->SetBorder(B_NO_BORDER);
	BTab* tab = new BTab();
	fSideTabs->AddTab(thumbScroll, tab);
	tab->SetLabel(B_TRANSLATE("Pages"));
	tab = new BTab();
	fSideTabs->AddTab(outlineScroll, tab);
	tab->SetLabel(B_TRANSLATE("Bookmarks"));
	tab = new BTab();
	fSideTabs->AddTab(textPane, tab);
	tab->SetLabel(B_TRANSLATE("Text"));

	// the straighten bar, shown while straightening a page
	fStraightenLabel = new BStringView("straighten label", "");
	fStraightenSlider = new BSlider("straighten angle", NULL,
		new BMessage(kMsgSliderMoved), -150, 150, B_HORIZONTAL);
	fStraightenSlider->SetModificationMessage(new BMessage(kMsgSliderMoved));
	fStraightenSlider->SetLimitLabels("-15°", "15°");
	fStraightenSlider->SetHashMarks(B_HASH_MARKS_BOTTOM);
	fStraightenSlider->SetHashMarkCount(7);
	fStraightenSlider->SetExplicitMinSize(BSize(200, B_SIZE_UNSET));
	fStraightenValue = new BStringView("straighten value", "0.0°");
	fStraightenValue->SetExplicitMinSize(BSize(
		fStraightenValue->StringWidth("-15.0°  "), B_SIZE_UNSET));
	BButton* cancel = new BButton("straighten cancel", B_TRANSLATE("Cancel"),
		new BMessage(kMsgStraightenCancel));
	BButton* apply = new BButton("straighten apply", B_TRANSLATE("Straighten"),
		new BMessage(kMsgStraightenApply));
	fStraightenBar = new BGroupView(B_HORIZONTAL);
	BLayoutBuilder::Group<>(fStraightenBar)
		.SetInsets(B_USE_SMALL_SPACING)
		.Add(fStraightenLabel)
		.Add(fStraightenSlider, 3)
		.Add(fStraightenValue)
		.Add(cancel)
		.Add(apply);
	fStraightenBar->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);

	fSplit = new BSplitView(B_HORIZONTAL, 0);
	BLayoutBuilder::Split<>(fSplit)
		.Add(fSideTabs, 0.2f)
		.AddGroup(B_VERTICAL, 0, 0.8f)
			.Add(fStraightenBar)
			.Add(pageScroll)
		.End();
	fSplit->SetCollapsible(0, true);
	fSplit->SetCollapsible(1, false);
	// the pane keeps its preferred width; the pages get the rest
	fSplit->SetItemWeight(0, 0, false);
	fSplit->SetItemWeight(1, 1, true);



	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fSplit);

	Settings& settings = Settings::Get();
	settings.Lock();
	float paneWidth = settings.SidePaneWidth;
	bool showPane = settings.ShowSidePane;
	int32 paneTab = settings.SidePaneTab;
	int32 zoomMode = settings.ZoomMode;
	float zoom = settings.Zoom;
	settings.Unlock();
	fSideTabs->SetExplicitPreferredSize(BSize(paneWidth, B_SIZE_UNSET));
	// Haiku's split layout gives the pane its minimum width when laid out
	// again, so the minimum is the width it should have (wide enough for
	// its three tabs); dragging the splitter makes it wider
	fSideTabs->SetExplicitMinSize(BSize(std::max(paneWidth,
		fSideTabs->TabFrame(2).right + 8), B_SIZE_UNSET));
	fSideTabs->Select(std::max((int32)0, std::min(paneTab, (int32)2)));
	if (!showPane)
		fSplit->SetItemCollapsed(0, true);
	fStraightenBar->Hide();
	fPageView->SetZoom(zoomMode, zoom);
}


DocumentView::~DocumentView()
{
	// the views use the renderer: remove them first
	fSplit->RemoveSelf();
	delete fSplit;
	delete fRenderer;
}


void
DocumentView::AttachedToWindow()
{
	BView::AttachedToWindow();
	BMessenger self(this);
	fPageView->SetTarget(self);
	fThumbnails->SetTarget(self);
	fOutline->SetTarget(this);
	fStraightenSlider->SetTarget(this);
	for (const char* name : {"straighten cancel", "straighten apply"}) {
		BButton* button = dynamic_cast<BButton*>(FindView(name));
		if (button != NULL)
			button->SetTarget(this);
	}
	_LoadOutline();
	_UpdateTextPane();
	_DocumentChanged(false);
}


BString
DocumentView::Title() const
{
	BString title = fTitle;
	if (fDocument->IsModified())
		title.Prepend("*");
	return title;
}


void
DocumentView::_Notify(uint32 what)
{
	BMessage message(what);
	message.AddPointer("source", this);
	Window()->PostMessage(&message);
}


void
DocumentView::_Report(const BString& text)
{
	BMessage message(kMsgStatusText);
	message.AddPointer("source", this);
	message.AddString("text", text);
	Window()->PostMessage(&message);
}


void
DocumentView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPageChanged:
		{
			fThumbnails->SetCurrentPage(fPageView->CurrentPage());
			_UpdateTextPane();
			_Notify(kMsgPageChanged);
			break;
		}
		case kMsgZoomChanged:
		{
			Settings& settings = Settings::Get();
			settings.Lock();
			settings.ZoomMode = fPageView->ZoomMode();
			settings.Zoom = fPageView->Zoom();
			settings.Unlock();
			_Notify(kMsgZoomChanged);
			break;
		}
		case kMsgSelectionChanged:
			_Notify(kMsgSelectionChanged);
			break;
		case kMsgStatusText:
			message->AddPointer("source", this);
			Window()->PostMessage(message);
			break;

		case kMsgGoToPage:
			fPageView->GoToPage(message->GetInt32("page", 0));
			break;
		case kMsgOutlineSelected:
		{
			BookmarkItem* item = dynamic_cast<BookmarkItem*>(
				fOutline->ItemAt(fOutline->CurrentSelection()));
			if (item != NULL && item->Page() >= 0)
				fPageView->GoToPage(item->Page());
			break;
		}
		case kMsgMovePage:
		{
			int32 from = message->GetInt32("from", -1);
			int32 to = message->GetInt32("to", -1);
			std::shared_ptr<pp::Document> document = fDocument;
			_RunJob(NULL, kMsgMovePage, [=](pp::ProgressFunc) {
				return document->MovePage(from, to);
			}, true);
			break;
		}

		case kMsgRunRotate:
		{
			std::vector<int> pages;
			for (int32 i = 0; message->HasInt32("pages", i); i++)
				pages.push_back(message->GetInt32("pages", i, 0));
			int32 delta = message->GetInt32("delta", 90);
			std::shared_ptr<pp::Document> document = fDocument;
			_RunJob(NULL, kMsgRunRotate, [=](pp::ProgressFunc) {
				return document->RotatePages(pages, delta);
			});
			break;
		}
		case kMsgRunStraighten:
		{
			std::vector<int> pages;
			for (int32 i = 0; message->HasInt32("pages", i); i++)
				pages.push_back(message->GetInt32("pages", i, 0));
			pp::AutoStraightenOptions options;
			options.fixSkew = message->GetBool("skew", true);
			options.fixOrientation = message->GetBool("orientation", true);
			options.onlyImagePages = message->GetBool("only scans", true);
			std::shared_ptr<pp::Document> document = fDocument;
			_RunJob(B_TRANSLATE("Straightening pages"), kMsgRunStraighten,
				_KeepingTrackOfText(pages, [=](pp::ProgressFunc progress) {
					std::vector<pp::StraightenResult> results;
					pp::Status status = pp::AutoStraighten(*document, pages,
						options, progress, &results);
					int levelled = 0;
					int turned = 0;
					for (const pp::StraightenResult& result : results) {
						if (result.skewApplied != 0)
							levelled++;
						if (result.rotationApplied != 0)
							turned++;
					}
					BString text;
					text.SetToFormat(B_TRANSLATE("Pages straightened: %d "
						"levelled, %d turned, %d checked."), levelled, turned,
						(int)results.size());
					if (status.Ok())
						return pp::Status(pp::kStatusOk, text.String());
					return status;
				}));
			break;
		}
		case kMsgRunOcr:
		{
			std::vector<int> pages;
			for (int32 i = 0; message->HasInt32("pages", i); i++)
				pages.push_back(message->GetInt32("pages", i, 0));
			pp::OcrOptions options;
			options.languages.clear();
			for (int32 i = 0; message->HasString("language", i); i++)
				options.languages.push_back(message->GetString("language", i,
					"eng"));
			options.dpi = message->GetInt32("dpi", 300);
			options.straightenFirst = message->GetBool("straighten", true);
			options.skipPagesWithText = message->GetBool("skip text", true);
			options.output = (pp::OcrOutput)message->GetInt32("output",
				pp::kOcrSearchableImage);
			std::shared_ptr<pp::Document> document = fDocument;
			_RunJob(B_TRANSLATE("Recognising text"), kMsgRunOcr,
				[=](pp::ProgressFunc progress) {
					std::vector<pp::OcrPageResult> results;
					pp::Status status = pp::OcrDocument(*document, pages,
						options, progress, &results);
					int done = 0;
					int skipped = 0;
					int words = 0;
					for (const pp::OcrPageResult& result : results) {
						if (result.skipped)
							skipped++;
						else
							done++;
						words += result.words;
					}
					BString text;
					text.SetToFormat(B_TRANSLATE("Text recognised on %d pages "
						"(%d words); %d skipped."), done, words, skipped);
					if (status.Ok())
						return pp::Status(pp::kStatusOk, text.String());
					return status;
				});
			break;
		}
		case kMsgJobDone:
			_JobDone(message);
			break;
		case kMsgOcrAgain:
			if (message->GetInt32("which", 0) == 1 && !fBusy) {
				(new OcrDialog(Window(), fPageView->CurrentPage(),
					fDocument->PageCount(), BMessenger(this),
					message->GetString("range", NULL)))->Show();
			}
			break;

		case kMsgStraightenAngle:
			_StartStraighten(message->GetInt32("page", 0),
				message->GetFloat("angle", 0));
			break;
		case kMsgSliderMoved:
		{
			float angle = fStraightenSlider->Value() / 10.0f;
			BString text;
			text.SetToFormat("%.1f°", angle);
			fStraightenValue->SetText(text);
			fPageView->SetStraightenPreview(fStraightenPage, angle);
			break;
		}
		case kMsgStraightenApply:
			_EndStraighten(true);
			break;
		case kMsgStraightenCancel:
			_EndStraighten(false);
			break;

		case kMsgSearchDone:
		{
			std::vector<pp::SearchHit>* hits = NULL;
			message->FindPointer("hits", (void**)&hits);
			if (hits == NULL)
				break;
			if (message->GetInt32("generation", -1) == fSearchGeneration) {
				fSearching = false;
				fHits = *hits;
				fCurrentHit = fHits.empty() ? -1
					: fPendingBackwards ? fHits.size() - 1 : 0;
				fPageView->SetHighlights(fHits, fCurrentHit);
				fPageView->ScrollToHit(fCurrentHit);
				_Notify(kMsgSearchDone);
			}
			delete hits;
			break;
		}
		case kMsgTextState:
		{
			fTextInfo->SetText(message->GetString("text", ""));
			_Notify(kMsgDocumentChanged);
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


void
DocumentView::_RunJob(const char* title, uint32 kind,
	std::function<pp::Status(pp::ProgressFunc)> work, bool pagesMoved)
{
	if (fBusy)
		return;
	fBusy = true;
	_EndStraighten(false);
	BMessage done(kMsgJobDone);
	done.AddInt32("kind", kind);
	done.AddBool("pages moved", pagesMoved);
	RunJob(title, Window(), BMessenger(this), done, work);
	_Notify(kMsgDocumentChanged);
}


std::function<pp::Status(pp::ProgressFunc)>
DocumentView::_KeepingTrackOfText(const std::vector<int>& pages,
	std::function<pp::Status(pp::ProgressFunc)> work)
{
	std::shared_ptr<pp::Document> document = fDocument;
	std::shared_ptr<std::vector<int> > lost = fLostText;
	return [=](pp::ProgressFunc progress) {
		std::vector<int> hadText;
		for (int page : pages) {
			if (document->PageHasText(page))
				hadText.push_back(page);
		}
		pp::Status status = work(progress);
		// read in _JobDone, after the job's message: no other thread then
		lost->clear();
		for (int page : hadText) {
			if (!document->PageHasText(page))
				lost->push_back(page);
		}
		return status;
	};
}


void
DocumentView::_JobDone(BMessage* message)
{
	fBusy = false;
	_DocumentChanged(message->GetBool("pages moved", false));
	int32 code = message->GetInt32("status", pp::kStatusError);
	BString text = message->GetString("message", "");
	if (!fLostText->empty()) {
		// straightening moved the words away from their OCR text, so the
		// engine dropped it: offer to recognise those pages again
		std::string pages = pp::FormatPageRange(*fLostText);
		fLostText->clear();
		if (pp::OcrAvailable()) {
			BString question;
			question.SetToFormat(B_TRANSLATE("Straightening removed the "
				"recognised text of page(s) %s, because it no longer lay "
				"over the words. Recognise their text again?"),
				pages.c_str());
			BAlert* alert = new BAlert(B_TRANSLATE("Straighten"), question,
				B_TRANSLATE("Not now"), B_TRANSLATE("OCR pages" B_UTF8_ELLIPSIS),
				NULL, B_WIDTH_AS_USUAL, B_INFO_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			BMessage* again = new BMessage(kMsgOcrAgain);
			again->AddString("range", pages.c_str());
			alert->Go(new BInvoker(again, this));
		}
	}
	if (code == pp::kStatusOk) {
		if (message->GetInt32("kind", 0) == kMsgRunOcr
			|| message->GetInt32("kind", 0) == kMsgRunStraighten)
			_Report(text);
	} else if (code == pp::kStatusCancelled) {
		_Report(B_TRANSLATE("Cancelled; the pages already done keep their "
			"changes."));
	} else {
		BAlert* alert = new BAlert(B_TRANSLATE("PowerPage"), text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
	}
}


void
DocumentView::_DocumentChanged(bool pagesMoved)
{
	fPageView->DocumentChanged(pagesMoved);
	fThumbnails->DocumentChanged(pagesMoved);
	fThumbnails->SetCurrentPage(fPageView->CurrentPage());
	// old hits point at the old pages
	if (!fHits.empty())
		ClearFind();
	_UpdateTextPane();
	_Notify(kMsgDocumentChanged);

	// how many pages have text, counted off the window thread
	std::shared_ptr<pp::Document> document = fDocument;
	BMessenger target(this);
	std::thread([document, target]() {
		int count = document->PageCount();
		int withText = 0;
		for (int i = 0; i < count; i++) {
			if (document->PageHasText(i))
				withText++;
		}
		BString text;
		if (withText == 0) {
			text = pp::OcrAvailable() ? B_TRANSLATE("No text: use OCR pages")
				: B_TRANSLATE("No text");
		}
		else
			text.SetToFormat(B_TRANSLATE("Text on %d of %d pages"), withText,
				count);
		BMessage message(kMsgTextState);
		message.AddString("text", text);
		message.AddInt32("with text", withText);
		target.SendMessage(&message);
	}).detach();
}


BString
DocumentView::TextState() const
{
	return fTextInfo->Text();
}


void
DocumentView::_UpdateTextPane()
{
	int32 page = fPageView->CurrentPage();
	pp::PageText text;
	fDocument->GetPageText(page, &text);
	BString all;
	int32 words = 0;
	bool ocr = false;
	for (const pp::TextLine& line : text.lines) {
		for (size_t i = 0; i < line.words.size(); i++) {
			if (i > 0)
				all << " ";
			all << line.words[i].text.c_str();
			words++;
			ocr |= line.words[i].fromOcr;
		}
		all << "\n";
	}
	if (words == 0 && pp::OcrAvailable()) {
		all.SetToFormat(B_TRANSLATE("Page %d has no text. Use \"OCR pages…\" "
			"in the Document menu to recognise it."), (int)page + 1);
	} else if (words == 0) {
		all.SetToFormat(B_TRANSLATE("Page %d has no text. Text recognition "
			"is not available in this build of PowerPage."), (int)page + 1);
	}
	fTextView->SetText(all.String());
	fTextView->ScrollToOffset(0);
}


void
DocumentView::_LoadOutline()
{
	fOutline->MakeEmpty();
	std::vector<pp::OutlineItem> items;
	fDocument->GetOutline(&items);
	std::function<void(const std::vector<pp::OutlineItem>&, uint32)> add
		= [&](const std::vector<pp::OutlineItem>& list, uint32 level) {
			for (const pp::OutlineItem& item : list) {
				fOutline->AddItem(new BookmarkItem(item.title.c_str(),
					item.page, level));
				add(item.children, level + 1);
			}
		};
	add(items, 0);
	if (fOutline->CountItems() == 0)
		fOutline->AddItem(new BookmarkItem(B_TRANSLATE("No bookmarks"), -1, 0));
}


void
DocumentView::ShowSidePane(bool show)
{
	fSplit->SetItemCollapsed(0, !show);
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.ShowSidePane = show;
	settings.Unlock();
}


bool
DocumentView::IsSidePaneShown() const
{
	return !fSplit->IsItemCollapsed(0);
}


void
DocumentView::ShowPaneTab(int32 tab)
{
	ShowSidePane(true);
	fSideTabs->Select(tab);
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.SidePaneTab = tab;
	settings.Unlock();
}


void
DocumentView::_StartStraighten(int32 page, float angle)
{
	if (fBusy || page < 0 || page >= fDocument->PageCount())
		return;
	if (std::isnan(angle)) {
		// no line drawn: start from what the engine thinks
		pp::SkewResult skew;
		angle = pp::DetectSkew(*fDocument, page, &skew).Ok()
			&& skew.confidence >= 0.3f ? skew.degrees : 0;
	}
	angle = std::max(-15.0f, std::min(15.0f, angle));
	fStraightenPage = page;
	BString label;
	label.SetToFormat(B_TRANSLATE("Straighten page %d:"), (int)page + 1);
	fStraightenLabel->SetText(label);
	fStraightenSlider->SetValue((int32)roundf(angle * 10));
	BString text;
	text.SetToFormat("%.1f°", angle);
	fStraightenValue->SetText(text);
	if (fStraightenBar->IsHidden())
		fStraightenBar->Show();
	fPageView->SetStraightenPreview(page, angle);
	fPageView->GoToPage(page);
}


void
DocumentView::_EndStraighten(bool apply)
{
	if (fStraightenPage < 0)
		return;
	int32 page = fStraightenPage;
	float angle = fStraightenSlider->Value() / 10.0f;
	fStraightenPage = -1;
	fPageView->SetStraightenPreview(-1, NAN);
	if (!fStraightenBar->IsHidden())
		fStraightenBar->Hide();
	_Report("");
	if (apply && angle != 0) {
		std::shared_ptr<pp::Document> document = fDocument;
		_RunJob(NULL, kMsgStraightenApply, _KeepingTrackOfText({(int)page},
			[=](pp::ProgressFunc) {
				return pp::StraightenPage(*document, page, angle);
			}));
	}
}


void
DocumentView::Find(const BString& query, bool caseSensitive, bool backwards)
{
	if (query.IsEmpty()) {
		ClearFind();
		return;
	}
	if (query == fQuery && caseSensitive == fQueryCase && !fSearching
		&& !fHits.empty()) {
		int32 count = fHits.size();
		fCurrentHit = (fCurrentHit + (backwards ? count - 1 : 1)) % count;
		fPageView->SetHighlights(fHits, fCurrentHit);
		fPageView->ScrollToHit(fCurrentHit);
		_Notify(kMsgSearchDone);
		return;
	}

	fQuery = query;
	fQueryCase = caseSensitive;
	fPendingBackwards = backwards;
	fSearching = true;
	int32 generation = ++fSearchGeneration;
	std::shared_ptr<pp::Document> document = fDocument;
	std::string text = query.String();
	int first = fPageView->CurrentPage();
	BMessenger target(this);
	std::thread([=]() {
		pp::SearchOptions options;
		options.caseSensitive = caseSensitive;
		std::vector<pp::SearchHit>* hits = new std::vector<pp::SearchHit>;
		document->Search(text, options, hits, first);
		BMessage message(kMsgSearchDone);
		message.AddPointer("hits", hits);
		message.AddInt32("generation", generation);
		if (target.SendMessage(&message) != B_OK)
			delete hits;
	}).detach();
	_Notify(kMsgSearchDone);
}


void
DocumentView::ClearFind()
{
	fSearchGeneration++;
	fSearching = false;
	fQuery = "";
	fHits.clear();
	fCurrentHit = -1;
	fPageView->SetHighlights(fHits, -1);
}


void
DocumentView::InsertImages(const std::vector<BString>& paths, int32 index)
{
	std::shared_ptr<pp::Document> document = fDocument;
	std::vector<std::string> files;
	for (const BString& path : paths)
		files.push_back(path.String());
	_RunJob(files.size() > 3 ? B_TRANSLATE("Adding images") : NULL,
		kMsgInsertImages, [=](pp::ProgressFunc progress) {
			for (size_t i = 0; i < files.size(); i++) {
				if (progress && !progress(i, files.size(),
						B_TRANSLATE("Adding images")))
					return pp::Status(pp::kStatusCancelled);
				pp::Status status = document->InsertImagePage(index + i,
					files[i]);
				if (!status.Ok())
					return status;
			}
			return pp::Status();
		}, true);
}


status_t
DocumentView::Save(const char* path)
{
	pp::Status status = path == NULL ? fDocument->Save()
		: fDocument->SaveAs(path);
	if (!status.Ok()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Save"),
			status.Message().c_str(), B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return B_ERROR;
	}
	_Notify(kMsgDocumentChanged);
	return B_OK;
}
