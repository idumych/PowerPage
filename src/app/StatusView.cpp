/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "StatusView.h"

#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <Slider.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"
#include "JournalView.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "StatusView"


// 2^(value / 100): -300 is 12.5 %, 300 is 800 %
static const int32 kSliderMin = -300;
static const int32 kSliderMax = 300;


StatusView::StatusView()
	:
	BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)
{
	fPage = new BTextControl("page", B_TRANSLATE("Page"), "",
		new BMessage(kMsgPageTyped));
	fPage->TextView()->SetExplicitMinSize(BSize(fPage->StringWidth("00000"),
		B_SIZE_UNSET));
	fPage->SetExplicitMaxSize(BSize(fPage->StringWidth("Page 00000") + 24,
		B_SIZE_UNSET));
	for (uint32 c = 0; c < 256; c++) {
		if (c < '0' || c > '9')
			fPage->TextView()->DisallowChar(c);
	}
	fCount = new BStringView("count", "");

	fLayerMenu = new BPopUpMenu("layer");
	fLayerField = new BMenuField("layer field", B_TRANSLATE("Layer"),
		fLayerMenu);
	fLayerField->SetExplicitMaxSize(BSize(fLayerField->StringWidth(
		"Layer Layer 00 with a name") + 30, B_SIZE_UNSET));

	fText = new BStringView("text", "");
	fText->SetExplicitMinSize(BSize(50, B_SIZE_UNSET));
	fText->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fText->SetTruncation(B_TRUNCATE_END);

	fZoomButtons = new ToolBar();
	BButton* fit = fZoomButtons->AddButton("zoom-fit", NULL,
		B_TRANSLATE("Zoom to fit"), kMsgZoomSet, true);
	fit->Message()->AddInt32("mode", kZoomFitWidth);
	fZoomButtons->AddButton("zoom-out", NULL, B_TRANSLATE("Zoom out"),
		kMsgZoomOut);
	fZoomSlider = new BSlider("zoom slider", NULL,
		new BMessage(kMsgZoomSlider), kSliderMin, kSliderMax, B_HORIZONTAL);
	fZoomSlider->SetModificationMessage(new BMessage(kMsgZoomSlider));
	fZoomSlider->SetExplicitSize(BSize(100, B_SIZE_UNSET));
	fZoomSlider->SetToolTip(B_TRANSLATE("Zoom"));
	fZoomValue = new BStringView("zoom value", "100 %");
	fZoomValue->SetExplicitMinSize(BSize(fZoomValue->StringWidth("0000 %"),
		B_SIZE_UNSET));
	fZoomValue->SetAlignment(B_ALIGN_RIGHT);
	fZoomIn = new ToolBar();
	fZoomIn->AddButton("zoom-in", NULL, B_TRANSLATE("Zoom in"), kMsgZoomIn);

	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_SPACING, 0, B_USE_SMALL_SPACING, 0)
		.Add(fPage)
		.Add(fCount)
		.Add(new BSeparatorView(B_VERTICAL))
		.Add(fLayerField)
		.Add(new BSeparatorView(B_VERTICAL))
		.Add(fText, 4)
		.Add(fZoomButtons)
		.Add(fZoomSlider)
		.Add(fZoomValue)
		.Add(fZoomIn);
	SetHasDocument(false);
}


void
StatusView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// every control reports to the window
	fPage->SetTarget(Window());
	fZoomSlider->SetTarget(Window());
}


void
StatusView::SetPage(int32 page, int32 count)
{
	BString text;
	text << page + 1;
	// only when it changed: SetText() would throw away what is being typed
	if (text != fPage->Text() && !fPage->TextView()->IsFocus())
		fPage->SetText(text);
	text.SetToFormat(B_TRANSLATE("of %d"), (int)count);
	fCount->SetText(text);
}


void
StatusView::SetLayers(const std::vector<BString>& names, int32 current)
{
	fLayerMenu->RemoveItems(0, fLayerMenu->CountItems(), true);
	// top layer first, as Xournal++ lists them
	for (int32 i = (int32)names.size() - 1; i >= 0; i--) {
		BMessage* message = new BMessage(kMsgSelectLayer);
		message->AddInt32("layer", i);
		BMenuItem* item = new BMenuItem(names[i], message);
		item->SetMarked(i == current);
		item->SetTarget(Window());
		fLayerMenu->AddItem(item);
	}
	if (names.empty() && fLayerMenu->Superitem() != NULL)
		fLayerMenu->Superitem()->SetLabel("");
}


void
StatusView::SetZoom(float zoom, int32 mode)
{
	BString text;
	text.SetToFormat("%d %%", (int)roundf(zoom * 100));
	fZoomValue->SetText(text);
	// SetValue() sends no message, so this doesn't come back as a change
	fZoomSlider->SetValue(SliderValue(zoom));
	BButton* fit = fZoomButtons->Button("zoom-fit");
	if (fit != NULL)
		fit->SetValue(mode == kZoomFitWidth ? B_CONTROL_ON : B_CONTROL_OFF);
}


void
StatusView::SetText(const char* text)
{
	fText->SetText(text);
}


void
StatusView::SetHasDocument(bool hasDocument)
{
	fPage->SetEnabled(hasDocument);
	fLayerField->SetEnabled(hasDocument);
	fZoomSlider->SetEnabled(hasDocument);
	fZoomButtons->SetEnabled(kMsgZoomSet, hasDocument);
	fZoomButtons->SetEnabled(kMsgZoomOut, hasDocument);
	fZoomIn->SetEnabled(kMsgZoomIn, hasDocument);
	if (!hasDocument) {
		fPage->SetText("");
		fCount->SetText("");
		SetLayers(std::vector<BString>(), -1);
	}
}


/*static*/ float
StatusView::SliderZoom(int32 value)
{
	return powf(2, value / 100.0f);
}


/*static*/ int32
StatusView::SliderValue(float zoom)
{
	int32 value = (int32)roundf(log2f(std::max(zoom, 0.01f)) * 100);
	return std::max(kSliderMin, std::min(kSliderMax, value));
}
