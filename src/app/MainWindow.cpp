/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "MainWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <File.h>
#include <FilePanel.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <RecentItems.h>
#include <Roster.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextControl.h>

#include <cmath>

#include "Constants.h"
#include "Dialogs.h"
#include "DocumentView.h"
#include "Engine.h"
#include "FindBar.h"
#include "PageView.h"
#include "Settings.h"
#include "StatusView.h"
#include "TabBar.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


static const char* kWebsite = "https://github.com/idumych/PowerPage";
static const uint32 kMsgWebsite = 'Webs';
static const uint32 kMsgStraightenPage = 'StPg';


// Leaf name of a ref: entry_ref::name is a full path on Cosmoe.
static BString
LeafName(const entry_ref& ref)
{
	BPath path(&ref);
	return path.InitCheck() == B_OK ? BString(path.Leaf()) : BString(ref.name);
}


static bool
IsPdf(const entry_ref& ref)
{
	BNode node(&ref);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo info(&node);
	if (info.InitCheck() == B_OK && info.GetType(type) == B_OK
		&& strcmp(type, "application/pdf") == 0)
		return true;
	BString name = LeafName(ref);
	if (name.IEndsWith(".pdf"))
		return true;
	// no type and no extension: look at the first bytes
	BFile file(&ref, B_READ_ONLY);
	char magic[5] = "";
	return file.Read(magic, 5) == 5 && memcmp(magic, "%PDF-", 5) == 0;
}


static bool
IsImage(const entry_ref& ref)
{
	BNode node(&ref);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo info(&node);
	if (info.InitCheck() == B_OK && info.GetType(type) == B_OK
		&& strncmp(type, "image/", 6) == 0)
		return true;
	BString name = LeafName(ref);
	for (const char* extension : {".png", ".jpg", ".jpeg", ".tif", ".tiff",
			".bmp", ".gif", ".pnm", ".jp2"}) {
		if (name.IEndsWith(extension))
			return true;
	}
	return false;
}


