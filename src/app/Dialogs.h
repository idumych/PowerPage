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
class BColorControl;
class BMenuField;
class BRadioButton;
class BSlider;
class BStringView;
class BTextControl;
class SegmentedControl;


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


// Journal > Rotate pages…, Auto straighten pages…, Auto rotate pages…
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


// Journal > Recognise text (OCR)… (the layout of PDF-XChange's "OCR pages
// (enhanced)"). Sends kMsgRunOcr: "pages" (journal pages, 0-based, the
// subset applied), "language" (codes), "dpi" (0 = automatic), "skip text",
// "detect skew", "detect rotation", "fix page", "ignore text",
// "ignore comments", "ignore form fields" (bool), "output"
// (pp::OcrOutput), "new document" (bool).
class OcrDialog : public BWindow {
public:
	// range: pages to start with, e.g. "2, 5" (NULL: all pages)
								OcrDialog(BWindow* parent, int32 currentPage,
									int32 pageCount, BMessenger target,
									const char* range = NULL);

	virtual	void				MessageReceived(BMessage* message);

private:
			status_t			_SelectedPages(std::vector<int>* _pages);
			void				_UpdatePages();
			void				_UpdateLanguages();
			void				_Run();

			BMessenger			fTarget;
			int32				fCurrentPage;
			int32				fPageCount;
			bool				fUsable;		// OCR and a language installed

			BBox*				fRangeBox;
			SegmentedControl*	fPages;
			BTextControl*		fRange;
			SegmentedControl*	fSubset;
			BCheckBox*			fSkipText;

			BMenuField*			fLanguages;
			BMenuField*			fAccuracy;
			BCheckBox*			fDetectSkew;
			BCheckBox*			fDetectRotation;
			BCheckBox*			fIgnoreText;
			BCheckBox*			fIgnoreComments;
			BCheckBox*			fIgnoreFormFields;

			BMenuField*			fOutput;
			BCheckBox*			fFixPage;
			BCheckBox*			fNewDocument;

			BButton*			fRecognise;
			std::vector<std::string> fCodes;
};


// Journal > Paper format…: a standard size or width and height in
// millimetres. Sends kMsgPaperFormatChosen ("width", "height" in points).
class PaperFormatDialog : public BWindow {
public:
								PaperFormatDialog(BWindow* parent,
									float width, float height,
									BMessenger target);

	virtual	void				MessageReceived(BMessage* message);

private:
			void				_SetSize(float width, float height);

			BMessenger			fTarget;
			BMenuField*			fFormat;
			BTextControl*		fWidth;
			BTextControl*		fHeight;
};


// A colour picker (Journal > Paper colour…, the toolbar's custom colour).
// Sends what with "color" (uint32, 0xAARRGGBB, opaque).
class ColorDialog : public BWindow {
public:
								ColorDialog(BWindow* parent,
									const char* title, uint32 color,
									BMessenger target, uint32 what);

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			uint32				fWhat;
			BColorControl*		fColor;
			BView*				fSample;
};


// One line of text (Journal > Rename layer…). Sends what with "text".
class TextDialog : public BWindow {
public:
								TextDialog(BWindow* parent,
									const char* title, const char* label,
									const char* text, const char* action,
									BMessenger target, uint32 what);

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			uint32				fWhat;
			BTextControl*		fText;
};


// Tools > Text font…: a font family and a size. Sends kMsgFontChosen
// ("family", "size").
class FontDialog : public BWindow {
public:
								FontDialog(BWindow* parent,
									const char* family, float size,
									BMessenger target);

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			BMenuField*			fFamily;
			BTextControl*		fSize;
};


// Pen options > Fill opacity…: how opaque a filled shape's inside is.
// Sends kMsgFillOpacityChosen ("alpha" int32, 0-255).
class OpacityDialog : public BWindow {
public:
								OpacityDialog(BWindow* parent, int32 alpha,
									BMessenger target);

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			BSlider*			fSlider;
};


#endif	// POWERPAGE_DIALOGS_H
