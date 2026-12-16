/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The sidebar and the Journal menu's commands follow Xournal++'s (clean
// room: from its user guide, file format and screenshots; no Xournal++ code
// read).

#include "DocumentView.h"

#include <Alert.h>
#include <Bitmap.h>
#include <BitmapStream.h>
#include <Button.h>
#include <Catalog.h>
#include <DataIO.h>
#include <File.h>
#include <GroupView.h>
#include <Invoker.h>
#include <LayoutBuilder.h>
#include <OutlineListView.h>
#include <Path.h>
#include <PrintJob.h>
#include <ScrollView.h>
#include <Slider.h>
#include <SplitView.h>
#include <StringView.h>
#include <TabView.h>
#include <TranslationUtils.h>
#include <TranslatorFormats.h>
#include <TranslatorRoster.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <thread>

#include "Constants.h"
#include "Dialogs.h"
#include "Job.h"
#include "JournalView.h"
#include "LayersView.h"
#include "PageRange.h"
#include "Renderer.h"
#include "Settings.h"
#include "ThumbnailView.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DocumentView"


static const uint32 kMsgOutlineSelected = 'OlSl';
static const uint32 kMsgSliderMoved = 'StSl';
static const uint32 kMsgOcrAgain = 'OcAg';
static const uint32 kMsgExportDone = 'ExDn';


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


// Draws one journal page for BPrintJob::DrawView().
class PrintView : public BView {
public:
	PrintView(BRect frame)
		:
		BView(frame, "print", B_FOLLOW_NONE, B_WILL_DRAW),
		fPage(NULL),
		fRender(NULL),
		fScale(1)
	{
	}

	void SetPage(const pp::JournalPage* page, const BBitmap* render,
		float scale)
	{
		fPage = page;
		fRender = render;
		fScale = scale;
	}

	virtual void Draw(BRect updateRect)
	{
		if (fPage != NULL)
			DrawJournalPage(this, *fPage, fScale, B_ORIGIN, fRender);
	}

private:
	const pp::JournalPage* fPage;
	const BBitmap* fRender;
	float fScale;
};


// An image file as PNG bytes (as a journal stores images), and its size in
// pixels. PNGs are kept as they are; anything else goes through the
// Translation Kit.
bool
LoadImageAsPng(const char* path, std::string* _png, float* _width,
	float* _height)
{
	BFile file(path, B_READ_ONLY);
	off_t size = 0;
	if (file.InitCheck() != B_OK || file.GetSize(&size) != B_OK || size < 24)
		return false;
	unsigned char header[24];
	if (file.ReadAt(0, header, sizeof(header)) == (ssize_t)sizeof(header)
		&& memcmp(header, "\x89PNG\r\n\x1a\n", 8) == 0) {
		_png->resize(size);
		if (file.ReadAt(0, &(*_png)[0], size) != size)
			return false;
		// the IHDR chunk: width and height, big-endian
		*_width = (header[16] << 24) | (header[17] << 16) | (header[18] << 8)
			| header[19];
		*_height = (header[20] << 24) | (header[21] << 16) | (header[22] << 8)
			| header[23];
		return *_width > 0 && *_height > 0;
	}

	BBitmap* bitmap = BTranslationUtils::GetBitmapFile(path);
	if (bitmap == NULL)
		return false;
	*_width = bitmap->Bounds().Width() + 1;
	*_height = bitmap->Bounds().Height() + 1;
	BBitmapStream stream(bitmap);
	BMallocIO png;
	status_t status = BTranslatorRoster::Default()->Translate(&stream, NULL,
		NULL, &png, B_PNG_FORMAT);
	BBitmap* detached = NULL;
	stream.DetachBitmap(&detached);
	delete detached;
	if (status != B_OK)
		return false;
	_png->assign((const char*)png.Buffer(), png.BufferLength());
	return true;
}




}	// namespace


DocumentView::DocumentView(std::unique_ptr<pp::Journal> journal,
	const char* title)
	:
	BView(title, 0),
	fJournal(std::move(journal)),
	fRenderer(new Renderer(fJournal->Pdf())),
	fTitle(title),
	fStraightenPage(-1),
	fBusy(false),
	fJobRevision(0),
	fSearching(false),
	fSearchGeneration(0),
	fQueryCase(false),
	fCurrentHit(-1),
	fPendingBackwards(false),
	fLostText(new std::vector<int>),
	fOcrCopy(new std::shared_ptr<pp::Document>),
	fOcrCopies(0)
{
	fCanvas = new JournalView(fJournal.get(), fRenderer);
	BScrollView* canvasScroll = new BScrollView("canvas scroll", fCanvas, 0,
		true, true, B_NO_BORDER);

	// Pages: thumbnails, and Xournal++'s buttons under them
	fThumbnails = new ThumbnailView(fJournal.get(), fRenderer);
	BScrollView* thumbScroll = new BScrollView("thumbnail scroll",
		fThumbnails, 0, false, true, B_NO_BORDER);
	ToolBar* pageButtons = new ToolBar();
	pageButtons->AddButton("page-up", NULL, B_TRANSLATE("Move page up"),
		kMsgMovePageUp);
	pageButtons->AddButton("page-down", NULL, B_TRANSLATE("Move page down"),
		kMsgMovePageDown);
	pageButtons->AddButton("page-copy", NULL, B_TRANSLATE("Duplicate page"),
		kMsgDuplicatePage);
	pageButtons->AddButton("page-delete", NULL, B_TRANSLATE("Delete page"),
		kMsgDeletePage);
	pageButtons->AddGlue();
	fPagesPane = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>((BGroupView*)fPagesPane)
		.Add(thumbScroll)
		.Add(pageButtons);

	fOutline = new BOutlineListView("outline");
	fOutline->SetSelectionMessage(new BMessage(kMsgOutlineSelected));
	BScrollView* outlineScroll = new BScrollView("outline scroll", fOutline,
		0, false, true, B_NO_BORDER);

	fLayers = new LayersView();

	for (BView* view : {(BView*)thumbScroll, (BView*)outlineScroll,
			(BView*)canvasScroll})
		view->SetExplicitMinSize(BSize(60, 60));

	fSideTabs = new BTabView("sidebar", B_WIDTH_FROM_LABEL);
	fSideTabs->SetBorder(B_NO_BORDER);
	BTab* tab = new BTab();
	fSideTabs->AddTab(fPagesPane, tab);
	tab->SetLabel(B_TRANSLATE("Pages"));
	tab = new BTab();
	fSideTabs->AddTab(outlineScroll, tab);
	tab->SetLabel(B_TRANSLATE("Outline"));
	tab = new BTab();
	fSideTabs->AddTab(fLayers, tab);
	tab->SetLabel(B_TRANSLATE("Layers"));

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
			.Add(canvasScroll)
		.End();
	fSplit->SetCollapsible(0, true);
	fSplit->SetCollapsible(1, false);
	// the sidebar keeps its width; the pages get the rest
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
	fSideTabs->Select(std::max((int32)0, std::min(paneTab,
		(int32)kPaneLayers)));
	if (!showPane)
		fSplit->SetItemCollapsed(0, true);
	fStraightenBar->Hide();
	fCanvas->SetZoom(zoomMode, zoom);
}


