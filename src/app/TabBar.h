/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_TAB_BAR_H
#define POWERPAGE_TAB_BAR_H

#include <String.h>
#include <View.h>

#include <vector>


// Document tabs: one per open document, each with a close button, and a
// "+" that opens another. Sends kMsgTabSelected ("index"), kMsgCloseTab
// ("index") and kMsgOpenPanel to the window.
class TabBar : public BView {
public:
								TabBar();

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

			void				AddTab(const char* label);
			void				RemoveTab(int32 index);
			void				SetLabel(int32 index, const char* label);
			void				Select(int32 index);
			int32				Selected() const { return fSelected; }
			int32				CountTabs() const { return fLabels.size(); }

private:
			float				_Height() const;
			BRect				_TabFrame(int32 index) const;
			BRect				_CloseFrame(int32 index) const;
			BRect				_PlusFrame() const;

			std::vector<BString> fLabels;
			int32				fSelected;
			int32				fHoverClose;
			int32				fPressedClose;
};


#endif	// POWERPAGE_TAB_BAR_H
