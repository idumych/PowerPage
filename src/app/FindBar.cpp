/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "FindBar.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include "Constants.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FindBar"


FindBar::FindBar()
	:
	BGroupView(B_HORIZONTAL, B_USE_SMALL_SPACING)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
	fText = new BTextControl("find text", B_TRANSLATE("Find:"), "",
		new BMessage(kMsgFindNext));
	fText->SetModificationMessage(new BMessage(kMsgFindTextChanged));
	fText->SetExplicitMinSize(BSize(fText->StringWidth("m") * 22,
		B_SIZE_UNSET));
	BButton* previous = new BButton("find previous", B_TRANSLATE("Previous"),
		new BMessage(kMsgFindPrevious));
	BButton* next = new BButton("find next", B_TRANSLATE("Next"),
		new BMessage(kMsgFindNext));
	fCase = new BCheckBox("match case", B_TRANSLATE("Match case"),
		new BMessage(kMsgFindTextChanged));
	fResult = new BStringView("find result", "");
	BButton* close = new BButton("find close", B_TRANSLATE("Close"),
		new BMessage(kMsgFindClose));

	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_SPACING)
		.Add(fText)
		.Add(previous)
		.Add(next)
		.Add(fCase)
		.Add(fResult)
		.AddGlue()
		.Add(close);
}


void
FindBar::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// the text control's Enter, the buttons and the check box report to the
	// window (their default target)
}


const char*
FindBar::Text() const
{
	return fText->Text();
}


bool
FindBar::CaseSensitive() const
{
	return fCase->Value() == B_CONTROL_ON;
}


void
FindBar::SetResult(const char* text)
{
	fResult->SetText(text);
}


void
FindBar::Focus()
{
	fText->MakeFocus(true);
	fText->TextView()->SelectAll();
}
