/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "TabBar.h"

#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"


TabBar::TabBar()
	:
	BView("tab bar", B_WILL_DRAW | B_FULL_UPDATE_ON_RESIZE),
	fSelected(-1),
	fHoverClose(-1),
	fPressedClose(-1)
{
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
}


float
TabBar::_Height() const
{
	font_height fh;
	be_plain_font->GetHeight(&fh);
	return ceilf(fh.ascent + fh.descent) + 12;
}


BSize
TabBar::MinSize()
{
	return BSize(50, _Height());
}


BSize
TabBar::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, _Height());
}


BSize
TabBar::PreferredSize()
{
	return BSize(400, _Height());
}


BRect
TabBar::_TabFrame(int32 index) const
{
	float plus = _Height();
	float available = Bounds().Width() - plus - 4;
	float width = std::min(220.0f, std::max(60.0f,
		available / std::max((size_t)1, fLabels.size())));
	return BRect(2 + index * width, 3, 2 + (index + 1) * width - 2,
		Bounds().bottom);
}


BRect
TabBar::_CloseFrame(int32 index) const
{
	BRect tab = _TabFrame(index);
	float size = floorf(_Height() / 2) - 1;
	float top = floorf((tab.top + tab.bottom - size) / 2);
	return BRect(tab.right - size - 6, top, tab.right - 6, top + size);
}


BRect
TabBar::_PlusFrame() const
{
	BRect last = _TabFrame(fLabels.size());
	float size = _Height() - 8;
	return BRect(last.left + 2, 5, last.left + 2 + size, 5 + size);
}


void
TabBar::Draw(BRect updateRect)
{
	rgb_color base = ViewColor();
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color dark = tint_color(base, B_DARKEN_3_TINT);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);

	SetHighColor(dark);
	StrokeLine(Bounds().LeftBottom(), Bounds().RightBottom());

	font_height fh;
	GetFontHeight(&fh);
	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		BRect tab = _TabFrame(i);
		bool selected = i == fSelected;
		SetHighColor(selected ? panel : tint_color(base, B_DARKEN_1_TINT));
		FillRect(tab);
		SetHighColor(dark);
		StrokeLine(tab.LeftBottom(), tab.LeftTop());
		StrokeLine(tab.LeftTop(), tab.RightTop());
		StrokeLine(tab.RightTop(), tab.RightBottom());
		if (selected) {
			SetHighColor(ui_color(B_NAVIGATION_BASE_COLOR));
			FillRect(BRect(tab.left + 1, tab.top + 1, tab.right - 1,
				tab.top + 2));
			SetHighColor(panel);
			StrokeLine(BPoint(tab.left + 1, tab.bottom),
				BPoint(tab.right - 1, tab.bottom));
		}

		BRect close = _CloseFrame(i);
		BString label = fLabels[i];
		TruncateString(&label, B_TRUNCATE_MIDDLE,
			close.left - tab.left - 14);
		SetHighColor(text);
		SetLowColor(selected ? panel : tint_color(base, B_DARKEN_1_TINT));
		DrawString(label, BPoint(tab.left + 8,
			floorf((tab.top + tab.bottom + fh.ascent - fh.descent) / 2) + 1));

		// the close cross
		if (i == fHoverClose) {
			SetHighColor(tint_color(LowColor(), B_DARKEN_2_TINT));
			FillRoundRect(close.InsetByCopy(-2, -2), 2, 2);
		}
		SetHighColor(tint_color(text, B_LIGHTEN_1_TINT));
		SetPenSize(1.5);
		BRect cross = close.InsetByCopy(2, 2);
		StrokeLine(cross.LeftTop(), cross.RightBottom());
		StrokeLine(cross.LeftBottom(), cross.RightTop());
		SetPenSize(1);
	}

	BRect plus = _PlusFrame();
	SetHighColor(tint_color(text, B_LIGHTEN_1_TINT));
	float cx = floorf((plus.left + plus.right) / 2);
	float cy = floorf((plus.top + plus.bottom) / 2);
	float arm = floorf(plus.Width() / 3);
	SetPenSize(2);
	StrokeLine(BPoint(cx - arm, cy), BPoint(cx + arm, cy));
	StrokeLine(BPoint(cx, cy - arm), BPoint(cx, cy + arm));
	SetPenSize(1);
}


void
TabBar::MouseDown(BPoint where)
{
	int32 buttons = 0;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", &buttons);

	if (_PlusFrame().Contains(where)) {
		Window()->PostMessage(kMsgOpenPanel);
		return;
	}
	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		if (!_TabFrame(i).Contains(where))
			continue;
		if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0
			|| _CloseFrame(i).InsetByCopy(-3, -3).Contains(where)) {
			fPressedClose = i;
			SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
			return;
		}
		BMessage message(kMsgTabSelected);
		message.AddInt32("index", i);
		Window()->PostMessage(&message);
		return;
	}
}


void
TabBar::MouseUp(BPoint where)
{
	if (fPressedClose >= 0 && _TabFrame(fPressedClose).Contains(where)) {
		BMessage message(kMsgCloseTab);
		message.AddInt32("index", fPressedClose);
		Window()->PostMessage(&message);
	}
	fPressedClose = -1;
}


void
TabBar::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	int32 hover = -1;
	if (transit != B_EXITED_VIEW) {
		for (int32 i = 0; i < (int32)fLabels.size(); i++) {
			if (_CloseFrame(i).InsetByCopy(-3, -3).Contains(where))
				hover = i;
		}
	}
	if (hover != fHoverClose) {
		fHoverClose = hover;
		Invalidate();
	}
}


void
TabBar::AddTab(const char* label)
{
	fLabels.push_back(label);
	Invalidate();
}


void
TabBar::RemoveTab(int32 index)
{
	if (index < 0 || index >= (int32)fLabels.size())
		return;
	fLabels.erase(fLabels.begin() + index);
	if (fSelected >= (int32)fLabels.size())
		fSelected = fLabels.size() - 1;
	fHoverClose = -1;
	Invalidate();
}


void
TabBar::SetLabel(int32 index, const char* label)
{
	if (index < 0 || index >= (int32)fLabels.size()
		|| fLabels[index] == label)
		return;
	fLabels[index] = label;
	Invalidate();
}


void
TabBar::Select(int32 index)
{
	fSelected = index;
	Invalidate();
}
