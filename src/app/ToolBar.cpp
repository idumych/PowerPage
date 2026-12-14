/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "ToolBar.h"

#include <Bitmap.h>
#include <Button.h>
#include <PopUpMenu.h>
#include <SeparatorView.h>
#include <SpaceLayoutItem.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Icons.h"


static const uint32 kMsgOpenMenu = 'TbMn';


// A small downward triangle in the control text colour, for the drop-down
// arrows. The caller owns it.
static BBitmap*
ArrowIcon()
{
	const int32 width = 7;
	const int32 height = 4;
	BBitmap* bitmap = new BBitmap(BRect(0, 0, width - 1, height - 1),
		B_RGBA32);
	rgb_color text = ui_color(B_CONTROL_TEXT_COLOR);
	uint32* bits = (uint32*)bitmap->Bits();
	int32 stride = bitmap->BytesPerRow() / 4;
	for (int32 y = 0; y < height; y++) {
		for (int32 x = 0; x < width; x++) {
			bool inside = x >= y && x < width - y;
			bits[y * stride + x] = inside ? (0xffu << 24)
				| ((uint32)text.red << 16) | ((uint32)text.green << 8)
				| text.blue : 0;
		}
	}
	return bitmap;
}


ToolBar::ToolBar()
	:
	BGroupView(B_HORIZONTAL, 1)
{
	GroupLayout()->SetInsets(B_USE_SMALL_SPACING, 4, B_USE_SMALL_SPACING, 4);
}


ToolBar::~ToolBar()
{
	for (auto& entry : fMenus)
		delete entry.second;
}


void
ToolBar::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	for (auto& entry : fMenus) {
		entry.first->SetTarget(this);
		entry.second->SetTargetForItems(Window());
	}
}


void
ToolBar::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOpenMenu:
		{
			int32 index = message->GetInt32("index", -1);
			if (index < 0 || index >= (int32)fMenus.size())
				break;
			// under the tool button the arrow belongs to, as Xournal++ does
			BButton* arrow = fMenus[index].first;
			BView* tool = arrow->PreviousSibling();
			BView* anchor = tool != NULL ? tool : arrow;
			BPoint where = anchor->ConvertToScreen(
				anchor->Bounds().LeftBottom() + BPoint(0, 1));
			fMenus[index].second->Go(where, true, true, true);
			break;
		}
		default:
			BGroupView::MessageReceived(message);
	}
}


BButton*
ToolBar::AddButton(const char* icon, const char* label, const char* toolTip,
	uint32 what, bool toggle)
{
	BButton* button = new BButton(icon, label, new BMessage(what));
	const BBitmap* bitmap = icon != NULL
		? ToolbarIcon(icon, ToolbarIconSize()) : NULL;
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
		// 32 x 32 for 24 x 24 icons, as Xournal++'s
		int32 size = ToolbarIconSize() + 8;
		button->SetExplicitSize(BSize(size - 1, size - 1));
	}
	GroupLayout()->AddView(button);
	fButtons[what] = button;
	return button;
}


BButton*
ToolBar::AddMenuButton(const char* icon, const char* toolTip, uint32 what,
	BPopUpMenu* menu)
{
	BButton* button = AddButton(icon, NULL, toolTip, what, true);
	BMessage* open = new BMessage(kMsgOpenMenu);
	open->AddInt32("index", fMenus.size());
	BButton* arrow = new BButton(NULL, NULL, open);
	BBitmap* bitmap = ArrowIcon();
	arrow->SetIcon(bitmap);
	delete bitmap;
	arrow->SetFlat(true);
	arrow->SetToolTip(toolTip);
	arrow->SetExplicitSize(BSize(11, ToolbarIconSize() + 7));
	GroupLayout()->AddView(arrow);
	fMenus.push_back(std::make_pair(arrow, menu));
	return button;
}


BButton*
ToolBar::AddColor(int32 index, uint32 color, const char* toolTip,
	uint32 what)
{
	BString name;
	name.SetToFormat("color %d", (int)index);
	BMessage* message = new BMessage(what);
	message->AddUInt32("color", color);
	BButton* button = new BButton(name, NULL, message);
	// 12 px dots at a 25 px pitch, as measured on Xournal++'s
	int32 size = ToolbarIconSize();
	BBitmap* bitmap = SwatchIcon(color, size * 2 / 3, size / 2.0f);
	button->SetIcon(bitmap);
	delete bitmap;
	button->SetFlat(true);
	button->SetBehavior(BButton::B_TOGGLE_BEHAVIOR);
	button->SetToolTip(toolTip);
	button->SetExplicitSize(BSize(size, size + 7));
	GroupLayout()->AddView(button);
	return button;
}


void
ToolBar::AddView(BView* view)
{
	GroupLayout()->AddView(view);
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


BButton*
ToolBar::Button(const char* name) const
{
	return dynamic_cast<BButton*>(FindView(name));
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


/*static*/ BBitmap*
ToolBar::SwatchIcon(uint32 color, int32 size, float diameter, bool round)
{
	BBitmap* bitmap = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
	uint32* bits = (uint32*)bitmap->Bits();
	int32 stride = bitmap->BytesPerRow() / 4;
	float center = size / 2.0f;
	float radius = diameter / 2;
	// a grey rim, so that white shows on a light toolbar
	const float rim[3] = {96, 96, 96};
	float fill[3] = {(float)((color >> 16) & 0xff),
		(float)((color >> 8) & 0xff), (float)(color & 0xff)};
	for (int32 y = 0; y < size; y++) {
		for (int32 x = 0; x < size; x++) {
			float dx = fabsf(x + 0.5f - center);
			float dy = fabsf(y + 0.5f - center);
			float distance = round ? hypotf(dx, dy) : std::max(dx, dy);
			float alpha = std::max(0.0f, std::min(1.0f,
				radius + 0.5f - distance));
			float edge = std::max(0.0f, std::min(1.0f,
				distance - (radius - 1.5f)));
			uint32 pixel = (uint32)(alpha * 255 + 0.5f) << 24;
			for (int32 c = 0; c < 3; c++) {
				uint32 value = (uint32)(fill[c] * (1 - edge) + rim[c] * edge
					+ 0.5f);
				pixel |= value << (16 - 8 * c);
			}
			bits[y * stride + x] = alpha > 0 ? pixel : 0;
		}
	}
	return bitmap;
}
