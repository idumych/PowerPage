/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "MainWindow.h"

#include <Application.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Path.h>
#include <StringView.h>

#include "Constants.h"
#include "Engine.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


MainWindow::MainWindow()
	:
	BWindow(BRect(100, 100, 900, 700), kAppName, B_DOCUMENT_WINDOW,
		B_AUTO_UPDATE_SIZE_LIMITS)
{
	BMenuBar* menuBar = new BMenuBar("menu bar");
	BMenu* file = new BMenu(B_TRANSLATE("File"));
	BMenuItem* item = new BMenuItem(B_TRANSLATE("Open" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenPanel), 'O');
	item->SetTarget(be_app);
	file->AddItem(item);
	file->AddSeparatorItem();
	item = new BMenuItem(B_TRANSLATE("About PowerPage" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED));
	item->SetTarget(be_app);
	file->AddItem(item);
	file->AddItem(new BMenuItem(B_TRANSLATE("Quit"),
		new BMessage(B_QUIT_REQUESTED), 'Q'));
	menuBar->AddItem(file);

	fStatus = new BStringView("status", B_TRANSLATE("No document open."));
	fStatus->SetAlignment(B_ALIGN_CENTER);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(menuBar)
		.AddGroup(B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.AddGlue()
			.Add(fStatus)
			.AddGlue()
		.End();
	CenterOnScreen();
}


void
MainWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOpen:
		{
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				_Open(ref);
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


bool
MainWindow::QuitRequested()
{
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
MainWindow::_Open(const entry_ref& ref)
{
	BPath path(&ref);
	std::unique_ptr<pp::Document> document;
	pp::Status status = pp::Document::Open(path.Path(), &document);
	BString text;
	if (status.Ok()) {
		text.SetToFormat(B_TRANSLATE("%s: %d pages (engine: %s)"),
			path.Leaf(), document->PageCount(),
			pp::EngineDescription().c_str());
	} else
		text.SetToFormat("%s: %s", path.Leaf(), status.Message().c_str());
	fStatus->SetText(text.String());
}
