/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_STATUS_VIEW_H
#define POWERPAGE_STATUS_VIEW_H

#include <GroupView.h>
#include <String.h>

#include <vector>


class BMenuField;
class BPopUpMenu;
class BSlider;
class BStringView;
class BTextControl;
class ToolBar;


// The bar under the pages, laid out as Xournal++'s: "Page [n] of m", the
// current layer, a message, then zoom to fit, zoom out, a zoom slider with
// the percentage, and zoom in.
class StatusView : public BGroupView {
public:
								StatusView();

	virtual	void				AttachedToWindow();

			void				SetPage(int32 page, int32 count);
	// names bottom to top; current is an index into them
			void				SetLayers(const std::vector<BString>& names,
									int32 current);
			void				SetZoom(float zoom, int32 mode);
			void				SetText(const char* text);
			void				SetHasDocument(bool hasDocument);

	// The slider's position as a zoom factor, and back (logarithmic, so
	// that 50 %, 100 % and 200 % are evenly spaced)
	static	float				SliderZoom(int32 value);
	static	int32				SliderValue(float zoom);

private:
			BTextControl*		fPage;
			BStringView*		fCount;
			BPopUpMenu*			fLayerMenu;
			BMenuField*			fLayerField;
			BStringView*		fText;
			ToolBar*			fZoomButtons;
			BSlider*			fZoomSlider;
			BStringView*		fZoomValue;
			ToolBar*			fZoomIn;
};


#endif	// POWERPAGE_STATUS_VIEW_H
