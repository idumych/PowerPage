/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_LAYERS_VIEW_H
#define POWERPAGE_LAYERS_VIEW_H

// The sidebar's Layers tab, laid out after Xournal++'s (clean-room: from
// its user guide and screenshots, no Xournal++ code read).

#include <GroupView.h>
#include <Messenger.h>
#include <String.h>

#include "Journal.h"


class BListView;
class ToolBar;


// The current page's layers, top first, each with a check box for its
// visibility; the selected one is where new elements go. Buttons below add
// a layer above, delete, rename and merge down. Sends kMsgSelectLayer,
// kMsgLayerVisibility, kMsgAddLayerAbove, kMsgDeleteLayer, kMsgRenameLayer
// and kMsgMergeLayerDown to the target.
class LayersView : public BGroupView {
public:
								LayersView();

	virtual	void				AttachedToWindow();

			void				SetTarget(BMessenger target);
			void				SetLayers(const pp::JournalPage& page,
									int32 current);

	// "Layer 2" for a layer without a name
	static	BString				LayerName(const pp::JournalPage& page,
									int32 layer);

private:
			BListView*			fList;
			ToolBar*			fButtons;
			BMessenger			fTarget;
};


#endif	// POWERPAGE_LAYERS_VIEW_H