DocumentView::~DocumentView()
{
	// the last journal closed leaves its sidebar for the next one
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.SidePaneTab = fSideTabs->Selection();
	if (IsSidePaneShown())
		settings.SidePaneWidth = std::max(100.0f, fSideTabs->Bounds().Width());
	settings.Unlock();

	// the views use the renderer and the journal: remove them first
	fSplit->RemoveSelf();
	delete fSplit;
	delete fRenderer;
}


void
DocumentView::AttachedToWindow()
{
	BView::AttachedToWindow();
	BMessenger self(this);
	fCanvas->SetTarget(self);
	fThumbnails->SetTarget(self);
	fLayers->SetTarget(self);
	fOutline->SetTarget(this);
	fStraightenSlider->SetTarget(this);
	for (const char* name : {"straighten cancel", "straighten apply",
			"page-up", "page-down", "page-copy", "page-delete"}) {
		BButton* button = dynamic_cast<BButton*>(FindView(name));
		if (button != NULL)
			button->SetTarget(this);
	}
	_LoadOutline();
	_Changed(true);
}


BString
DocumentView::Title() const
{
	BString title = fTitle;
	if (fJournal->IsModified() || fCanvas->HasTextChanges())
		title.Prepend("*");
	return title;
}


BString
DocumentView::BaseName() const
{
	BString name = fTitle;
	for (const char* extension : {".xopp", ".xoj", ".pdf"}) {
		if (name.IEndsWith(extension)) {
			name.Truncate(name.Length() - strlen(extension));
			break;
		}
	}
	return name;
}


int32
DocumentView::CurrentPage() const
{
	return std::max((int32)0, std::min(fCanvas->CurrentPage(),
		PageCount() - 1));
}


int32
DocumentView::PageCount() const
{
	return fJournal->Pages().size();
}


int32
DocumentView::CurrentLayer() const
{
	const pp::JournalPage& page = fJournal->Pages()[CurrentPage()];
	return std::max((int32)0, std::min(fCanvas->CurrentLayer(),
		(int32)page.layers.size() - 1));
}


std::vector<int>
DocumentView::PdfPages(const std::vector<int>& pages) const
{
	std::vector<int> pdfPages;
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (pdf == NULL)
		return pdfPages;
	std::set<int> seen;
	for (int page : pages) {
		if (page < 0 || page >= PageCount())
			continue;
		const pp::Background& background
			= fJournal->Pages()[page].background;
		if (background.kind == pp::kBackgroundPdf && background.pdfPage >= 0
			&& background.pdfPage < pdf->PageCount()
			&& seen.insert(background.pdfPage).second)
			pdfPages.push_back(background.pdfPage);
	}
	return pdfPages;
}


int32
DocumentView::JournalPage(int pdfPage) const
{
	for (int32 i = 0; i < PageCount(); i++) {
		const pp::Background& background = fJournal->Pages()[i].background;
		if (background.kind == pp::kBackgroundPdf
			&& background.pdfPage == pdfPage)
			return i;
	}
	return -1;
}


void
DocumentView::_Notify(uint32 what)
{
	if (Window() == NULL)
		return;
	BMessage message(what);
	message.AddPointer("source", this);
	Window()->PostMessage(&message);
}


void
DocumentView::_Report(const BString& text)
{
	if (Window() == NULL)
		return;
	BMessage message(kMsgStatusText);
	message.AddPointer("source", this);
	message.AddString("text", text);
	Window()->PostMessage(&message);
}


void
DocumentView::_Changed(bool structural)
{
	if (structural) {
		fThumbnails->JournalChanged();
		// old hits point at the old pages
		if (!fHits.empty())
			ClearFind();
	} else
		fThumbnails->Invalidate();
	fThumbnails->SetCurrentPage(CurrentPage());
	_UpdateLayers();
	_Notify(kMsgDocumentChanged);
}


void
DocumentView::_UpdateLayers()
{
	fLayers->SetLayers(fJournal->Pages()[CurrentPage()], CurrentLayer());
}


// #pragma mark - Messages


