/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "LayersView.h"

#include <Button.h>
#include <Catalog.h>
#include <ControlLook.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <ScrollView.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "LayersView"


namespace {


class LayerItem : public BListItem {
public:
	LayerItem(int32 layer, const char* name, bool visible)
		:
		fLayer(layer),
		fName(name),
		fVisible(visible)
	{
	}

	int32 Layer() const { return fLayer; }
	bool IsVisible() const { return fVisible; }

	static BRect CheckBoxFrame(BRect frame)
	{
		float size = be_control_look->DefaultLabelSpacing() * 3;
		float top = floorf(frame.top + (frame.Height() - size) / 2);
		return BRect(frame.left + 4, top, frame.left + 4 + size, top + size);
	}

	virtual void DrawItem(BView* owner, BRect frame, bool complete)
	{
		rgb_color background = ui_color(IsSelected()
			? B_LIST_SELECTED_BACKGROUND_COLOR : B_LIST_BACKGROUND_COLOR);
		owner->SetHighColor(background);
		owner->SetLowColor(background);
		owner->FillRect(frame);

		BRect box = CheckBoxFrame(frame);
		be_control_look->DrawCheckBox(owner, box, frame,
			ui_color(B_CONTROL_BACKGROUND_COLOR),
			fVisible ? (uint32)BControlLook::B_ACTIVATED : 0u);

		font_height fh;
		owner->GetFontHeight(&fh);
		owner->SetHighColor(ui_color(IsSelected()
			? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR));
		owner->DrawString(fName, BPoint(box.right
			+ be_control_look->DefaultLabelSpacing(),
			floorf(frame.top + (frame.Height() + fh.ascent - fh.descent) / 2)));
	}

	virtual void Update(BView* owner, const BFont* font)
	{
		BListItem::Update(owner, font);
		SetHeight(std::max(Height(),
			be_control_look->DefaultLabelSpacing() * 3 + 6));
	}

private:
	int32 fLayer;
	BString fName;
	bool fVisible;
};


class LayerList : public BListView {
public:
	LayerList()
		:
		BListView("layers")
	{
	}

	void SetLayerTarget(BMessenger target)
	{
		fTarget = target;
	}

	virtual void MouseDown(BPoint where)
	{
		int32 index = IndexOf(where);
		LayerItem* item = dynamic_cast<LayerItem*>(ItemAt(index));
		if (item != NULL && LayerItem::CheckBoxFrame(ItemFrame(index))
				.InsetByCopy(-2, -2).Contains(where)) {
			BMessage message(kMsgLayerVisibility);
			message.AddInt32("layer", item->Layer());
			message.AddBool("visible", !item->IsVisible());
			fTarget.SendMessage(&message);
			return;
		}
		BListView::MouseDown(where);
	}

	virtual void SelectionChanged()
	{
		LayerItem* item = dynamic_cast<LayerItem*>(
			ItemAt(CurrentSelection()));
		if (item == NULL || fUpdating)
			return;
		BMessage message(kMsgSelectLayer);
		message.AddInt32("layer", item->Layer());
		fTarget.SendMessage(&message);
	}

	bool fUpdating = false;

private:
	BMessenger fTarget;
};


}	// namespace


LayersView::LayersView()
	:
	BGroupView(B_VERTICAL, 0)
{
	fList = new LayerList();
	fList->SetInvocationMessage(new BMessage(kMsgRenameLayer));
	BScrollView* scroll = new BScrollView("layer scroll", fList, 0, false,
		true, B_NO_BORDER);
	scroll->SetExplicitMinSize(BSize(60, 60));

	fButtons = new ToolBar();
	fButtons->AddButton("layer-new", NULL,
		B_TRANSLATE("Add layer above"), kMsgAddLayerAbove);
	fButtons->AddButton("layer-delete", NULL, B_TRANSLATE("Delete layer"),
		kMsgDeleteLayer);
	fButtons->AddButton("layer-rename", NULL, B_TRANSLATE("Rename layer"),
		kMsgRenameLayer);
	fButtons->AddButton("layer-merge", NULL, B_TRANSLATE("Merge layer down"),
		kMsgMergeLayerDown);
	fButtons->AddGlue();

	BLayoutBuilder::Group<>(this)
		.Add(scroll)
		.Add(fButtons);
}


void
LayersView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	SetTarget(fTarget);
}


void
LayersView::SetTarget(BMessenger target)
{
	fTarget = target;
	static_cast<LayerList*>(fList)->SetLayerTarget(target);
	fList->SetTarget(target);
	for (int32 i = 0; BView* child = fButtons->ChildAt(i); i++) {
		if (BButton* button = dynamic_cast<BButton*>(child))
			button->SetTarget(target);
	}
}


void
LayersView::SetLayers(const pp::JournalPage& page, int32 current)
{
	LayerList* list = static_cast<LayerList*>(fList);
	list->fUpdating = true;
	fList->MakeEmpty();
	int32 count = page.layers.size();
	for (int32 i = count - 1; i >= 0; i--) {
		fList->AddItem(new LayerItem(i, LayerName(page, i),
			page.layers[i].visible));
	}
	current = std::max((int32)0, std::min(current, count - 1));
	fList->Select(count - 1 - current);
	list->fUpdating = false;

	BButton* button = fButtons->Button("layer-delete");
	if (button != NULL)
		button->SetEnabled(count > 1);
	button = fButtons->Button("layer-merge");
	if (button != NULL)
		button->SetEnabled(current > 0);
}


/*static*/ BString
LayersView::LayerName(const pp::JournalPage& page, int32 layer)
{
	if (layer >= 0 && layer < (int32)page.layers.size()
		&& !page.layers[layer].name.empty())
		return page.layers[layer].name.c_str();
	BString name;
	name.SetToFormat(B_TRANSLATE("Layer %d"), (int)layer + 1);
	return name;
}
