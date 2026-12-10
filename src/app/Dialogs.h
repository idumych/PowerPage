/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_DIALOGS_H
#define POWERPAGE_DIALOGS_H

#include <Messenger.h>
#include <Window.h>

#include <string>
#include <vector>


class BBox;
class BButton;
class BCheckBox;
class BListView;
class BMenuField;
class BRadioButton;
class BStringView;
class BTextControl;


// "Page range" box shared by the dialogs: all pages, the current page, or
// a list typed as "1-3, 7".
class PageRangeBox {
public:
								PageRangeBox(int32 currentPage,
									int32 pageCount,
									const char* range = NULL);

			BBox*				Box() const { return fBox; }
	// The pages chosen (0-based), or false with an alert if the typed list
	// is wrong.
			bool				GetPages(std::vector<int>* _pages,
									BWindow* window);
			void				Toggled();

private:
			BBox*				fBox;
			BRadioButton*		fAll;
			BRadioButton*		fCurrent;
			BRadioButton*		fCustom;
			BTextControl*		fRange;
			int32				fCurrentPage;
			int32				fPageCount;
};


// Document > Rotate pages…, Auto straighten pages…, Auto rotate pages…
class PagesDialog : public BWindow {
public:
	enum mode {
		kRotate,
		kStraighten,
		kAutoRotate
	};
								PagesDialog(BWindow* parent, mode mode,
									int32 currentPage, int32 pageCount,
									BMessenger target);
	virtual						~PagesDialog();

	virtual	void				MessageReceived(BMessage* message);

private:
			mode				fMode;
			BMessenger			fTarget;
			PageRangeBox*		fRange;
			BMenuField*			fDirection;
			BCheckBox*			fSkew;
			BCheckBox*			fOrientation;
			BCheckBox*			fOnlyScans;
};


// Document > OCR pages…
class OcrDialog : public BWindow {
public:
	// range: pages to start with, e.g. "2, 5" (NULL: all pages)
								OcrDialog(BWindow* parent, int32 currentPage,
									int32 pageCount, BMessenger target,
									const char* range = NULL);
	virtual						~OcrDialog();

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			PageRangeBox*		fRange;
			BListView*			fLanguages;
			BMenuField*			fQuality;
			BCheckBox*			fStraighten;
			BCheckBox*			fSkipText;
			BButton*			fRecognise;
			std::vector<std::string> fCodes;
};


#endif	// POWERPAGE_DIALOGS_H
