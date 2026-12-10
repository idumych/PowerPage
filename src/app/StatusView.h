/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_STATUS_VIEW_H
#define POWERPAGE_STATUS_VIEW_H

#include <GroupView.h>


class BMenuField;
class BPopUpMenu;
class BStringView;
class BTextControl;
class ToolBar;


// The bar under the pages: page navigation ("3 / 12"), a message or the
// document's text state, and the zoom.
class StatusView : public BGroupView {
public:
								StatusView();

	virtual	void				AttachedToWindow();

			void				SetPage(int32 page, int32 count);
			void				SetZoom(float zoom, int32 mode);
			void				SetText(const char* text);
			void				SetDocumentState(const char* state);
			void				SetHasDocument(bool hasDocument);

private:
			ToolBar*			fNavigation;
			BTextControl*		fPage;
			BStringView*		fCount;
			BStringView*		fText;
			BStringView*		fState;
			ToolBar*			fNext;
			ToolBar*			fZoomButtons;
			ToolBar*			fZoomIn;
			BMenuField*			fZoomField;
			BPopUpMenu*			fZoomMenu;
};


#endif	// POWERPAGE_STATUS_VIEW_H
