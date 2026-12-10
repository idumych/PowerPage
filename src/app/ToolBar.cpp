/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "ToolBar.h"

#include <Button.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>

#include "Icons.h"


ToolBar::ToolBar()
	:
	BGroupView(B_HORIZONTAL, 1)
{
	GroupLayout()->SetInsets(B_USE_SMALL_SPACING, 2, B_USE_SMALL_SPACING, 2);
}


BButton*
ToolBar::AddButton(const char* icon, const char* label, const char* toolTip,
	uint32 what, bool toggle)
{
	BButton* button = new BButton(icon, label, new BMessage(what));
	const BBitmap* bitmap = ToolbarIcon(icon, ToolbarIconSize());
	if (bitmap != NULL)
		button->SetIcon(bitmap);
	else if (label == NULL)
		button->SetLabel(toolTip);	// no icon resource: say what it does
	button->SetFlat(true);
	if (toggle)
		button->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
	if (toolTip != NULL)
		button->SetToolTip(toolTip);
	if (label == NULL && bitmap != NULL) {
		int32 size = ToolbarIconSize() + 8;
		button->SetExplicitSize(BSize(size - 1, size - 1));
	}
	GroupLayout()->AddView(button);
	fButtons[what] = button;
	return button;
}


void
ToolBar::AddSeparator()
{
	BSeparatorView* separator = new BSeparatorView(B_VERTICAL);
	GroupLayout()->AddView(separator);
}


void
ToolBar::AddGlue()
{
	GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
}


void
ToolBar::SetEnabled(uint32 what, bool enabled)
{
	auto it = fButtons.find(what);
	if (it != fButtons.end() && it->second->IsEnabled() != enabled)
		it->second->SetEnabled(enabled);
}


void
ToolBar::SetPressed(uint32 what, bool pressed)
{
	auto it = fButtons.find(what);
	if (it != fButtons.end())
		it->second->SetValue(pressed ? B_CONTROL_ON : B_CONTROL_OFF);
}


void
ToolBar::SetTarget(BHandler* target)
{
	for (auto& entry : fButtons)
		entry.second->SetTarget(target);
}