MainWindow::MainWindow(BRect frame)
	:
	BWindow(frame, kAppName, B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fActive(-1),
	fTool(kToolHand),
	fLastFindCase(false),
	fSavePanel(NULL),
	fImagesPanel(NULL),
	fRecentMenu(NULL)
{
	fMenuBar = _BuildMenuBar();
	fToolBar = _BuildToolBar();
	fTabBar = new TabBar();
	fFindBar = new FindBar();
	fStatus = new StatusView();

	// shown when no document is open
	fEmptyView = new BView("empty", 0);
	fEmptyView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
	BStringView* hint = new BStringView("hint", B_TRANSLATE("Open a PDF "
		"document, or drop PDF documents and images here."));
	hint->SetAlignment(B_ALIGN_CENTER);
	hint->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BButton* open = new BButton("open", B_TRANSLATE("Open" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenPanel));
	BButton* fromImages = new BButton("from images",
		B_TRANSLATE("New from images" B_UTF8_ELLIPSIS),
		new BMessage(kMsgNewFromImages));
	BLayoutBuilder::Group<>(fEmptyView, B_VERTICAL)
		.AddGlue()
		.Add(hint)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(open)
			.Add(fromImages)
			.AddGlue()
		.End()
		.AddGlue();

	BView* cards = new BView("documents", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fEmptyView);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(fToolBar)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(fTabBar)
		.Add(fFindBar)
		.Add(cards)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(fStatus);
	fFindBar->Hide();
	fTabBar->Hide();
	_UpdateTools();
	_UpdateStatus();
}


MainWindow::~MainWindow()
{
	delete fSavePanel;
	delete fImagesPanel;
}


BMenuItem*
MainWindow::_Item(BMenu* menu, const char* label, uint32 what, char shortcut,
	uint32 modifiers)
{
	BMenuItem* item = new BMenuItem(label, new BMessage(what), shortcut,
		modifiers);
	menu->AddItem(item);
	return item;
}


BMenuBar*
MainWindow::_BuildMenuBar()
{
	BMenuBar* bar = new BMenuBar("menu bar");

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	_Item(menu, B_TRANSLATE("New from images" B_UTF8_ELLIPSIS),
		kMsgNewFromImages, 'N');
	_Item(menu, B_TRANSLATE("Open" B_UTF8_ELLIPSIS), kMsgOpenPanel, 'O');
	BMessage* openMessage = new BMessage(B_REFS_RECEIVED);
	fRecentMenu = BRecentFilesList::NewFileListMenu(
		B_TRANSLATE("Open recent"), openMessage, NULL, be_app, 10, false,
		"application/pdf", kAppSignature);
	menu->AddItem(fRecentMenu);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Save"), kMsgSave, 'S');
	_Item(menu, B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), kMsgSaveAs, 'S',
		B_SHIFT_KEY);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Close"), kMsgCloseTab, 'W');
	menu->AddSeparatorItem();
	BMenuItem* item = _Item(menu, B_TRANSLATE("About PowerPage"
		B_UTF8_ELLIPSIS), B_ABOUT_REQUESTED);
	item->SetTarget(be_app);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Quit"), B_QUIT_REQUESTED, 'Q');
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Edit"));
	_Item(menu, B_TRANSLATE("Copy"), B_COPY, 'C');
	_Item(menu, B_TRANSLATE("Select all"), B_SELECT_ALL, 'A');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Find" B_UTF8_ELLIPSIS), kMsgFind, 'F');
	_Item(menu, B_TRANSLATE("Find again"), kMsgFindNext, 'G');
	_Item(menu, B_TRANSLATE("Find previous"), kMsgFindPrevious, 'G',
		B_SHIFT_KEY);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("View"));
	_Item(menu, B_TRANSLATE("Zoom in"), kMsgZoomIn, '+');
	_Item(menu, B_TRANSLATE("Zoom out"), kMsgZoomOut, '-');
	BMessage* zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomActualSize);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Actual size"), zoom, '0'));
	zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomFitPage);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Fit page"), zoom, '1'));
	zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomFitWidth);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Fit width"), zoom, '2'));
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Rotate view clockwise"), kMsgRotateViewCW, ']');
	_Item(menu, B_TRANSLATE("Rotate view counterclockwise"),
		kMsgRotateViewCCW, '[');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Side pane"), kMsgToggleSidePane);
	for (int32 pane = kPaneThumbnails; pane <= kPaneText; pane++) {
		const char* labels[] = {B_TRANSLATE("Pages"),
			B_TRANSLATE("Bookmarks"), B_TRANSLATE("Recognised text")};
		BMessage* message = new BMessage(kMsgShowPane);
		message->AddInt32("pane", pane);
		menu->AddItem(new BMenuItem(labels[pane], message));
	}
	// Home, Page up, Page down and End do these in the page view; menu
	// shortcuts can't show those keys
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("First page"), kMsgFirstPage);
	_Item(menu, B_TRANSLATE("Previous page"), kMsgPreviousPage);
	_Item(menu, B_TRANSLATE("Next page"), kMsgNextPage);
	_Item(menu, B_TRANSLATE("Last page"), kMsgLastPage);
	_Item(menu, B_TRANSLATE("Go to page" B_UTF8_ELLIPSIS), kMsgGoToPage, 'J');
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Document"));
	_Item(menu, B_TRANSLATE("Rotate pages" B_UTF8_ELLIPSIS), kMsgRotatePages,
		'R', B_SHIFT_KEY);
	_Item(menu, B_TRANSLATE("Rotate page clockwise"), kMsgRotateCurrentCW);
	_Item(menu, B_TRANSLATE("Rotate page counterclockwise"),
		kMsgRotateCurrentCCW);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Auto straighten pages" B_UTF8_ELLIPSIS),
		kMsgAutoStraighten);
	_Item(menu, B_TRANSLATE("Auto rotate pages" B_UTF8_ELLIPSIS),
		kMsgAutoRotate);
	_Item(menu, B_TRANSLATE("Straighten page" B_UTF8_ELLIPSIS),
		kMsgStraightenPage);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("OCR pages" B_UTF8_ELLIPSIS), kMsgOcrPages, 'C',
		B_SHIFT_KEY);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Insert pages from images" B_UTF8_ELLIPSIS),
		kMsgInsertImages);
	_Item(menu, B_TRANSLATE("Delete page"), kMsgDeletePage);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Tools"));
	_Item(menu, B_TRANSLATE("Hand"), kMsgToolHand);
	_Item(menu, B_TRANSLATE("Select text"), kMsgToolSelectText);
	_Item(menu, B_TRANSLATE("Straighten"), kMsgToolStraighten);
	menu->SetRadioMode(true);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Help"));
	_Item(menu, B_TRANSLATE("PowerPage website"), kMsgWebsite);
	bar->AddItem(menu);
	return bar;
}