void
DocumentView::MessageReceived(BMessage* message)
{
	int32 page = CurrentPage();

	// the sidebar's and the dialogs' page and layer changes wait for the
	// job working on the pages
	if (fBusy) {
		switch (message->what) {
			case kMsgNewPageBefore:
			case kMsgNewPageAfter:
			case kMsgNewPageAtEnd:
			case kMsgDuplicatePage:
			case kMsgDeletePage:
			case kMsgMovePageUp:
			case kMsgMovePageDown:
			case kMsgMovePage:
			case kMsgAppendPdfPages:
			case kMsgPaperFormatChosen:
			case kMsgPaperColorChosen:
			case kMsgPaperStyle:
			case kMsgPaperToAllPages:
			case kMsgAddLayerAbove:
			case kMsgAddLayerBelow:
			case kMsgDeleteLayer:
			case kMsgMergeLayerDown:
			case kMsgLayerRenamed:
			case kMsgLayerVisibility:
			case kMsgRunRotate:
				return;
		}
	}

	switch (message->what) {
		// from the canvas
		case kMsgCurrentPageChanged:
			fThumbnails->SetCurrentPage(page);
			_UpdateLayers();
			_Notify(kMsgDocumentChanged);
			break;
		case kMsgJournalChanged:
			// "pages" lists the changed pages; none for a structural change
			_Changed(!message->HasInt32("pages"));
			break;
		case kMsgCanvasZoomChanged:
		{
			Settings& settings = Settings::Get();
			settings.Lock();
			settings.ZoomMode = fCanvas->ZoomMode();
			settings.Zoom = fCanvas->Zoom();
			settings.Unlock();
			_Notify(kMsgDocumentChanged);
			break;
		}
		case kMsgCanvasSelection:
		case kMsgCanvasUndoChanged:
			_Notify(kMsgDocumentChanged);
			break;
		case kMsgCanvasStraighten:
			_StartStraighten(message->GetInt32("page", page),
				message->GetFloat("angle", 0));
			break;

		// sidebar
		case kMsgGoToPage:
			fCanvas->GoToPage(message->GetInt32("page", 0));
			break;
		case kMsgOutlineSelected:
		{
			BookmarkItem* item = dynamic_cast<BookmarkItem*>(
				fOutline->ItemAt(fOutline->CurrentSelection()));
			int32 target = item != NULL ? JournalPage(item->Page()) : -1;
			if (target >= 0)
				fCanvas->GoToPage(target);
			break;
		}

		// pages
		case kMsgNewPageBefore:
		case kMsgNewPageAfter:
		case kMsgNewPageAtEnd:
		{
			int32 index = message->what == kMsgNewPageBefore ? page
				: message->what == kMsgNewPageAfter ? page + 1 : PageCount();
			_PageOperation(B_TRANSLATE("new page"), [=]() {
				fJournal->InsertPage(index, page);
			}, index);
			break;
		}
		case kMsgDuplicatePage:
			_PageOperation(B_TRANSLATE("duplicate page"), [=]() {
				pp::JournalPage copy = fJournal->Pages()[page];
				fJournal->Pages().insert(fJournal->Pages().begin() + page + 1,
					copy);
			}, page + 1);
			break;
		case kMsgDeletePage:
			// as Xournal++: undoable, so no question; a PDF page stays in
			// the background PDF
			if (PageCount() < 2) {
				_Report(B_TRANSLATE("A journal needs at least one page."));
				break;
			}
			_PageOperation(B_TRANSLATE("delete page"), [=]() {
				fJournal->DeletePage(page);
			}, std::min(page, PageCount() - 2));
			break;
		case kMsgMovePageUp:
		case kMsgMovePageDown:
		case kMsgMovePage:
		{
			int32 from = message->GetInt32("from", page);
			int32 to = message->what == kMsgMovePageUp ? from - 1
				: message->what == kMsgMovePageDown ? from + 1
				: message->GetInt32("to", from);
			if (to < 0 || to >= PageCount() || to == from)
				break;
			_PageOperation(B_TRANSLATE("move page"), [=]() {
				fJournal->MovePage(from, to);
			}, to);
			break;
		}
		case kMsgAppendPdfPages:
		{
			// the PDF's pages that no journal page shows, at the end
			std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
			if (pdf == NULL)
				break;
			std::vector<int> missing;
			for (int i = 0; i < pdf->PageCount(); i++) {
				if (JournalPage(i) < 0)
					missing.push_back(i);
			}
			if (missing.empty()) {
				_Report(B_TRANSLATE("Every page of the PDF is in the journal "
					"already."));
				break;
			}
			int32 first = PageCount();
			_PageOperation(B_TRANSLATE("append PDF pages"), [=]() {
				for (int pdfPage : missing) {
					pp::JournalPage added;
					added.background.kind = pp::kBackgroundPdf;
					added.background.pdfPage = pdfPage;
					pdf->PageSize(pdfPage, &added.size);
					fJournal->Pages().push_back(added);
				}
			}, first);
			break;
		}

		// paper (Xournal++ changes the current page; "Apply to all pages"
		// the rest)
		case kMsgPaperFormatChosen:
		{
			float width = message->GetFloat("width", 595);
			float height = message->GetFloat("height", 842);
			const pp::SizeF& size = fJournal->Pages()[page].size;
			// the dialog shows tenths of a millimetre (0.28 pt)
			if (fabsf(size.width - width) < 0.15f
				&& fabsf(size.height - height) < 0.15f)
				break;
			_PageEdit(page, B_TRANSLATE("paper format"),
				[=](pp::JournalPage& journalPage) {
					journalPage.size.width = width;
					journalPage.size.height = height;
				}, true);
			break;
		}
		case kMsgPaperColorChosen:
		{
			uint32 color = message->GetUInt32("color", 0xffffffff);
			if (fJournal->Pages()[page].background.color == color)
				break;
			_PageEdit(page, B_TRANSLATE("paper colour"),
				[=](pp::JournalPage& journalPage) {
					journalPage.background.color = color;
				});
			break;
		}
		case kMsgPaperStyle:
		{
			int32 style = message->GetInt32("style", pp::kPaperPlain);
			BString config = message->GetString("config", "");
			const pp::Background& current = fJournal->Pages()[page].background;
			if (current.kind == pp::kBackgroundPaper && current.style == style
				&& current.config == config.String())
				break;
			_PageEdit(page, B_TRANSLATE("paper background"),
				[=](pp::JournalPage& journalPage) {
					pp::Background& background = journalPage.background;
					if (background.kind != pp::kBackgroundPaper) {
						background = pp::Background();
						background.kind = pp::kBackgroundPaper;
					}
					background.style = (pp::PaperStyle)style;
					background.config = config.String();
				});
			break;
		}
		case kMsgPaperToAllPages:
		{
			pp::Background paper = fJournal->Pages()[page].background;
			if (paper.kind != pp::kBackgroundPaper)
				break;
			bool differs = false;
			for (const pp::JournalPage& other : fJournal->Pages()) {
				const pp::Background& background = other.background;
				if (background.kind == pp::kBackgroundPaper
					&& (background.style != paper.style
						|| background.color != paper.color
						|| background.config != paper.config))
					differs = true;
			}
			// every paper page has it already: nothing to undo
			if (!differs)
				break;
			// PDF and image pages keep their backgrounds
			_PageOperation(B_TRANSLATE("paper background"), [=]() {
				for (pp::JournalPage& other : fJournal->Pages()) {
					if (other.background.kind == pp::kBackgroundPaper)
						other.background = paper;
				}
			});
			break;
		}

		// layers of the current page
		case kMsgAddLayerAbove:
		case kMsgAddLayerBelow:
		{
			int32 layer = CurrentLayer()
				+ (message->what == kMsgAddLayerAbove ? 1 : 0);
			_PageEdit(page, B_TRANSLATE("add layer"),
				[=](pp::JournalPage& journalPage) {
					journalPage.layers.insert(journalPage.layers.begin()
						+ layer, pp::Layer());
				});
			fCanvas->SetCurrentLayer(layer);
			_UpdateLayers();
			_Notify(kMsgDocumentChanged);
			break;
		}
		case kMsgDeleteLayer:
		{
			int32 layer = CurrentLayer();
			if (fJournal->Pages()[page].layers.size() < 2)
				break;
			_PageEdit(page, B_TRANSLATE("delete layer"),
				[=](pp::JournalPage& journalPage) {
					journalPage.layers.erase(journalPage.layers.begin()
						+ layer);
				});
			fCanvas->SetCurrentLayer(std::max((int32)0, layer - 1));
			_UpdateLayers();
			_Notify(kMsgDocumentChanged);
			break;
		}
		case kMsgMergeLayerDown:
		{
			int32 layer = CurrentLayer();
			if (layer < 1)
				break;
			_PageEdit(page, B_TRANSLATE("merge layer down"),
				[=](pp::JournalPage& journalPage) {
					std::vector<pp::Element>& below
						= journalPage.layers[layer - 1].elements;
					std::vector<pp::Element>& above
						= journalPage.layers[layer].elements;
					below.insert(below.end(), above.begin(), above.end());
					journalPage.layers.erase(journalPage.layers.begin()
						+ layer);
				});
			fCanvas->SetCurrentLayer(layer - 1);
			_UpdateLayers();
			_Notify(kMsgDocumentChanged);
			break;
		}
		case kMsgRenameLayer:
			(new TextDialog(Window(), B_TRANSLATE("Rename layer"),
				B_TRANSLATE("Name:"), LayersView::LayerName(
					fJournal->Pages()[page], CurrentLayer()),
				B_TRANSLATE("Rename"), BMessenger(this), kMsgLayerRenamed))
				->Show();
			break;
		case kMsgLayerRenamed:
		{
			int32 layer = CurrentLayer();
			std::string name = message->GetString("text", "");
			// unchanged, or the "Layer N" shown for a layer without a name
			if (name == LayersView::LayerName(fJournal->Pages()[page], layer)
					.String())
				break;
			_PageEdit(page, B_TRANSLATE("rename layer"),
				[=](pp::JournalPage& journalPage) {
					journalPage.layers[layer].name = name;
				});
			break;
		}
		case kMsgLayerVisibility:
		{
			int32 layer = message->GetInt32("layer", -1);
			bool visible = message->GetBool("visible", true);
			if (layer < 0
				|| layer >= (int32)fJournal->Pages()[page].layers.size())
				break;
			_PageEdit(page, visible ? B_TRANSLATE("show layer")
					: B_TRANSLATE("hide layer"),
				[=](pp::JournalPage& journalPage) {
					journalPage.layers[layer].visible = visible;
				});
			break;
		}
		case kMsgSelectLayer:
		case kMsgPreviousLayer:
		case kMsgNextLayer:
		case kMsgTopLayer:
		{
			int32 count = fJournal->Pages()[page].layers.size();
			int32 layer = message->what == kMsgSelectLayer
				? message->GetInt32("layer", 0)
				: message->what == kMsgPreviousLayer ? CurrentLayer() - 1
				: message->what == kMsgNextLayer ? CurrentLayer() + 1
				: count - 1;
			fCanvas->SetCurrentLayer(std::max((int32)0,
				std::min(layer, count - 1)));
			_UpdateLayers();
			_Notify(kMsgDocumentChanged);
			break;
		}

		// PowerPage's rotation, straightening and recognition
		case kMsgRunRotate:
		{
			int32 delta = message->GetInt32("delta", 90);
			fCanvas->EndTextEdit();
			pp::Status status;
			bool turned = false;
			// a PDF page that two journal pages show turns once
			std::set<int> turnedPdfPages;
			for (int32 i = 0; message->HasInt32("pages", i); i++) {
				int32 index = message->GetInt32("pages", i, 0);
				std::vector<int> pdfPage = PdfPages({(int)index});
				if (!pdfPage.empty()
					&& !turnedPdfPages.insert(pdfPage[0]).second)
					continue;
				pp::Status result = fJournal->RotatePage(index, delta);
				if (!result.Ok())
					status = result;
				else
					turned = true;
			}
			if (turned)
				_PdfChanged();
			if (!status.Ok()) {
				(new BAlert(B_TRANSLATE("Rotate pages"),
					status.Message().c_str(), B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
			}
			break;
		}
		case kMsgRunStraighten:
		{
			std::vector<int> pages;
			for (int32 i = 0; message->HasInt32("pages", i); i++)
				pages.push_back(message->GetInt32("pages", i, 0));
			pages = PdfPages(pages);
			if (pages.empty()) {
				_Report(B_TRANSLATE("Only pages of the background PDF can be "
					"straightened."));
				break;
			}
			pp::AutoStraightenOptions options;
			options.fixSkew = message->GetBool("skew", true);
			options.fixOrientation = message->GetBool("orientation", true);
			options.onlyImagePages = message->GetBool("only scans", true);
			std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
			_RunJob(B_TRANSLATE("Straightening pages"), kMsgRunStraighten,
				_KeepingTrackOfText(pages, [=](pp::ProgressFunc progress) {
					std::vector<pp::StraightenResult> results;
					pp::Status status = pp::AutoStraighten(*pdf, pages,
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
			// journal pages (odd/even already applied) -> the PDF's pages;
			// paper pages have nothing to recognise
			std::vector<int> journalPages;
			for (int32 i = 0; message->HasInt32("pages", i); i++)
				journalPages.push_back(message->GetInt32("pages", i, 0));
			int leftOut = 0;
			for (int page : journalPages) {
				if (PdfPages({page}).empty())
					leftOut++;
			}
			std::vector<int> pages = PdfPages(journalPages);
			if (pages.empty()) {
				_Report(B_TRANSLATE("Only pages of the background PDF can be "
					"recognised."));
				break;
			}
			pp::OcrOptions options;
			options.languages.clear();
			for (int32 i = 0; message->HasString("language", i); i++)
				options.languages.push_back(message->GetString("language", i,
					"eng"));
			options.dpi = message->GetInt32("dpi", 0);
			options.skipPagesWithText = message->GetBool("skip text", false);
			options.detectSkew = message->GetBool("detect skew", true);
			options.detectRotation = message->GetBool("detect rotation",
				true);
			options.fixPage = message->GetBool("fix page", true);
			options.ignoreExistingText = message->GetBool("ignore text",
				true);
			options.ignoreComments = message->GetBool("ignore comments",
				true);
			options.ignoreFormFields = message->GetBool("ignore form fields",
				true);
			options.output = (pp::OcrOutput)message->GetInt32("output",
				pp::kOcrSearchableImage);
			bool newDocument = message->GetBool("new document", false);
			std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
			std::shared_ptr<std::shared_ptr<pp::Document> > copy = fOcrCopy;
			std::function<pp::Status(pp::ProgressFunc)> work
				= [=](pp::ProgressFunc progress) {
					// a new document: a copy of the pages, recognised there
					// and opened in a new tab by _JobDone()
					// shortcut: only the PDF pages are copied, not what was
					// drawn or written on them in the journal
					pp::Document* target = pdf.get();
					std::vector<int> targetPages = pages;
					if (newDocument) {
						std::unique_ptr<pp::Document> document;
						pp::Status status = pp::Document::CreateFromPages(
							*pdf, pages, &document);
						if (!status.Ok())
							return status;
						copy->reset(document.release());
						target = copy->get();
						for (size_t i = 0; i < pages.size(); i++)
							targetPages[i] = i;
					}
					std::vector<pp::OcrPageResult> results;
					pp::Status status = pp::OcrDocument(*target, targetPages,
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
					text.SetToFormat(done == 1
						? B_TRANSLATE("Text recognised on %d page (%d words); "
							"%d skipped.")
						: B_TRANSLATE("Text recognised on %d pages (%d words); "
							"%d skipped."), done, words, skipped);
					if (leftOut > 0) {
						BString paper;
						paper.SetToFormat(leftOut == 1
							? B_TRANSLATE("%d page without a PDF background "
								"left out.")
							: B_TRANSLATE("%d pages without a PDF background "
								"left out."), leftOut);
						text << " " << paper;
					}
					if (status.Ok())
						return pp::Status(pp::kStatusOk, text.String());
					return status;
				};
			// recognising in place can leave a page without its old text
			_RunJob(B_TRANSLATE("Recognising text"), kMsgRunOcr,
				newDocument ? work : _KeepingTrackOfText(pages, work));
			break;
		}
		case kMsgJobDone:
			_JobDone(message);
			break;
		case kMsgExportDone:
		{
			fBusy = false;
			_Notify(kMsgDocumentChanged);
			if (message->GetInt32("status", pp::kStatusError)
					== pp::kStatusOk) {
				BString text;
				text.SetToFormat(B_TRANSLATE("Exported as \"%s\"."),
					message->GetString("name", ""));
				_Report(text);
			} else {
				(new BAlert(B_TRANSLATE("Export as PDF"),
					message->GetString("message", ""), B_TRANSLATE("OK"),
					NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
			}
			break;
		}
		case kMsgOcrAgain:
			if (message->GetInt32("which", 0) == 1 && !fBusy) {
				(new OcrDialog(Window(), page, PageCount(), BMessenger(this),
					message->GetString("range", NULL)))->Show();
			}
			break;

		case kMsgStraightenAngle:
			_StartStraighten(message->GetInt32("page", page),
				message->GetFloat("angle", 0));
			break;
		case kMsgSliderMoved:
		{
			float angle = fStraightenSlider->Value() / 10.0f;
			BString text;
			text.SetToFormat("%.1f°", angle);
			fStraightenValue->SetText(text);
			fCanvas->SetStraightenPreview(fStraightenPage, angle);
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
				fCanvas->SetHighlights(fHits, fCurrentHit);
				fCanvas->ScrollToHit(fCurrentHit);
				_Notify(kMsgSearchDone);
			}
			delete hits;
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


void
DocumentView::_PageOperation(const char* label, std::function<void()> change,
	int32 goTo)
{
	fCanvas->EndTextEdit();
	pp::UndoStack& undo = fCanvas->UndoHistory();
	undo.BeginStructural(*fJournal, label);
	change();
	undo.Commit(*fJournal);
	fJournal->SetModified();
	fCanvas->JournalChanged(true);
	if (goTo >= 0)
		fCanvas->GoToPage(goTo);
	_Changed(true);
}


void
DocumentView::_PageEdit(int32 page, const char* label,
	std::function<void(pp::JournalPage&)> change, bool relayout)
{
	fCanvas->EndTextEdit();
	pp::UndoStack& undo = fCanvas->UndoHistory();
	undo.Begin(*fJournal, {(int)page}, label);
	change(fJournal->Pages()[page]);
	undo.Commit(*fJournal);
	fJournal->SetModified();
	fCanvas->JournalChanged(relayout);
	_Changed(relayout);
}


// The background PDF changed (rotation, straightening, recognised text):
// the journal follows it. The undo history keeps journal pages, not the
// PDF, so its steps no longer fit and are dropped.
void
DocumentView::_PdfChanged()
{
	fCanvas->EndTextEdit();
	fJournal->SyncWithPdf();
	fJournal->SetModified();
	fCanvas->UndoHistory().Clear();
	fCanvas->JournalChanged(true);
	_Changed(true);
}


// #pragma mark - Jobs


void
DocumentView::_RunJob(const char* title, uint32 kind,
	std::function<pp::Status(pp::ProgressFunc)> work, BMessage* extra)
{
	if (fBusy)
		return;
	fCanvas->EndTextEdit();
	fBusy = true;
	fJobRevision = fJournal->Pdf() != NULL ? fJournal->Pdf()->Revision() : 0;
	_EndStraighten(false);
	BMessage done(kMsgJobDone);
	if (extra != NULL)
		done = *extra;
	done.what = kMsgJobDone;
	done.AddInt32("kind", kind);
	RunJob(title, Window(), BMessenger(this), done, work);
	_Notify(kMsgDocumentChanged);
}


std::function<pp::Status(pp::ProgressFunc)>
DocumentView::_KeepingTrackOfText(const std::vector<int>& pdfPages,
	std::function<pp::Status(pp::ProgressFunc)> work)
{
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	std::shared_ptr<std::vector<int> > lost = fLostText;
	return [=](pp::ProgressFunc progress) {
		std::vector<int> hadText;
		for (int page : pdfPages) {
			if (pdf->PageHasText(page))
				hadText.push_back(page);
		}
		pp::Status status = work(progress);
		// read in _JobDone, after the job's message: no other thread then
		lost->clear();
		for (int page : hadText) {
			if (!pdf->PageHasText(page))
				lost->push_back(page);
		}
		return status;
	};
}


void
DocumentView::_JobDone(BMessage* message)
{
	fBusy = false;
	int32 kind = message->GetInt32("kind", 0);
	if (kind == kMsgInsertImages) {
		// the images are the PDF's last pages now; show them in the journal
		std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
		int32 index = message->GetInt32("index", PageCount());
		int32 first = message->GetInt32("first", 0);
		int32 last = pdf != NULL ? pdf->PageCount() : 0;
		if (first < last) {
			_PageOperation(B_TRANSLATE("insert images"), [=]() {
				for (int32 i = first; i < last; i++) {
					pp::JournalPage added;
					added.background.kind = pp::kBackgroundPdf;
					added.background.pdfPage = i;
					pdf->PageSize(i, &added.size);
					fJournal->Pages().insert(fJournal->Pages().begin()
						+ std::min(index + i - first, PageCount()), added);
				}
			}, index);
		}
	} else if (fJournal->Pdf() != NULL
		&& fJournal->Pdf()->Revision() != fJobRevision) {
		// a job that changed nothing (skipped, cancelled early, failed,
		// recognised into a new document) leaves the journal as it was
		_PdfChanged();
	}

	int32 code = message->GetInt32("status", pp::kStatusError);
	BString text = message->GetString("message", "");
	if (!fLostText->empty()) {
		// straightening moved the words away from their OCR text, so the
		// engine dropped it (or recognising them failed): offer to
		// recognise those pages again
		std::vector<int> pages;
		for (int pdfPage : *fLostText) {
			int32 journalPage = JournalPage(pdfPage);
			if (journalPage >= 0)
				pages.push_back(journalPage);
		}
		fLostText->clear();
		std::string range = pp::FormatPageRange(pages);
		if (pp::OcrAvailable() && !pages.empty()) {
			bool ocr = kind == kMsgRunOcr;
			BString question;
			question.SetToFormat(ocr
				? B_TRANSLATE("Page(s) %s lost their recognised text. "
					"Recognise their text again?")
				: B_TRANSLATE("Straightening removed the "
					"recognised text of page(s) %s, because it no longer lay "
					"over the words. Recognise their text again?"),
				range.c_str());
			BAlert* alert = new BAlert(ocr ? B_TRANSLATE("Recognise text")
					: B_TRANSLATE("Straighten"), question,
				B_TRANSLATE("Not now"),
				B_TRANSLATE("Recognise text" B_UTF8_ELLIPSIS), NULL,
				B_WIDTH_AS_USUAL, B_INFO_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			BMessage* again = new BMessage(kMsgOcrAgain);
			again->AddString("range", range.c_str());
			alert->Go(new BInvoker(again, this));
		}
	}
	std::shared_ptr<pp::Document> copy = *fOcrCopy;
	fOcrCopy->reset();
	if (kind == kMsgRunOcr && copy != NULL) {
		// "Create a new document": open the recognised copy in a new tab
		if (code == pp::kStatusCancelled) {
			_Report(B_TRANSLATE("Cancelled; the journal is unchanged."));
			return;
		}
		std::unique_ptr<pp::Journal> journal;
		pp::Status status = code == pp::kStatusOk
			? pp::Journal::FromPdf(copy, &journal)
			: pp::Status((pp::StatusCode)code, text.String());
		if (status.Ok() && Window() != NULL) {
			// only in memory: closing it asks to save it
			journal->SetModified();
			BString title;
			if (++fOcrCopies == 1) {
				title.SetToFormat(B_TRANSLATE("%s (recognised)"),
					BaseName().String());
			} else {
				title.SetToFormat(B_TRANSLATE("%s (recognised %d)"),
					BaseName().String(), (int)fOcrCopies);
			}
			BMessage open(kMsgOpenJournal);
			open.AddPointer("journal", journal.release());
			open.AddString("title", title);
			open.AddString("text", text);
			Window()->PostMessage(&open);
			return;
		}
		if (code == pp::kStatusOk) {
			code = status.Code();
			text = status.Message().c_str();
		}
	}
	if (code == pp::kStatusOk) {
		// the others have nothing to say; "Working…" goes
		_Report(kind == kMsgRunOcr || kind == kMsgRunStraighten
			? text : BString());
	} else if (code == pp::kStatusCancelled) {
		_Report(B_TRANSLATE("Cancelled; the pages already done keep their "
			"changes."));
	} else {
		BAlert* alert = new BAlert(B_TRANSLATE("PowerPage"), text.String(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
	}
}


// #pragma mark - Sidebar


void
DocumentView::_LoadOutline()
{
	fOutline->MakeEmpty();
	std::vector<pp::OutlineItem> items;
	if (fJournal->Pdf() != NULL)
		fJournal->Pdf()->GetOutline(&items);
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
		fOutline->AddItem(new BookmarkItem(B_TRANSLATE("No outline"), -1, 0));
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


// #pragma mark - Straightening


void
DocumentView::_StartStraighten(int32 page, float angle)
{
	std::vector<int> pdfPages = PdfPages({(int)page});
	if (fBusy || pdfPages.empty()) {
		if (!fBusy) {
			_Report(B_TRANSLATE("Only pages of the background PDF can be "
				"straightened."));
		}
		fCanvas->SetStraightenPreview(-1, NAN);
		return;
	}
	if (std::isnan(angle)) {
		// no line drawn: start from what the engine thinks
		pp::SkewResult skew;
		angle = pp::DetectSkew(*fJournal->Pdf(), pdfPages[0], &skew).Ok()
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
	fCanvas->SetStraightenPreview(page, angle);
	fCanvas->GoToPage(page);
}


void
DocumentView::_EndStraighten(bool apply)
{
	if (fStraightenPage < 0)
		return;
	std::vector<int> pdfPages = PdfPages({(int)fStraightenPage});
	float angle = fStraightenSlider->Value() / 10.0f;
	fStraightenPage = -1;
	fCanvas->SetStraightenPreview(-1, NAN);
	if (!fStraightenBar->IsHidden())
		fStraightenBar->Hide();
	_Report("");
	if (apply && angle != 0 && !pdfPages.empty()) {
		std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
		int pdfPage = pdfPages[0];
		_RunJob(NULL, kMsgStraightenApply, _KeepingTrackOfText(pdfPages,
			[=](pp::ProgressFunc) {
				return pp::StraightenPage(*pdf, pdfPage, angle);
			}));
	}
}


// #pragma mark - Find


void
DocumentView::Find(const BString& query, bool caseSensitive, bool backwards)
{
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (query.IsEmpty() || pdf == NULL) {
		ClearFind();
		_Notify(kMsgSearchDone);
		return;
	}
	if (query == fQuery && caseSensitive == fQueryCase && !fSearching
		&& !fHits.empty()) {
		int32 count = fHits.size();
		fCurrentHit = (fCurrentHit + (backwards ? count - 1 : 1)) % count;
		fCanvas->SetHighlights(fHits, fCurrentHit);
		fCanvas->ScrollToHit(fCurrentHit);
		_Notify(kMsgSearchDone);
		return;
	}

	fQuery = query;
	fQueryCase = caseSensitive;
	fPendingBackwards = backwards;
	fSearching = true;
	int32 generation = ++fSearchGeneration;
	std::string text = query.String();
	std::vector<int> start = PdfPages({(int)CurrentPage()});
	int first = start.empty() ? 0 : start[0];
	BMessenger target(this);
	std::thread([=]() {
		pp::SearchOptions options;
		options.caseSensitive = caseSensitive;
		std::vector<pp::SearchHit>* hits = new std::vector<pp::SearchHit>;
		pdf->Search(text, options, hits, first);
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
	fCanvas->SetHighlights(fHits, -1);
}


// #pragma mark - Images


void
DocumentView::InsertImagePages(const std::vector<BString>& paths,
	int32 index)
{
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (pdf != NULL) {
		// into the background PDF, at its end so that no page the journal
		// shows moves; _JobDone() adds the journal pages
		std::vector<std::string> files;
		for (const BString& path : paths)
			files.push_back(path.String());
		int first = pdf->PageCount();
		BMessage extra;
		extra.AddInt32("index", index);
		extra.AddInt32("first", first);
		_RunJob(files.size() > 3 ? B_TRANSLATE("Adding images") : NULL,
			kMsgInsertImages, [=](pp::ProgressFunc progress) {
				for (size_t i = 0; i < files.size(); i++) {
					if (progress && !progress(i, files.size(),
							B_TRANSLATE("Adding images")))
						return pp::Status(pp::kStatusCancelled);
					pp::Status status = pdf->InsertImagePage(first + i,
						files[i]);
					if (!status.Ok())
						return status;
				}
				return pp::Status();
			}, &extra);
		return;
	}

	// a journal without a PDF: image backgrounds, as wide as an A4 page
	// shortcut: converted on the window thread; move it to a job if
	// adding many large images stalls the window
	std::vector<pp::JournalPage> pages;
	for (const BString& path : paths) {
		pp::JournalPage added;
		float width;
		float height;
		if (!LoadImageAsPng(path, &added.background.png, &width, &height)) {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" could not be read as an "
				"image."), BPath(path).Leaf());
			_Report(text);
			continue;
		}
		added.background.kind = pp::kBackgroundImage;
		added.size.width = pp::JournalPage().size.width;
		added.size.height = added.size.width * height / width;
		pages.push_back(added);
	}
	if (pages.empty())
		return;
	_PageOperation(B_TRANSLATE("insert images"), [=]() {
		fJournal->Pages().insert(fJournal->Pages().begin()
			+ std::min(index, PageCount()), pages.begin(), pages.end());
	}, index);
}


void
DocumentView::InsertImages(const std::vector<BString>& paths)
{
	int32 page = CurrentPage();
	int32 layer = CurrentLayer();
	const pp::SizeF size = fJournal->Pages()[page].size;
	std::vector<pp::ImageElement> images;
	for (const BString& path : paths) {
		pp::ImageElement image;
		float width;
		float height;
		if (!LoadImageAsPng(path, &image.png, &width, &height)) {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" could not be read as an "
				"image."), BPath(path).Leaf());
			_Report(text);
			continue;
		}
		// one pixel a point, but no more than most of the page; centred
		// and cascaded
		float scale = std::min(1.0f, std::min(size.width * 0.8f / width,
			size.height * 0.8f / height));
		float offset = 20.0f * images.size();
		image.rect.left = (size.width - width * scale) / 2 + offset;
		image.rect.top = (size.height - height * scale) / 2 + offset;
		image.rect.right = image.rect.left + width * scale;
		image.rect.bottom = image.rect.top + height * scale;
		images.push_back(image);
	}
	if (images.empty())
		return;
	_PageEdit(page, B_TRANSLATE("insert image"),
		[=](pp::JournalPage& journalPage) {
			for (const pp::ImageElement& image : images)
				journalPage.layers[layer].elements.push_back(image);
		});
}


// #pragma mark - Saving, exporting, printing


status_t
DocumentView::Save(const char* path)
{
	// shortcut: on the window thread, as Save() may save the background
	// PDF too; move it to a job if large journals stall the window
	fCanvas->EndTextEdit();
	pp::Status status = fJournal->Save(path != NULL ? path
		: fJournal->Path());
	if (!status.Ok()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Save"),
			status.Message().c_str(), B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->Go(NULL);
		return B_ERROR;
	}
	fCanvas->UndoHistory().SetSaved();
	_Notify(kMsgDocumentChanged);
	return B_OK;
}


void
DocumentView::ExportPdf(const char* path)
{
	if (fBusy)
		return;
	fCanvas->EndTextEdit();
	// busy until kMsgExportDone, so that the journal isn't closed (or the
	// app quit) under the job's progress window
	fBusy = true;
	// a copy, so that the export runs off the window thread while the
	// pages are being edited (the background PDF is shared, and safe to
	// read from several threads)
	std::shared_ptr<pp::Journal> copy(new pp::Journal(*fJournal));
	std::string file = path;
	BMessage done(kMsgExportDone);
	done.AddString("name", BPath(path).Leaf());
	RunJob(B_TRANSLATE("Exporting as PDF"), Window(), BMessenger(this), done,
		[=](pp::ProgressFunc) {
			return copy->ExportPdf(file);
		});
	_Notify(kMsgDocumentChanged);
}


void
DocumentView::Print()
{
	// the pages as they are now; BPrintJob's panels are modal, so it all
	// runs on its own thread
	fCanvas->EndTextEdit();
	std::shared_ptr<std::vector<pp::JournalPage> > pages(
		new std::vector<pp::JournalPage>(fJournal->Pages()));
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	BString title = BaseName();
	std::thread([pages, pdf, title]() {
		BPrintJob job(title);
		if (job.ConfigPage() != B_OK || job.ConfigJob() != B_OK)
			return;
		BRect printable = job.PrintableRect();
		int32 first = std::max((int32)1, job.FirstPage()) - 1;
		int32 last = std::min(job.LastPage(), (int32)pages->size()) - 1;

		// DrawView() needs the view in a window; this one is never shown
		BWindow* window = new BWindow(printable.OffsetToCopy(B_ORIGIN),
			"print", B_NO_BORDER_WINDOW_LOOK, B_NORMAL_WINDOW_FEEL, 0);
		PrintView* view = new PrintView(printable.OffsetToCopy(B_ORIGIN));
		window->AddChild(view);

		job.BeginJob();
		for (int32 i = first; i <= last && job.CanContinue(); i++) {
			const pp::JournalPage& page = (*pages)[i];
			float scale = std::min((printable.Width() + 1) / page.size.width,
				(printable.Height() + 1) / page.size.height);
			// the PDF at 150 dpi on the paper
			BBitmap* render = NULL;
			if (pdf != NULL && page.background.kind == pp::kBackgroundPdf) {
				pp::Bitmap pixels;
				if (pdf->RenderPage(page.background.pdfPage,
						scale * 150 / 72, &pixels).Ok())
					render = Renderer::ToBitmap(pixels);
			}
			if (window->Lock()) {
				view->SetPage(&page, render, scale);
				window->Unlock();
			}
			job.DrawView(view, view->Bounds(), B_ORIGIN);
			job.SpoolPage();
			delete render;
		}
		if (job.CanContinue())
			job.CommitJob();
		if (window->Lock())
			window->Quit();
	}).detach();
}
