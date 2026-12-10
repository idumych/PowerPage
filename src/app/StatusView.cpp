/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "StatusView.h"

#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <cmath>

#include "Constants.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StatusView"


static BMessage*
ZoomMessage(int32 mode, float zoom)
{
	BMessage* message = new BMessage(kMsgZoomSet);
	message->AddInt32("mode", mode);
	message->AddFloat("zoom", zoom);
	return message;
}


StatusView::StatusView()
	:
	BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)
{
	fNavigation = new ToolBar();
	fNavigation->AddButton("first-page", NULL, B_TRANSLATE("First page"),
		kMsgFirstPage);
	fNavigation->AddButton("previous-page", NULL,
		B_TRANSLATE("Previous page"), kMsgPreviousPage);

	fPage = new BTextControl("page", NULL, "", new BMessage(kMsgPageTyped));
	fPage->SetExplicitMaxSize(BSize(fPage->StringWidth("00000") + 16,
		B_SIZE_UNSET));
	for (uint32 c = 0; c < 256; c++) {
		if (c < '0' || c > '9')
			fPage->TextView()->DisallowChar(c);
	}
	fCount = new BStringView("count", "/ 0");

	fNext = new ToolBar();
	fNext->AddButton("next-page", NULL, B_TRANSLATE("Next page"),
		kMsgNextPage);
	fNext->AddButton("last-page", NULL, B_TRANSLATE("Last page"),
		kMsgLastPage);

	fText = new BStringView("text", "");
	fText->SetExplicitMinSize(BSize(50, B_SIZE_UNSET));
	fText->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fText->SetTruncation(B_TRUNCATE_END);
	fState = new BStringView("state", "");

	fZoomButtons = new ToolBar();
	fZoomButtons->AddButton("zoom-out", NULL, B_TRANSLATE("Zoom out"),
		kMsgZoomOut);
	fZoomMenu = new BPopUpMenu("zoom", false, false);
	fZoomMenu->AddItem(new BMenuItem(B_TRANSLATE("Fit page"),
		ZoomMessage(kZoomFitPage, 1)));
	fZoomMenu->AddItem(new BMenuItem(B_TRANSLATE("Fit width"),
		ZoomMessage(kZoomFitWidth, 1)));
	fZoomMenu->AddItem(new BMenuItem(B_TRANSLATE("Actual size"),
		ZoomMessage(kZoomActualSize, 1)));
	fZoomMenu->AddSeparatorItem();
	for (int percent : {25, 50, 75, 100, 125, 150, 200, 300, 400, 800}) {
		BString label;
		label << percent << " %";
		fZoomMenu->AddItem(new BMenuItem(label,
			ZoomMessage(kZoomCustom, percent / 100.0f)));
	}
	fZoomField = new BMenuField("zoom field", NULL, fZoomMenu);
	fZoomField->SetExplicitMaxSize(BSize(fZoomField->StringWidth(
		"Fit width 8888 %") + 30, B_SIZE_UNSET));
	fZoomIn = new ToolBar();
	fZoomIn->AddButton("zoom-in", NULL, B_TRANSLATE("Zoom in"), kMsgZoomIn);

	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_SPACING, 0, B_USE_SMALL_SPACING, 0)
		.Add(fNavigation)
		.Add(fPage)
		.Add(fCount)
		.Add(fNext)
		.Add(new BSeparatorView(B_VERTICAL))
		.Add(fText, 4)
		.Add(new BSeparatorView(B_VERTICAL))
		.Add(fState)
		.Add(new BSeparatorView(B_VERTICAL))
		.Add(fZoomButtons)
		.Add(fZoomField)
		.Add(fZoomIn);
	SetHasDocument(false);
}


void
StatusView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// every control reports to the window
	fZoomMenu->SetTargetForItems(Window());
	fPage->SetTarget(Window());
}


void
StatusView::SetPage(int32 page, int32 count)
{
	BString text;
	text << page + 1;
	fPage->SetText(text);
	text = "/ ";
	text << count;
	fCount->SetText(text);
}


void
StatusView::SetZoom(float zoom, int32 mode)
{
	BString text;
	switch (mode) {
		case kZoomFitPage:
			text.SetToFormat(B_TRANSLATE("Fit page (%d %%)"),
				(int)roundf(zoom * 100));
			break;
		case kZoomFitWidth:
			text.SetToFormat(B_TRANSLATE("Fit width (%d %%)"),
				(int)roundf(zoom * 100));
			break;
		default:
			text.SetToFormat("%d %%", (int)roundf(zoom * 100));
	}
	if (fZoomMenu->Superitem() != NULL)
		fZoomMenu->Superitem()->SetLabel(text);
}


void
StatusView::SetText(const char* text)
{
	fText->SetText(text);
}


void
StatusView::SetDocumentState(const char* state)
{
	fState->SetText(state);
}


void
StatusView::SetHasDocument(bool hasDocument)
{
	fPage->SetEnabled(hasDocument);
	fZoomField->SetEnabled(hasDocument);
	for (uint32 what : {kMsgFirstPage, kMsgPreviousPage})
		fNavigation->SetEnabled(what, hasDocument);
	for (uint32 what : {kMsgNextPage, kMsgLastPage})
		fNext->SetEnabled(what, hasDocument);
	fZoomButtons->SetEnabled(kMsgZoomOut, hasDocument);
	fZoomIn->SetEnabled(kMsgZoomIn, hasDocument);
	if (!hasDocument) {
		fPage->SetText("");
		fCount->SetText("/ 0");
		fState->SetText("");
	}
}
