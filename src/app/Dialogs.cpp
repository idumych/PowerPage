/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "Dialogs.h"

#include <Alert.h>
#include <Box.h>
#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <ColorControl.h>
#include <Font.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <ListView.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <ScrollView.h>
#include <Slider.h>
#include <StringView.h>
#include <TextControl.h>

#include "Constants.h"
#include "Engine.h"
#include "PageRange.h"
#include "Settings.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Dialogs"


static const uint32 kMsgRangeToggled = 'RgTg';
static const uint32 kMsgOk = 'DgOk';
static const uint32 kMsgLanguagesChanged = 'LgCh';
static const uint32 kMsgFormatChosen = 'FmCh';
static const uint32 kMsgColorChanged = 'ClCh';

static const float kPointsPerMillimetre = 72 / 25.4f;


// Cancel and the action button, right-aligned; the action is the default.
static BGroupLayout*
ButtonRow(const char* action)
{
	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* ok = new BButton("ok", action, new BMessage(kMsgOk));
	BGroupLayout* row;
	BLayoutBuilder::Group<>(B_HORIZONTAL)
		.GetLayout(&row)
		.AddGlue()
		.Add(cancel)
		.Add(ok);
	return row;
}


static BWindow*
DialogWindow(BWindow* window, BWindow* parent)
{
	if (BButton* ok = dynamic_cast<BButton*>(window->FindView("ok")))
		ok->MakeDefault(true);
	window->AddToSubset(parent);
	window->CenterIn(parent->Frame());
	return window;
}


// #pragma mark - PageRangeBox


PageRangeBox::PageRangeBox(int32 currentPage, int32 pageCount,
	const char* range)
	:
	fCurrentPage(currentPage),
	fPageCount(pageCount)
{
	fBox = new BBox("page range");
	BString label;
	label.SetToFormat(B_TRANSLATE("Page range: %d pages"), (int)pageCount);
	fBox->SetLabel(label.String());

	fAll = new BRadioButton("all", B_TRANSLATE("All pages"),
		new BMessage(kMsgRangeToggled));
	label.SetToFormat(B_TRANSLATE("Current page (%d)"), (int)currentPage + 1);
	fCurrent = new BRadioButton("current", label.String(),
		new BMessage(kMsgRangeToggled));
	fCustom = new BRadioButton("custom", B_TRANSLATE("Pages:"),
		new BMessage(kMsgRangeToggled));
	fRange = new BTextControl("range", NULL, "", NULL);
	fRange->SetToolTip(B_TRANSLATE("For example 1-3, 7, 10-"));
	if (range != NULL && range[0] != '\0') {
		fCustom->SetValue(B_CONTROL_ON);
		fRange->SetText(range);
	} else {
		fAll->SetValue(B_CONTROL_ON);
		fRange->SetEnabled(false);
	}

	BLayoutBuilder::Group<>(fBox, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_BIG_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING)
		.Add(fAll)
		.Add(fCurrent)
		.AddGroup(B_HORIZONTAL)
			.Add(fCustom)
			.Add(fRange)
		.End();
}


void
PageRangeBox::Toggled()
{
	fRange->SetEnabled(fCustom->Value() == B_CONTROL_ON);
	if (fRange->IsEnabled())
		fRange->MakeFocus(true);
}


bool
PageRangeBox::GetPages(std::vector<int>* _pages, BWindow* window)
{
	_pages->clear();
	if (fCurrent->Value() == B_CONTROL_ON) {
		_pages->push_back(fCurrentPage);
		return true;
	}
	std::string text = fCustom->Value() == B_CONTROL_ON ? fRange->Text() : "";
	pp::Status status = pp::ParsePageRange(text, fPageCount, _pages);
	if (!status.Ok()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Page range"),
			status.Message().c_str(), B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->Go(NULL);
		fRange->MakeFocus(true);
		return false;
	}
	return true;
}


// #pragma mark - PagesDialog