ToolBar*
MainWindow::_BuildToolBar()
{
	ToolBar* bar = new ToolBar();
	bar->AddButton("open", NULL, B_TRANSLATE("Open"), kMsgOpenPanel);
	bar->AddButton("save", NULL, B_TRANSLATE("Save"), kMsgSave);
	bar->AddSeparator();
	bar->AddButton("side-pane", NULL, B_TRANSLATE("Side pane"),
		kMsgToggleSidePane, true);
	bar->AddSeparator();
	bar->AddButton("hand", NULL, B_TRANSLATE("Hand"), kMsgToolHand, true);
	bar->AddButton("select-text", NULL, B_TRANSLATE("Select text"),
		kMsgToolSelectText, true);
	bar->AddSeparator();
	bar->AddButton("zoom-out", NULL, B_TRANSLATE("Zoom out"), kMsgZoomOut);
	bar->AddButton("zoom-in", NULL, B_TRANSLATE("Zoom in"), kMsgZoomIn);
	BButton* button = bar->AddButton("fit-page", NULL,
		B_TRANSLATE("Fit page"), kMsgZoomSet);
	button->Message()->AddInt32("mode", kZoomFitPage);
	button = bar->AddButton("fit-width", NULL, B_TRANSLATE("Fit width"),
		'ZmFW');
	button->SetMessage(new BMessage(kMsgZoomSet));
	button->Message()->AddInt32("mode", kZoomFitWidth);
	bar->AddSeparator();
	bar->AddButton("rotate-ccw", NULL,
		B_TRANSLATE("Rotate view counterclockwise"), kMsgRotateViewCCW);
	bar->AddButton("rotate-cw", NULL, B_TRANSLATE("Rotate view clockwise"),
		kMsgRotateViewCW);
	bar->AddSeparator();
	bar->AddButton("ocr", B_TRANSLATE("OCR"), pp::OcrAvailable()
		? B_TRANSLATE("OCR pages") : B_TRANSLATE("OCR pages (text recognition "
			"is not available in this build)"), kMsgOcrPages);
	bar->AddButton("straighten", B_TRANSLATE("Straighten"),
		B_TRANSLATE("Auto straighten pages"), kMsgAutoStraighten);
	bar->AddGlue();
	bar->AddButton("find", NULL, B_TRANSLATE("Find"), kMsgFind);
	return bar;
}


DocumentView*
MainWindow::_Active() const
{
	if (fActive < 0 || fActive >= (int32)fDocuments.size())
		return NULL;
	return fDocuments[fActive];
}


void
MainWindow::MenusBeginning()
{
	DocumentView* document = _Active();
	bool has = document != NULL;
	bool idle = has && !document->IsBusy();
	bool selection = has && document->Pages()->HasSelection();

	for (int32 i = 0; BMenuItem* top = fMenuBar->ItemAt(i); i++) {
		BMenu* menu = top->Submenu();
		if (menu == NULL)
			continue;
		for (int32 j = 0; BMenuItem* item = menu->ItemAt(j); j++) {
			if (item->Message() == NULL)
				continue;
			switch (item->Message()->what) {
				case kMsgAutoRotate:
					// orientation detection needs text recognition
					item->SetEnabled(idle && pp::OcrAvailable());
					break;
				case kMsgSave:
				case kMsgSaveAs:
				case kMsgRotatePages:
				case kMsgRotateCurrentCW:
				case kMsgRotateCurrentCCW:
				case kMsgAutoStraighten:
				case kMsgStraightenPage:
				case kMsgOcrPages:
				case kMsgInsertImages:
				case kMsgDeletePage:
					item->SetEnabled(idle);
					break;
				case B_COPY:
					item->SetEnabled(selection);
					break;
				case kMsgOpenPanel:
				case kMsgNewFromImages:
				case kMsgWebsite:
				case B_ABOUT_REQUESTED:
				case B_QUIT_REQUESTED:
					break;
				case kMsgToggleSidePane:
					item->SetEnabled(has);
					item->SetMarked(has && document->IsSidePaneShown());
					break;
				case kMsgToolHand:
					item->SetMarked(fTool == kToolHand);
					break;
				case kMsgToolSelectText:
					item->SetMarked(fTool == kToolSelectText);
					break;
				case kMsgToolStraighten:
					item->SetMarked(fTool == kToolStraighten);
					break;
				default:
					item->SetEnabled(has);
			}
		}
	}
	if (fRecentMenu != NULL)
		fRecentMenu->Superitem()->SetEnabled(true);
}