PagesDialog::PagesDialog(BWindow* parent, mode mode, int32 currentPage,
	int32 pageCount, BMessenger target)
	:
	BWindow(BRect(0, 0, 300, 200), "", B_TITLED_WINDOW_LOOK,
		B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fMode(mode),
	fTarget(target),
	fDirection(NULL),
	fSkew(NULL),
	fOrientation(NULL),
	fOnlyScans(NULL)
{
	fRange = new PageRangeBox(currentPage, pageCount);
	const char* action;
	// a view, not a bare layout: views added to a layout without an owner
	// view never become children
	BGroupView* optionsView = new BGroupView(B_VERTICAL, B_USE_SMALL_SPACING);
	BGroupLayout* options = optionsView->GroupLayout();

	if (mode == kRotate) {
		SetTitle(B_TRANSLATE("Rotate pages"));
		action = B_TRANSLATE("Rotate");
		BPopUpMenu* menu = new BPopUpMenu("direction");
		BMessage* message = new BMessage('dirc');
		message->AddInt32("delta", 90);
		menu->AddItem(new BMenuItem(B_TRANSLATE("Clockwise 90°"), message));
		message = new BMessage('dirc');
		message->AddInt32("delta", 270);
		menu->AddItem(new BMenuItem(B_TRANSLATE("Counterclockwise 90°"),
			message));
		message = new BMessage('dirc');
		message->AddInt32("delta", 180);
		menu->AddItem(new BMenuItem(B_TRANSLATE("180°"), message));
		menu->ItemAt(0)->SetMarked(true);
		fDirection = new BMenuField("direction", B_TRANSLATE("Direction:"),
			menu);
		options->AddView(fDirection);
	} else {
		bool straighten = mode == kStraighten;
		SetTitle(straighten ? B_TRANSLATE("Auto straighten pages")
			: B_TRANSLATE("Auto rotate pages"));
		action = straighten ? B_TRANSLATE("Straighten")
			: B_TRANSLATE("Rotate");
		fSkew = new BCheckBox("skew",
			B_TRANSLATE("Level crooked pages (deskew)"), NULL);
		fOrientation = new BCheckBox("orientation",
			B_TRANSLATE("Turn pages the right way up"), NULL);
		fOnlyScans = new BCheckBox("only scans",
			B_TRANSLATE("Only scanned pages"), NULL);
		fSkew->SetValue(straighten);
		fOrientation->SetValue(B_CONTROL_ON);
		fOnlyScans->SetValue(B_CONTROL_ON);
		if (!pp::OcrAvailable()) {
			// orientation detection is Tesseract's
			fOrientation->SetValue(B_CONTROL_OFF);
			fOrientation->SetEnabled(false);
			fOrientation->SetToolTip(B_TRANSLATE("Needs text recognition, "
				"which this build of PowerPage doesn't have."));
		}
		options->AddView(fSkew);
		options->AddView(fOrientation);
		options->AddView(fOnlyScans);
	}

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	BButton* ok = new BButton("ok", action, new BMessage(kMsgOk));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(optionsView)
		.Add(fRange->Box())
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(ok)
		.End();
	ok->MakeDefault(true);
	AddToSubset(parent);
	CenterIn(parent->Frame());
}


PagesDialog::~PagesDialog()
{
	delete fRange;
}


void
PagesDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRangeToggled:
			fRange->Toggled();
			break;
		case kMsgOk:
		{
			std::vector<int> pages;
			if (!fRange->GetPages(&pages, this))
				break;
			BMessage run(fMode == kRotate ? kMsgRunRotate : kMsgRunStraighten);
			for (int page : pages)
				run.AddInt32("pages", page);
			if (fMode == kRotate) {
				BMenuItem* item = fDirection->Menu()->FindMarked();
				run.AddInt32("delta", item != NULL
					? item->Message()->GetInt32("delta", 90) : 90);
			} else {
				run.AddBool("skew", fSkew->Value() == B_CONTROL_ON);
				run.AddBool("orientation",
					fOrientation->Value() == B_CONTROL_ON);
				run.AddBool("only scans", fOnlyScans->Value() == B_CONTROL_ON);
			}
			fTarget.SendMessage(&run);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - OcrDialog


OcrDialog::OcrDialog(BWindow* parent, int32 currentPage, int32 pageCount,
	BMessenger target, const char* range)
	:
	BWindow(BRect(0, 0, 360, 400), B_TRANSLATE("Recognise text (OCR)"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	Settings& settings = Settings::Get();
	settings.Lock();
	BString chosen = settings.OcrLanguages;
	int32 dpi = settings.OcrDpi;
	bool straighten = settings.OcrStraightenFirst;
	bool skip = settings.OcrSkipPagesWithText;
	settings.Unlock();

	fRange = new PageRangeBox(currentPage, pageCount, range);

	// recognition
	BBox* recognition = new BBox("recognition");
	recognition->SetLabel(B_TRANSLATE("Recognition"));
	fLanguages = new BListView("languages", B_MULTIPLE_SELECTION_LIST);
	BScrollView* languageScroll = new BScrollView("language scroll",
		fLanguages, 0, false, true);
	languageScroll->SetExplicitMinSize(BSize(220, be_plain_font->Size() * 6));

	BStringView* note = NULL;
	pp::Status status = pp::OcrAvailable()
		? pp::AvailableOcrLanguages(pp::DefaultTessdataDir(), &fCodes)
		: pp::Status(pp::kStatusOcrUnavailable);
	if (status.Ok() && fCodes.empty())
		status = pp::Status(pp::kStatusLanguageMissing);
	BString chosenList = BString("+") << chosen << "+";
	for (size_t i = 0; i < fCodes.size(); i++) {
		BString name = pp::OcrLanguageName(fCodes[i]).c_str();
		if (name != fCodes[i].c_str())
			name << " (" << fCodes[i].c_str() << ")";
		fLanguages->AddItem(new BStringItem(name));
		BString code = BString("+") << fCodes[i].c_str() << "+";
		if (chosenList.FindFirst(code) >= 0)
			fLanguages->Select(i, true);
	}
	if (fLanguages->CurrentSelection() < 0 && !fCodes.empty())
		fLanguages->Select(0);
	if (!status.Ok())
		note = new BStringView("note", status.Message().c_str());

	BPopUpMenu* qualityMenu = new BPopUpMenu("quality");
	const struct { const char* label; int32 dpi; } kQualities[] = {
		{B_TRANSLATE("Fast (200 dpi)"), 200},
		{B_TRANSLATE("Normal (300 dpi)"), 300},
		{B_TRANSLATE("Best (400 dpi)"), 400},
	};
	for (const auto& quality : kQualities) {
		BMessage* message = new BMessage('qual');
		message->AddInt32("dpi", quality.dpi);
		BMenuItem* item = new BMenuItem(quality.label, message);
		item->SetMarked(quality.dpi == dpi);
		qualityMenu->AddItem(item);
	}
	if (qualityMenu->FindMarked() == NULL)
		qualityMenu->ItemAt(1)->SetMarked(true);
	fQuality = new BMenuField("quality", B_TRANSLATE("Accuracy:"), qualityMenu);

	fStraighten = new BCheckBox("straighten",
		B_TRANSLATE("Straighten and rotate pages first"), NULL);
	fStraighten->SetValue(straighten);
	fSkipText = new BCheckBox("skip",
		B_TRANSLATE("Skip pages that already have text"), NULL);
	fSkipText->SetValue(skip);

	BLayoutBuilder::Group<>(recognition, B_VERTICAL, B_USE_SMALL_SPACING)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_BIG_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING)
		.Add(new BStringView("languages label", B_TRANSLATE("Languages:")))
		.Add(languageScroll)
		.Add(fQuality)
		.Add(fStraighten)
		.Add(fSkipText);

	// the output is always a searchable image (the page as it looks, with
	// invisible text over it); text only isn't supported yet
	BStringView* output = new BStringView("output",
		B_TRANSLATE("Adds invisible text over the pages."));

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fRecognise = new BButton("recognise", B_TRANSLATE("Recognise"),
		new BMessage(kMsgOk));
	fRecognise->SetEnabled(status.Ok());

	BGroupLayout* layout;
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.GetLayout(&layout)
		.Add(fRange->Box())
		.Add(recognition)
		.Add(output)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(fRecognise)
		.End();
	if (note != NULL)
		layout->AddView(0, note);
	fRecognise->MakeDefault(true);
	AddToSubset(parent);
	CenterIn(parent->Frame());
}


OcrDialog::~OcrDialog()
{
	delete fRange;
}


void
OcrDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRangeToggled:
			fRange->Toggled();
			break;
		case kMsgOk:
		{
			std::vector<int> pages;
			if (!fRange->GetPages(&pages, this))
				break;
			BMessage run(kMsgRunOcr);
			for (int page : pages)
				run.AddInt32("pages", page);
			BString languages;
			for (int32 i = 0; i < (int32)fCodes.size(); i++) {
				if (!fLanguages->IsItemSelected(i))
					continue;
				run.AddString("language", fCodes[i].c_str());
				if (!languages.IsEmpty())
					languages << "+";
				languages << fCodes[i].c_str();
			}
			if (languages.IsEmpty()) {
				BAlert* alert = new BAlert(B_TRANSLATE("Recognise text (OCR)"),
					B_TRANSLATE("Choose at least one language."),
					B_TRANSLATE("OK"));
				alert->Go(NULL);
				break;
			}
			BMenuItem* quality = fQuality->Menu()->FindMarked();
			int32 dpi = quality != NULL
				? quality->Message()->GetInt32("dpi", 300) : 300;
			run.AddInt32("dpi", dpi);
			run.AddBool("straighten", fStraighten->Value() == B_CONTROL_ON);
			run.AddBool("skip text", fSkipText->Value() == B_CONTROL_ON);
			run.AddInt32("output", pp::kOcrSearchableImage);

			Settings& settings = Settings::Get();
			settings.Lock();
			settings.OcrLanguages = languages;
			settings.OcrDpi = dpi;
			settings.OcrStraightenFirst = fStraighten->Value() == B_CONTROL_ON;
			settings.OcrSkipPagesWithText = fSkipText->Value() == B_CONTROL_ON;
			settings.Unlock();

			fTarget.SendMessage(&run);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - PaperFormatDialog


namespace {

struct PaperSize {
	const char*	name;
	float		width;		// points
	float		height;
};

// Portrait; Landscape swaps them
const PaperSize kPaperSizes[] = {
	{"A3", 841.88976f, 1190.5512f},
	{"A4", 595.27559f, 841.88976f},
	{"A5", 419.52756f, 595.27559f},
	{"US Letter", 612, 792},
	{"US Legal", 612, 1008},
};

}	// namespace


PaperFormatDialog::PaperFormatDialog(BWindow* parent, float width,
	float height, BMessenger target)
	:
	BWindow(BRect(0, 0, 300, 200), B_TRANSLATE("Paper format"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	BPopUpMenu* menu = new BPopUpMenu(B_TRANSLATE("Custom"));
	for (int32 i = 0; i < (int32)B_COUNT_OF(kPaperSizes); i++) {
		for (int32 landscape = 0; landscape < 2; landscape++) {
			BString label = kPaperSizes[i].name;
			label << (landscape ? B_TRANSLATE(", landscape")
				: B_TRANSLATE(", portrait"));
			BMessage* message = new BMessage(kMsgFormatChosen);
			message->AddFloat("width", landscape ? kPaperSizes[i].height
				: kPaperSizes[i].width);
			message->AddFloat("height", landscape ? kPaperSizes[i].width
				: kPaperSizes[i].height);
			menu->AddItem(new BMenuItem(label, message));
		}
	}
	fFormat = new BMenuField("format", B_TRANSLATE("Format:"), menu);
	fWidth = new BTextControl("width", B_TRANSLATE("Width (mm):"), "",
		NULL);
	fHeight = new BTextControl("height", B_TRANSLATE("Height (mm):"), "",
		NULL);
	for (BTextControl* control : {fWidth, fHeight}) {
		for (uint32 c = 0; c < 256; c++) {
			if ((c < '0' || c > '9') && c != '.' && c != ',')
				control->TextView()->DisallowChar(c);
		}
	}
	_SetSize(width, height);

	BGridLayout* grid;
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid()
			.GetLayout(&grid)
			.AddMenuField(fFormat, 0, 0)
			.AddTextControl(fWidth, 0, 1)
			.AddTextControl(fHeight, 0, 2)
		.End()
		.Add(ButtonRow(B_TRANSLATE("Apply")));
	DialogWindow(this, parent);
}


void
PaperFormatDialog::_SetSize(float width, float height)
{
	BString text;
	text.SetToFormat("%.1f", width / kPointsPerMillimetre);
	fWidth->SetText(text);
	text.SetToFormat("%.1f", height / kPointsPerMillimetre);
	fHeight->SetText(text);
	BMenu* menu = fFormat->Menu();
	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		item->SetMarked(fabsf(item->Message()->GetFloat("width", 0) - width)
				< 1
			&& fabsf(item->Message()->GetFloat("height", 0) - height) < 1);
	}
}


void
PaperFormatDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFormatChosen:
			_SetSize(message->GetFloat("width", 595),
				message->GetFloat("height", 842));
			break;
		case kMsgOk:
		{
			BString width = fWidth->Text();
			BString height = fHeight->Text();
			width.ReplaceAll(',', '.');
			height.ReplaceAll(',', '.');
			float w = atof(width) * kPointsPerMillimetre;
			float h = atof(height) * kPointsPerMillimetre;
			// 1 cm to 2 m: more is a typing mistake
			if (w < 28 || h < 28 || w > 5670 || h > 5670) {
				BAlert* alert = new BAlert(Title(), B_TRANSLATE("Type a width "
					"and height between 10 and 2000 mm."), B_TRANSLATE("OK"),
					NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
				break;
			}
			BMessage chosen(kMsgPaperFormatChosen);
			chosen.AddFloat("width", w);
			chosen.AddFloat("height", h);
			fTarget.SendMessage(&chosen);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - ColorDialog


ColorDialog::ColorDialog(BWindow* parent, const char* title, uint32 color,
	BMessenger target, uint32 what)
	:
	BWindow(BRect(0, 0, 300, 200), title, B_TITLED_WINDOW_LOOK,
		B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE | B_NOT_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fWhat(what)
{
	fColor = new BColorControl(B_ORIGIN, B_CELLS_32x8, 7, "color",
		new BMessage(kMsgColorChanged));
	fColor->SetValue(make_color((color >> 16) & 0xff, (color >> 8) & 0xff,
		color & 0xff));
	fSample = new BView("sample", B_WILL_DRAW);
	fSample->SetExplicitSize(BSize(48, 48));
	fSample->SetViewColor(fColor->ValueAsColor());

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGroup(B_HORIZONTAL)
			.Add(fColor)
			.Add(fSample)
		.End()
		.Add(ButtonRow(B_TRANSLATE("OK")));
	DialogWindow(this, parent);
}


void
ColorDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgColorChanged:
			fSample->SetViewColor(fColor->ValueAsColor());
			fSample->Invalidate();
			break;
		case kMsgOk:
		{
			rgb_color color = fColor->ValueAsColor();
			BMessage chosen(fWhat);
			chosen.AddUInt32("color", 0xff000000u | ((uint32)color.red << 16)
				| ((uint32)color.green << 8) | color.blue);
			fTarget.SendMessage(&chosen);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - TextDialog


TextDialog::TextDialog(BWindow* parent, const char* title, const char* label,
	const char* text, const char* action, BMessenger target, uint32 what)
	:
	BWindow(BRect(0, 0, 300, 100), title, B_TITLED_WINDOW_LOOK,
		B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE | B_NOT_V_RESIZABLE
			| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fWhat(what)
{
	fText = new BTextControl("text", label, text, NULL);
	fText->SetExplicitMinSize(BSize(fText->StringWidth("m") * 24,
		B_SIZE_UNSET));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fText)
		.Add(ButtonRow(action));
	fText->MakeFocus(true);
	fText->TextView()->SelectAll();
	DialogWindow(this, parent);
}


void
TextDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOk:
		{
			BMessage chosen(fWhat);
			chosen.AddString("text", fText->Text());
			fTarget.SendMessage(&chosen);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - FontDialog


FontDialog::FontDialog(BWindow* parent, const char* family, float size,
	BMessenger target)
	:
	BWindow(BRect(0, 0, 300, 100), B_TRANSLATE("Text font"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	// the journal stores a family name, as .xopp does; "Sans" is
	// Xournal++'s default, which the system's own sans serif stands for
	BPopUpMenu* menu = new BPopUpMenu("family");
	int32 count = count_font_families();
	bool found = false;
	for (int32 i = 0; i < count; i++) {
		font_family name;
		uint32 flags;
		if (get_font_family(i, &name, &flags) != B_OK)
			continue;
		BMenuItem* item = new BMenuItem(name, NULL);
		if (strcmp(name, family) == 0) {
			item->SetMarked(true);
			found = true;
		}
		menu->AddItem(item);
	}
	if (!found) {
		BMenuItem* item = new BMenuItem(family, NULL);
		item->SetMarked(true);
		menu->AddItem(item, 0);
	}
	fFamily = new BMenuField("family", B_TRANSLATE("Font:"), menu);
	BString text;
	text.SetToFormat("%g", size);
	fSize = new BTextControl("size", B_TRANSLATE("Size:"), text, NULL);
	for (uint32 c = 0; c < 256; c++) {
		if ((c < '0' || c > '9') && c != '.')
			fSize->TextView()->DisallowChar(c);
	}

	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.AddGrid()
			.AddMenuField(fFamily, 0, 0)
			.AddTextControl(fSize, 0, 1)
		.End()
		.Add(ButtonRow(B_TRANSLATE("OK")));
	DialogWindow(this, parent);
}


void
FontDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOk:
		{
			float size = atof(fSize->Text());
			if (size < 2 || size > 400) {
				BAlert* alert = new BAlert(Title(), B_TRANSLATE("Type a size "
					"between 2 and 400 points."), B_TRANSLATE("OK"), NULL,
					NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
				alert->Go(NULL);
				break;
			}
			BMenuItem* item = fFamily->Menu()->FindMarked();
			BMessage chosen(kMsgFontChosen);
			chosen.AddString("family", item != NULL ? item->Label() : "Sans");
			chosen.AddFloat("size", size);
			fTarget.SendMessage(&chosen);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - OpacityDialog


OpacityDialog::OpacityDialog(BWindow* parent, int32 alpha, BMessenger target)
	:
	BWindow(BRect(0, 0, 300, 100), B_TRANSLATE("Fill opacity"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE
			| B_NOT_V_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS
			| B_CLOSE_ON_ESCAPE),
	fTarget(target)
{
	fSlider = new BSlider("opacity", B_TRANSLATE("Opacity of the fill:"),
		NULL, 1, 255, B_HORIZONTAL);
	fSlider->SetLimitLabels(B_TRANSLATE("Clear"), B_TRANSLATE("Opaque"));
	fSlider->SetHashMarks(B_HASH_MARKS_BOTTOM);
	fSlider->SetHashMarkCount(5);
	fSlider->SetValue(alpha);
	fSlider->SetExplicitMinSize(BSize(240, B_SIZE_UNSET));
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.Add(fSlider)
		.Add(ButtonRow(B_TRANSLATE("OK")));
	DialogWindow(this, parent);
}


void
OpacityDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOk:
		{
			BMessage chosen(kMsgFillOpacityChosen);
			chosen.AddInt32("alpha", fSlider->Value());
			fTarget.SendMessage(&chosen);
			Quit();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}