void
MainWindow::MessageReceived(BMessage* message)
{
	DocumentView* document = _Active();
	PageView* pages = document != NULL ? document->Pages() : NULL;

	if (message->WasDropped()) {
		_HandleDrop(message);
		return;
	}

	switch (message->what) {
		case kMsgOpenPanel:
		case kMsgNewFromImages:
			if (message->what == kMsgOpenPanel)
				be_app->PostMessage(kMsgOpenPanel);
			else
				_ShowImagesPanel(kMsgNewFromImages);
			break;
		case kMsgOpen:
		case B_REFS_RECEIVED:
			_OpenRefs(message);
			break;
		case kMsgImagesPanelDone:
		{
			std::vector<entry_ref> refs;
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				refs.push_back(ref);
			if (refs.empty())
				break;
			if (message->GetInt32("mode", kMsgNewFromImages) == kMsgInsertImages
				&& document != NULL) {
				std::vector<BString> paths;
				for (const entry_ref& r : refs)
					paths.push_back(BPath(&r).Path());
				document->InsertImages(paths, pages->CurrentPage() + 1);
			} else
				_NewFromImages(refs);
			break;
		}
		case kMsgSave:
			if (document == NULL)
				break;
			if (document->Document()->Path().empty())
				_ShowSavePanel();
			else
				document->Save(NULL);
			_UpdateTitle();
			break;
		case kMsgSaveAs:
			if (document != NULL)
				_ShowSavePanel();
			break;
		case kMsgSavePanelDone:
		{
			entry_ref directory;
			const char* name;
			if (document == NULL
				|| message->FindRef("directory", &directory) != B_OK
				|| message->FindString("name", &name) != B_OK)
				break;
			BPath path(&directory);
			path.Append(name);
			if (document->Save(path.Path()) == B_OK) {
				document->SetTitle(path.Leaf());
				entry_ref ref;
				if (get_ref_for_path(path.Path(), &ref) == B_OK) {
					BNode node(&ref);
					BNodeInfo(&node).SetType("application/pdf");
					be_roster->AddToRecentDocuments(&ref, kAppSignature);
				}
			}
			_UpdateTitle();
			break;
		}
		case kMsgCloseTab:
			_Close(message->GetInt32("index", fActive));
			break;
		case kMsgTabSelected:
			_Select(message->GetInt32("index", 0));
			break;

		case B_COPY:
		case B_SELECT_ALL:
			if (pages != NULL)
				pages->MessageReceived(message);
			break;

		case kMsgFind:
			_ShowFind(true);
			break;
		case kMsgFindNext:
		case kMsgFindPrevious:
			if (fFindBar->IsHidden())
				_ShowFind(true);
			_Find(message->what == kMsgFindPrevious);
			break;
		case kMsgFindClose:
			_ShowFind(false);
			break;
		case kMsgFindTextChanged:
			// also sent when nothing changed (Enter); only a new query
			// drops the hits
			if (fLastFind != fFindBar->Text()
				|| fLastFindCase != fFindBar->CaseSensitive()) {
				if (document != NULL)
					document->ClearFind();
				fFindBar->SetResult("");
			}
			break;

		case kMsgZoomIn:
			if (pages != NULL)
				pages->ZoomIn();
			break;
		case kMsgZoomOut:
			if (pages != NULL)
				pages->ZoomOut();
			break;
		case kMsgZoomSet:
			if (pages != NULL) {
				pages->SetZoom(message->GetInt32("mode", kZoomCustom),
					message->GetFloat("zoom", 1));
			}
			break;
		case kMsgRotateViewCW:
		case kMsgRotateViewCCW:
			if (pages != NULL)
				pages->RotateView(message->what == kMsgRotateViewCW ? 90 : -90);
			break;
		case kMsgToggleSidePane:
			if (document != NULL)
				document->ShowSidePane(!document->IsSidePaneShown());
			_UpdateTools();
			break;
		case kMsgShowPane:
			if (document != NULL)
				document->ShowPaneTab(message->GetInt32("pane", 0));
			_UpdateTools();
			break;
		case kMsgFirstPage:
		case kMsgPreviousPage:
		case kMsgNextPage:
		case kMsgLastPage:
		{
			if (pages == NULL)
				break;
			int32 page = pages->CurrentPage();
			int32 count = document->Document()->PageCount();
			if (message->what == kMsgFirstPage)
				page = 0;
			else if (message->what == kMsgPreviousPage)
				page--;
			else if (message->what == kMsgNextPage)
				page++;
			else
				page = count - 1;
			pages->GoToPage(page);
			break;
		}
		case kMsgGoToPage:
			// the menu item puts the cursor in the page field
			if (BView* field = FindView("page"))
				field->MakeFocus(true);
			break;
		case kMsgPageTyped:
		{
			BTextControl* field = dynamic_cast<BTextControl*>(FindView("page"));
			if (pages != NULL && field != NULL) {
				pages->GoToPage(atoi(field->Text()) - 1);
				pages->MakeFocus(true);
			}
			break;
		}

		case kMsgToolHand:
		case kMsgToolSelectText:
		case kMsgToolStraighten:
			fTool = message->what == kMsgToolHand ? kToolHand
				: message->what == kMsgToolSelectText ? kToolSelectText
				: kToolStraighten;
			for (DocumentView* view : fDocuments)
				view->Pages()->SetTool(fTool);
			_UpdateTools();
			if (fTool == kToolStraighten) {
				fStatus->SetText(B_TRANSLATE("Drag along a line of text that "
					"should be level."));
			}
			break;

		case kMsgRotatePages:
		case kMsgAutoStraighten:
		case kMsgAutoRotate:
		{
			if (document == NULL || document->IsBusy())
				break;
			PagesDialog::mode mode = message->what == kMsgRotatePages
				? PagesDialog::kRotate : message->what == kMsgAutoStraighten
					? PagesDialog::kStraighten : PagesDialog::kAutoRotate;
			(new PagesDialog(this, mode, pages->CurrentPage(),
				document->Document()->PageCount(), BMessenger(document)))
				->Show();
			break;
		}
		case kMsgRotateCurrentCW:
		case kMsgRotateCurrentCCW:
		{
			if (document == NULL || document->IsBusy())
				break;
			BMessage run(kMsgRunRotate);
			run.AddInt32("pages", pages->CurrentPage());
			run.AddInt32("delta", message->what == kMsgRotateCurrentCW
				? 90 : 270);
			BMessenger(document).SendMessage(&run);
			break;
		}
		case kMsgStraightenPage:
		{
			if (document == NULL || document->IsBusy())
				break;
			BMessage start(kMsgStraightenAngle);
			start.AddInt32("page", pages->CurrentPage());
			start.AddFloat("angle", NAN);
			BMessenger(document).SendMessage(&start);
			fStatus->SetText(B_TRANSLATE("Move the slider until the text is "
				"level, or drag along a line with the Straighten tool."));
			break;
		}
		case kMsgOcrPages:
			if (document == NULL || document->IsBusy())
				break;
			(new OcrDialog(this, pages->CurrentPage(),
				document->Document()->PageCount(), BMessenger(document)))
				->Show();
			break;
		case kMsgInsertImages:
			if (document != NULL)
				_ShowImagesPanel(kMsgInsertImages);
			break;
		case kMsgDeletePage:
		{
			if (document == NULL || document->IsBusy())
				break;
			if (document->Document()->PageCount() < 2) {
				BAlert* alert = new BAlert(B_TRANSLATE("Delete page"),
					B_TRANSLATE("A document needs at least one page."),
					B_TRANSLATE("OK"));
				alert->Go(NULL);
				break;
			}
			BString text;
			text.SetToFormat(B_TRANSLATE("Delete page %d? This cannot be "
				"undone, but the file only changes when you save it."),
				(int)pages->CurrentPage() + 1);
			BAlert* alert = new BAlert(B_TRANSLATE("Delete page"), text,
				B_TRANSLATE("Cancel"), B_TRANSLATE("Delete"), NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetShortcut(0, B_ESCAPE);
			if (alert->Go() == 1) {
				std::vector<int> list = {(int)pages->CurrentPage()};
				pp::Status status = document->Document()->DeletePages(list);
				if (!status.Ok()) {
					(new BAlert(B_TRANSLATE("Delete page"),
						status.Message().c_str(), B_TRANSLATE("OK")))
						->Go(NULL);
				}
				BMessage changed(kMsgJobDone);
				changed.AddInt32("status", status.Code());
				changed.AddBool("pages moved", true);
				BMessenger(document).SendMessage(&changed);
			}
			break;
		}
		case kMsgWebsite:
		{
			const char* args[] = {kWebsite, NULL};
			be_roster->Launch("application/x-vnd.Be.URL.https", 1, args);
			break;
		}

		// notifications from the documents
		case kMsgPageChanged:
		case kMsgZoomChanged:
		case kMsgDocumentChanged:
		case kMsgSelectionChanged:
		case kMsgSearchDone:
		case kMsgStatusText:
		{
			DocumentView* source = NULL;
			message->FindPointer("source", (void**)&source);
			if (source != document)
				break;
			if (message->what == kMsgStatusText)
				fStatus->SetText(message->GetString("text", ""));
			else if (message->what == kMsgSearchDone) {
				BString result;
				if (document->IsSearching())
					result = B_TRANSLATE("Searching…");
				else if (document->HitCount() == 0)
					result = B_TRANSLATE("Not found");
				else {
					result.SetToFormat(B_TRANSLATE("%d of %d"),
						(int)document->CurrentHit() + 1,
						(int)document->HitCount());
				}
				fFindBar->SetResult(result);
			}
			_UpdateStatus();
			if (message->what == kMsgDocumentChanged)
				_UpdateTitle();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


void
MainWindow::_OpenRefs(BMessage* message)
{
	std::vector<entry_ref> images;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (IsPdf(ref))
			_Open(ref);
		else if (IsImage(ref))
			images.push_back(ref);
		else {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" is neither a PDF document "
				"nor an image."), LeafName(ref).String());
			(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL,
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
		}
	}
	if (!images.empty())
		_NewFromImages(images);
}


void
MainWindow::_Open(const entry_ref& ref)
{
	BPath path(&ref);
	// already open: show it
	for (int32 i = 0; i < (int32)fDocuments.size(); i++) {
		if (fDocuments[i]->Document()->Path() == path.Path()) {
			_Select(i);
			return;
		}
	}

	std::unique_ptr<pp::Document> document;
	pp::Status status = pp::Document::Open(path.Path(), &document);
	if (status.Code() == pp::kStatusNeedsPassword) {
		status = pp::Status(pp::kStatusUnsupported, B_TRANSLATE("This "
			"document is protected by a password. PowerPage cannot open "
			"protected documents yet."));
	}
	if (!status.Ok()) {
		BString text;
		text.SetToFormat(B_TRANSLATE("Could not open \"%s\".\n\n%s"),
			path.Leaf(), status.Message().c_str());
		(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
		return;
	}
	be_roster->AddToRecentDocuments(&ref, kAppSignature);
	Settings& settings = Settings::Get();
	settings.Lock();
	BPath parent;
	if (path.GetParent(&parent) == B_OK)
		settings.LastFolder = parent.Path();
	settings.Unlock();

	_AddDocument(new DocumentView(
		std::shared_ptr<pp::Document>(document.release()), path.Leaf()));
}


void
MainWindow::_NewFromImages(const std::vector<entry_ref>& refs)
{
	std::vector<std::string> paths;
	for (const entry_ref& ref : refs)
		paths.push_back(BPath(&ref).Path());
	std::unique_ptr<pp::Document> document;
	pp::Status status = pp::Document::CreateFromImages(paths, &document);
	if (!status.Ok()) {
		(new BAlert(B_TRANSLATE("New from images"), status.Message().c_str(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))
			->Go(NULL);
		return;
	}
	static int32 sUntitled = 0;
	BString title = B_TRANSLATE("Untitled");
	if (++sUntitled > 1)
		title << " " << sUntitled;
	_AddDocument(new DocumentView(
		std::shared_ptr<pp::Document>(document.release()), title));
}


void
MainWindow::_AddDocument(DocumentView* view)
{
	view->Pages()->SetTool(fTool);
	fDocuments.push_back(view);
	fCards->AddView(view);
	fTabBar->AddTab(view->Title());
	if (fTabBar->IsHidden())
		fTabBar->Show();
	_Select(fDocuments.size() - 1);
}


void
MainWindow::_Select(int32 index)
{
	if (index < 0 || index >= (int32)fDocuments.size()) {
		fActive = -1;
		fCards->SetVisibleItem((int32)0);
		_UpdateTitle();
		_UpdateStatus();
		_UpdateTools();
		return;
	}
	fActive = index;
	fCards->SetVisibleItem(index + 1);
	fTabBar->Select(index);
	fDocuments[index]->Pages()->MakeFocus(true);
	fStatus->SetText("");
	if (!fFindBar->IsHidden()) {
		fFindBar->SetResult("");
		fDocuments[index]->ClearFind();
	}
	_UpdateTitle();
	_UpdateStatus();
	_UpdateTools();
}


bool
MainWindow::_ConfirmClose(DocumentView* view)
{
	if (!view->Document()->IsModified())
		return true;
	BString text;
	text.SetToFormat(B_TRANSLATE("Save changes to \"%s\" before closing?"),
		view->Title().String() + (view->Title().StartsWith("*") ? 1 : 0));
	BAlert* alert = new BAlert(B_TRANSLATE("Close"), text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Don't save"), B_TRANSLATE("Save"),
		B_WIDTH_AS_USUAL, B_OFFSET_SPACING, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	int32 choice = alert->Go();
	if (choice == 0)
		return false;
	if (choice == 1)
		return true;
	if (view->Document()->Path().empty()) {
		// a new document: Save as first, then close it from the menu
		_ShowSavePanel();
		return false;
	}
	return view->Save(NULL) == B_OK;
}


bool
MainWindow::_Close(int32 index)
{
	if (index < 0 || index >= (int32)fDocuments.size())
		return true;
	DocumentView* view = fDocuments[index];
	if (view->IsBusy()) {
		(new BAlert(B_TRANSLATE("Close"), B_TRANSLATE("Wait until the "
			"document's current task has finished, or cancel it."),
			B_TRANSLATE("OK")))->Go(NULL);
		return false;
	}
	if (index != fActive)
		_Select(index);
	if (!_ConfirmClose(view))
		return false;

	fCards->RemoveView(view);
	view->RemoveSelf();
	delete view;
	fDocuments.erase(fDocuments.begin() + index);
	fTabBar->RemoveTab(index);
	if (fDocuments.empty())
		fTabBar->Hide();
	_Select(std::min(index, (int32)fDocuments.size() - 1));
	return true;
}


void
MainWindow::_ShowSavePanel()
{
	DocumentView* document = _Active();
	if (document == NULL)
		return;
	if (fSavePanel == NULL) {
		fSavePanel = new BFilePanel(B_SAVE_PANEL, new BMessenger(this), NULL,
			0, false, new BMessage(kMsgSavePanelDone));
	}
	BString name = document->Title();
	if (name.StartsWith("*"))
		name.Remove(0, 1);
	if (!name.IEndsWith(".pdf"))
		name << ".pdf";
	fSavePanel->SetSaveText(name);
	fSavePanel->Window()->SetTitle(B_TRANSLATE("Save as"));
	fSavePanel->Show();
}


void
MainWindow::_ShowImagesPanel(uint32 what)
{
	if (fImagesPanel == NULL) {
		fImagesPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
			NULL, B_FILE_NODE, true, NULL, NULL, false, true);
	}
	BMessage* message = new BMessage(kMsgImagesPanelDone);
	message->AddInt32("mode", what);
	fImagesPanel->SetMessage(message);
	delete message;
	fImagesPanel->Window()->SetTitle(what == kMsgInsertImages
		? B_TRANSLATE("Insert pages from images")
		: B_TRANSLATE("New from images"));
	fImagesPanel->Show();
}


void
MainWindow::_HandleDrop(BMessage* message)
{
	std::vector<entry_ref> pdfs;
	std::vector<entry_ref> images;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (IsPdf(ref))
			pdfs.push_back(ref);
		else if (IsImage(ref))
			images.push_back(ref);
	}
	for (const entry_ref& pdf : pdfs)
		_Open(pdf);
	if (images.empty())
		return;

	// images dropped on an open document's pages become pages after the
	// current one; anywhere else, a new document
	DocumentView* document = _Active();
	BPoint where;
	if (document != NULL && message->FindPoint("_drop_point_", &where) == B_OK
		&& pdfs.empty()) {
		PageView* pages = document->Pages();
		BPoint local = pages->ConvertFromScreen(where);
		if (pages->Bounds().Contains(local) && !document->IsBusy()) {
			std::vector<BString> paths;
			for (const entry_ref& image : images)
				paths.push_back(BPath(&image).Path());
			document->InsertImages(paths, pages->CurrentPage() + 1);
			return;
		}
	}
	_NewFromImages(images);
}


void
MainWindow::_UpdateTitle()
{
	DocumentView* document = _Active();
	if (document == NULL) {
		SetTitle(kAppName);
		return;
	}
	BString title = document->Title();
	title << " - " << kAppName;
	SetTitle(title);
	for (int32 i = 0; i < (int32)fDocuments.size(); i++)
		fTabBar->SetLabel(i, fDocuments[i]->Title());
}


void
MainWindow::_UpdateStatus()
{
	DocumentView* document = _Active();
	fStatus->SetHasDocument(document != NULL);
	if (document == NULL) {
		fStatus->SetZoom(1, kZoomCustom);
		return;
	}
	PageView* pages = document->Pages();
	fStatus->SetPage(pages->CurrentPage(), document->Document()->PageCount());
	fStatus->SetZoom(pages->Zoom(), pages->ZoomMode());
	fStatus->SetDocumentState(document->IsBusy()
		? B_TRANSLATE("Working…") : document->TextState().String());
	_UpdateTools();
}


void
MainWindow::_UpdateTools()
{
	DocumentView* document = _Active();
	bool has = document != NULL;
	bool idle = has && !document->IsBusy();
	fToolBar->SetPressed(kMsgToolHand, fTool == kToolHand);
	fToolBar->SetPressed(kMsgToolSelectText, fTool == kToolSelectText);
	fToolBar->SetPressed(kMsgToggleSidePane,
		has && document->IsSidePaneShown());
	for (uint32 what : std::initializer_list<uint32>{kMsgZoomOut, kMsgZoomIn, kMsgZoomSet,
			kMsgRotateViewCCW, kMsgRotateViewCW, kMsgFind, kMsgToolHand,
			kMsgToolSelectText, kMsgToggleSidePane, (uint32)'ZmFW'})
		fToolBar->SetEnabled(what, has);
	for (uint32 what : std::initializer_list<uint32>{kMsgSave, kMsgOcrPages, kMsgAutoStraighten})
		fToolBar->SetEnabled(what, idle);
}


void
MainWindow::_ShowFind(bool show)
{
	if (show) {
		if (_Active() == NULL)
			return;
		if (fFindBar->IsHidden())
			fFindBar->Show();
		fFindBar->Focus();
	} else {
		if (!fFindBar->IsHidden())
			fFindBar->Hide();
		if (DocumentView* document = _Active()) {
			document->ClearFind();
			document->Pages()->MakeFocus(true);
		}
	}
}


void
MainWindow::_Find(bool backwards)
{
	DocumentView* document = _Active();
	if (document == NULL)
		return;
	fLastFind = fFindBar->Text();
	fLastFindCase = fFindBar->CaseSensitive();
	document->Find(fLastFind, fLastFindCase, backwards);
}


bool
MainWindow::QuitRequested()
{
	while (!fDocuments.empty()) {
		if (!_Close(fDocuments.size() - 1))
			return false;
	}
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.WindowFrame = Frame();
	settings.Save();
	settings.Unlock();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}
