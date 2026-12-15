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
#include <Control.h>
#include <ControlLook.h>
#include <Font.h>
#include <GridLayout.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuField.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <RadioButton.h>
#include <Slider.h>
#include <StringView.h>
#include <TextControl.h>

#include <algorithm>
#include <math.h>

#include "Constants.h"
#include "Engine.h"
#include "PageRange.h"
#include "Settings.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Dialogs"


static const uint32 kMsgRangeToggled = 'RgTg';
static const uint32 kMsgOk = 'DgOk';
static const uint32 kMsgOcrPagesChanged = 'OcPg';
static const uint32 kMsgOcrLanguageToggled = 'OcLg';
static const uint32 kMsgOcrDetectToggled = 'OcDt';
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


// #pragma mark - SegmentedControl


// A row of joined buttons of which one is chosen (the OCR dialog's Pages
// and Subset), drawn by the control look. Value() is the chosen segment;
// a click or the left and right arrow keys choose and Invoke().
class SegmentedControl : public BControl {
public:
								SegmentedControl(const char* name,
									BMessage* message);

			void				AddSegment(const char* label);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				KeyDown(const char* bytes, int32 numBytes);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();

private:
			float				_SegmentWidth(int32 index) const;
			BRect				_SegmentFrame(int32 index) const;
			void				_Choose(int32 index);

			std::vector<BString> fLabels;
};


SegmentedControl::SegmentedControl(const char* name, BMessage* message)
	:
	BControl(name, NULL, message, B_WILL_DRAW | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE)
{
}


void
SegmentedControl::AddSegment(const char* label)
{
	fLabels.push_back(label);
	InvalidateLayout();
	Invalidate();
}


float
SegmentedControl::_SegmentWidth(int32 index) const
{
	return ceilf(StringWidth(fLabels[index].String())
		+ 2 * be_control_look->DefaultLabelSpacing() + 4);
}


BRect
SegmentedControl::_SegmentFrame(int32 index) const
{
	float left = 0;
	for (int32 i = 0; i < index; i++)
		left += _SegmentWidth(i);
	BRect frame = Bounds();
	frame.left = left;
	frame.right = left + _SegmentWidth(index) - 1;
	return frame;
}


void
SegmentedControl::Draw(BRect updateRect)
{
	const float kRadius = 3;
	rgb_color base = ui_color(B_CONTROL_BACKGROUND_COLOR);
	rgb_color background = ViewColor();
	int32 count = fLabels.size();
	for (int32 i = 0; i < count; i++) {
		uint32 flags = 0;
		if (!IsEnabled())
			flags |= BControlLook::B_DISABLED;
		if (i == Value()) {
			flags |= BControlLook::B_ACTIVATED;
			if (IsFocus() && Window()->IsActive())
				flags |= BControlLook::B_FOCUSED;
		}
		// the next segment's left edge is the line between two
		uint32 borders = i == count - 1 ? BControlLook::B_ALL_BORDERS
			: BControlLook::B_LEFT_BORDER | BControlLook::B_TOP_BORDER
				| BControlLook::B_BOTTOM_BORDER;
		float left = i == 0 ? kRadius : 0;
		float right = i == count - 1 ? kRadius : 0;
		BRect rect = _SegmentFrame(i);
		be_control_look->DrawButtonFrame(this, rect, updateRect, left, right,
			left, right, base, background, flags, borders);
		be_control_look->DrawButtonBackground(this, rect, updateRect, left,
			right, left, right, base, flags, borders);
		be_control_look->DrawLabel(this, fLabels[i].String(), rect,
			updateRect, base, flags,
			BAlignment(B_ALIGN_CENTER, B_ALIGN_MIDDLE));
	}
}


void
SegmentedControl::_Choose(int32 index)
{
	if (!IsEnabled() || index < 0 || index >= (int32)fLabels.size()
		|| index == Value())
		return;
	SetValue(index);
	Invoke();
}


void
SegmentedControl::MouseDown(BPoint where)
{
	for (int32 i = 0; i < (int32)fLabels.size(); i++) {
		if (_SegmentFrame(i).Contains(where))
			_Choose(i);
	}
}


void
SegmentedControl::KeyDown(const char* bytes, int32 numBytes)
{
	switch (bytes[0]) {
		case B_LEFT_ARROW:
			_Choose(Value() - 1);
			break;
		case B_RIGHT_ARROW:
			_Choose(Value() + 1);
			break;
		default:
			BControl::KeyDown(bytes, numBytes);
	}
}


BSize
SegmentedControl::PreferredSize()
{
	float width = 0;
	for (int32 i = 0; i < (int32)fLabels.size(); i++)
		width += _SegmentWidth(i);
	font_height height;
	GetFontHeight(&height);
	// as high as a button
	float spacing = be_control_look->DefaultLabelSpacing();
	return BSize(width - 1,
		ceilf(height.ascent + height.descent + spacing + 6) - 1);
}


BSize
SegmentedControl::MinSize()
{
	return PreferredSize();
}


BSize
SegmentedControl::MaxSize()
{
	return PreferredSize();
}


// #pragma mark - InfoButton


// A small "i" in a circle next to an option; pointing at it (or clicking
// it) shows a sentence about the option.
class InfoButton : public BView {
public:
								InfoButton(const char* tip);

	virtual	void				AttachedToWindow();
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
};


InfoButton::InfoButton(const char* tip)
	:
	BView("info", B_WILL_DRAW)
{
	SetToolTip(tip);
	SetExplicitAlignment(BAlignment(B_ALIGN_LEFT, B_ALIGN_MIDDLE));
}


void
InfoButton::AttachedToWindow()
{
	AdoptParentColors();
}


void
InfoButton::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	float size = bounds.Width() + 1;
	rgb_color circle = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	SetHighColor(circle);
	FillEllipse(bounds);
	SetHighColor(circle.IsLight() ? make_color(0, 0, 0)
		: make_color(255, 255, 255));
	float stem = std::max(1.0f, roundf(size / 7));
	float center = bounds.left + size / 2;
	float dot = std::max(1.0f, size / 12);
	FillEllipse(BPoint(center, bounds.top + size * 0.27f), dot, dot);
	FillRect(BRect(center - stem / 2, bounds.top + size * 0.42f,
		center + stem / 2, bounds.top + size * 0.78f));
}


void
InfoButton::MouseDown(BPoint where)
{
	ShowToolTip(ToolTip());
}


BSize
InfoButton::PreferredSize()
{
	float size = ceilf(be_plain_font->Size() * 1.15f);
	return BSize(size - 1, size - 1);
}


BSize
InfoButton::MinSize()
{
	return PreferredSize();
}


BSize
InfoButton::MaxSize()
{
	return PreferredSize();
}


// #pragma mark - DescribedMenuItem


// A menu item with a grey description under its label, wrapped to a few
// lines (the OCR dialog's output types). The menu field shows the label.
class DescribedMenuItem : public BMenuItem {
public:
								DescribedMenuItem(const char* label,
									const char* description,
									BMessage* message);

protected:
	virtual	void				GetContentSize(float* _width,
									float* _height);
	virtual	void				DrawContent();

private:
			BString				fDescription;
			std::vector<BString> fLines;
};


DescribedMenuItem::DescribedMenuItem(const char* label,
	const char* description, BMessage* message)
	:
	BMenuItem(label, message),
	fDescription(description)
{
}


void
DescribedMenuItem::GetContentSize(float* _width, float* _height)
{
	BFont font;
	Menu()->GetFont(&font);
	BFont bold(font);
	bold.SetFace(B_BOLD_FACE);
	float width = std::max(bold.StringWidth(Label()),
		ceilf(font.Size() * 16));

	// wrap the description at width, word by word
	fLines.clear();
	BString line;
	BString rest = fDescription;
	while (!rest.IsEmpty()) {
		int32 space = rest.FindFirst(' ');
		BString word;
		if (space < 0) {
			word = rest;
			rest = "";
		} else {
			rest.CopyInto(word, 0, space);
			rest.Remove(0, space + 1);
		}
		BString longer = line;
		if (!longer.IsEmpty())
			longer << " ";
		longer << word;
		if (!line.IsEmpty() && font.StringWidth(longer.String()) > width) {
			fLines.push_back(line);
			line = word;
		} else
			line = longer;
	}
	if (!line.IsEmpty())
		fLines.push_back(line);

	font_height height;
	font.GetHeight(&height);
	float lineHeight = ceilf(height.ascent + height.descent + height.leading);
	*_width = width;
	*_height = lineHeight * (fLines.size() + 1) + 2;
}


void
DescribedMenuItem::DrawContent()
{
	BMenu* menu = Menu();
	BPoint where = ContentLocation();
	BFont font;
	menu->GetFont(&font);
	font_height height;
	font.GetHeight(&height);
	float lineHeight = ceilf(height.ascent + height.descent + height.leading);

	// BMenuItem::Draw() has set the colours for the item's state
	rgb_color text = menu->HighColor();
	menu->SetDrawingMode(B_OP_OVER);
	BFont bold(font);
	bold.SetFace(B_BOLD_FACE);
	menu->SetFont(&bold, B_FONT_FACE);
	menu->DrawString(Label(), where + BPoint(0, ceilf(height.ascent)));
	menu->SetFont(&font, B_FONT_FACE);
	menu->SetHighColor(mix_color(text, menu->LowColor(), 100));
	for (size_t i = 0; i < fLines.size(); i++) {
		menu->DrawString(fLines[i].String(), where
			+ BPoint(0, ceilf(height.ascent) + lineHeight * (i + 1) + 2));
	}
	menu->SetHighColor(text);
}


// #pragma mark - OcrDialog


// a check box with an info button after it
static BGroupView*
WithInfo(BView* control, const char* tip)
{
	BGroupView* row = new BGroupView(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING);
	BLayoutBuilder::Group<>(row)
		.Add(control)
		.Add(new InfoButton(tip))
		.AddGlue();
	return row;
}


static BStringView*
GridLabel(const char* label)
{
	BStringView* view = new BStringView(NULL, label);
	view->SetAlignment(B_ALIGN_RIGHT);
	view->SetExplicitAlignment(BAlignment(B_ALIGN_RIGHT, B_ALIGN_MIDDLE));
	return view;
}


// A grid in a box, labels in column 0, all boxes' first columns equally
// wide so that their controls line up
static BGridLayout*
BoxGrid(BBox* box, float labelWidth)
{
	BGridLayout* grid;
	BLayoutBuilder::Grid<>(box, B_USE_SMALL_SPACING, B_USE_SMALL_SPACING)
		.GetLayout(&grid)
		.SetInsets(B_USE_DEFAULT_SPACING, B_USE_BIG_SPACING,
			B_USE_DEFAULT_SPACING, B_USE_DEFAULT_SPACING);
	grid->SetMinColumnWidth(0, labelWidth);
	grid->SetColumnWeight(1, 1);
	return grid;
}


// The menu field's label in column 0, its menu (fixed width) and
// optionally an info button in column 1
static void
AddMenuRow(BGridLayout* grid, int32 row, BMenuField* field,
	const char* tip = NULL)
{
	field->SetAlignment(B_ALIGN_RIGHT);
	BLayoutItem* menu = field->CreateMenuBarLayoutItem();
	float width = ceilf(be_plain_font->Size() * 16);
	menu->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	menu->SetExplicitMaxSize(BSize(width, B_SIZE_UNSET));
	BGroupLayout* group;
	BLayoutBuilder::Grid<>(grid)
		.Add(field->CreateLabelLayoutItem(), 0, row)
		.AddGroup(B_HORIZONTAL, B_USE_HALF_ITEM_SPACING, 1, row)
			.GetLayout(&group)
			.Add(menu);
	if (tip != NULL)
		group->AddView(new InfoButton(tip));
	BLayoutBuilder::Group<>(group).AddGlue();
}


OcrDialog::OcrDialog(BWindow* parent, int32 currentPage, int32 pageCount,
	BMessenger target, const char* range)
	:
	BWindow(BRect(0, 0, 400, 500), B_TRANSLATE("Recognise text (OCR)"),
		B_TITLED_WINDOW_LOOK, B_MODAL_SUBSET_WINDOW_FEEL, B_NOT_ZOOMABLE
			| B_NOT_RESIZABLE | B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
	fTarget(target),
	fCurrentPage(currentPage),
	fPageCount(pageCount)
{
	Settings& settings = Settings::Get();
	settings.Lock();
	BString chosen = settings.OcrLanguages;
	int32 dpi = settings.OcrDpi;
	bool skip = settings.OcrSkipPagesWithText;
	bool detectSkew = settings.OcrDetectSkew;
	bool detectRotation = settings.OcrDetectRotation;
	bool ignoreText = settings.OcrIgnoreExistingText;
	bool ignoreComments = settings.OcrIgnoreComments;
	bool ignoreFormFields = settings.OcrIgnoreFormFields;
	int32 output = settings.OcrOutput;
	bool fixPage = settings.OcrFixPage;
	bool newDocument = settings.OcrNewDocument;
	settings.Unlock();

	const char* labels[] = {
		B_TRANSLATE("Pages:"), B_TRANSLATE("Subset:"),
		B_TRANSLATE("Languages:"), B_TRANSLATE("Accuracy:"),
		B_TRANSLATE("Type:")
	};
	float labelWidth = 0;
	for (const char* label : labels)
		labelWidth = std::max(labelWidth, be_plain_font->StringWidth(label));
	labelWidth = ceilf(labelWidth);

	// page range
	fRangeBox = new BBox("page range");
	fPages = new SegmentedControl("pages", new BMessage(kMsgOcrPagesChanged));
	fPages->AddSegment(B_TRANSLATE("All"));
	BString current;
	current.SetToFormat(B_TRANSLATE("Current: %d"), (int)currentPage + 1);
	fPages->AddSegment(current);
	fPages->AddSegment(B_TRANSLATE("Custom"));
	fRange = new BTextControl("range", NULL, "", NULL);
	// the example goes on the buttons: on Hokku a tooltip on a text field
	// takes the focus from it
	fPages->SetToolTip(B_TRANSLATE("Custom: type the pages, for example "
		"1-3, 7, 10-"));
	fRange->SetExplicitMinSize(BSize(be_plain_font->Size() * 8,
		B_SIZE_UNSET));
	if (range != NULL && range[0] != '\0') {
		fPages->SetValue(pp::kPagesCustom);
		fRange->SetText(range);
	} else
		fRange->SetEnabled(false);
	fRange->SetModificationMessage(new BMessage(kMsgOcrPagesChanged));
	fSubset = new SegmentedControl("subset",
		new BMessage(kMsgOcrPagesChanged));
	fSubset->AddSegment(B_TRANSLATE("All"));
	fSubset->AddSegment(B_TRANSLATE("Odd"));
	fSubset->AddSegment(B_TRANSLATE("Even"));
	fSkipText = new BCheckBox("skip",
		B_TRANSLATE("Skip pages that already contain text"), NULL);
	fSkipText->SetValue(skip);

	BGridLayout* grid = BoxGrid(fRangeBox, labelWidth);
	BLayoutBuilder::Grid<>(grid)
		.Add(GridLabel(B_TRANSLATE("Pages:")), 0, 0)
		.AddGroup(B_HORIZONTAL, B_USE_SMALL_SPACING, 1, 0)
			.Add(fPages)
			.Add(fRange)
			.AddGlue()
		.End()
		.Add(GridLabel(B_TRANSLATE("Subset:")), 0, 1)
		.AddGroup(B_HORIZONTAL, 0, 1, 1)
			.Add(fSubset)
			.AddGlue()
		.End()
		.Add(fSkipText, 1, 2);

	// recognition
	BBox* recognition = new BBox("recognition");
	recognition->SetLabel(B_TRANSLATE("Recognition"));

	pp::Status status = pp::OcrAvailable()
		? pp::AvailableOcrLanguages(pp::DefaultTessdataDir(), &fCodes)
		: pp::Status(pp::kStatusOcrUnavailable);
	if (status.Ok() && fCodes.empty())
		status = pp::Status(pp::kStatusLanguageMissing);
	fUsable = status.Ok();

	// several languages can be ticked; the menu stays a menu field so that
	// the dialog keeps its shape
	// shortcut: the menu closes after each language ticked; a list in a
	// pop-up window when people recognise many languages at once
	BPopUpMenu* languageMenu = new BPopUpMenu("languages", false, false);
	BString chosenList = BString("+") << chosen << "+";
	for (size_t i = 0; i < fCodes.size(); i++) {
		BString name = pp::OcrLanguageName(fCodes[i]).c_str();
		if (name != fCodes[i].c_str())
			name << " (" << fCodes[i].c_str() << ")";
		BMessage* message = new BMessage(kMsgOcrLanguageToggled);
		message->AddInt32("index", i);
		BMenuItem* item = new BMenuItem(name, message);
		BString code = BString("+") << fCodes[i].c_str() << "+";
		item->SetMarked(chosenList.FindFirst(code) >= 0);
		languageMenu->AddItem(item);
	}
	if (languageMenu->FindMarked() == NULL && languageMenu->CountItems() > 0)
		languageMenu->ItemAt(0)->SetMarked(true);
	fLanguages = new BMenuField("languages", B_TRANSLATE("Languages:"),
		languageMenu);
	fLanguages->SetEnabled(fUsable);

	BPopUpMenu* accuracyMenu = new BPopUpMenu("accuracy");
	const struct { const char* label; int32 dpi; } kAccuracies[] = {
		{B_TRANSLATE("Automatic"), 0},
		{B_TRANSLATE("Fast (200 dpi)"), 200},
		{B_TRANSLATE("Normal (300 dpi)"), 300},
		{B_TRANSLATE("Best (400 dpi)"), 400},
	};
	for (const auto& accuracy : kAccuracies) {
		BMessage* message = new BMessage('accu');
		message->AddInt32("dpi", accuracy.dpi);
		BMenuItem* item = new BMenuItem(accuracy.label, message);
		item->SetMarked(accuracy.dpi == dpi);
		accuracyMenu->AddItem(item);
	}
	if (accuracyMenu->FindMarked() == NULL)
		accuracyMenu->ItemAt(0)->SetMarked(true);
	fAccuracy = new BMenuField("accuracy", B_TRANSLATE("Accuracy:"),
		accuracyMenu);
	fAccuracy->SetToolTip(B_TRANSLATE("Automatic reads a scan at the "
		"resolution it was scanned at; a higher one is slower but finds "
		"small print better."));

	fDetectSkew = new BCheckBox("detect skew",
		B_TRANSLATE("Detect skew of page content"),
		new BMessage(kMsgOcrDetectToggled));
	fDetectSkew->SetValue(detectSkew);
	fDetectRotation = new BCheckBox("detect rotation",
		B_TRANSLATE("Detect incorrect page rotation"),
		new BMessage(kMsgOcrDetectToggled));
	fDetectRotation->SetValue(detectRotation);
	fIgnoreText = new BCheckBox("ignore text",
		B_TRANSLATE("Ignore existing text on page"), NULL);
	fIgnoreText->SetValue(ignoreText);
	fIgnoreComments = new BCheckBox("ignore comments",
		B_TRANSLATE("Ignore comments on page"), NULL);
	fIgnoreComments->SetValue(ignoreComments);
	fIgnoreFormFields = new BCheckBox("ignore form fields",
		B_TRANSLATE("Ignore form fields on page"), NULL);
	fIgnoreFormFields->SetValue(ignoreFormFields);

	grid = BoxGrid(recognition, labelWidth);
	AddMenuRow(grid, 0, fLanguages);
	AddMenuRow(grid, 1, fAccuracy);
	BLayoutBuilder::Grid<>(grid)
		.Add(WithInfo(fDetectSkew, B_TRANSLATE("Finds pages that were "
			"scanned at a slight slant and reads them as if level.")), 1, 2)
		.Add(WithInfo(fDetectRotation, B_TRANSLATE("Finds pages that lie "
			"sideways or upside down and reads them the right way up.")),
			1, 3)
		.Add(WithInfo(fIgnoreText, B_TRANSLATE("Reads only the picture of "
			"the page, not words the page already has as real text.")), 1, 4)
		.Add(WithInfo(fIgnoreComments, B_TRANSLATE("Leaves notes, "
			"highlights and other comments in the PDF out of what is "
			"read.")), 1, 5)
		.Add(WithInfo(fIgnoreFormFields, B_TRANSLATE("Leaves what is "
			"filled in the PDF's form fields out of what is read.")), 1, 6);

	// output
	BBox* outputBox = new BBox("output");
	outputBox->SetLabel(B_TRANSLATE("Output"));
	BPopUpMenu* outputMenu = new BPopUpMenu("type");
	const struct { const char* label; const char* description; int32 type; }
		kOutputs[] = {
		{B_TRANSLATE("Searchable image"), B_TRANSLATE("The page looks as "
			"before. Invisible text laid over it lets you search, select "
			"and copy its words."), pp::kOcrSearchableImage},
		{B_TRANSLATE("Editable text and images"), B_TRANSLATE("The words "
			"read become real, visible text in place of the scanned words. "
			"Pictures stay as they are."), pp::kOcrEditableText},
		{B_TRANSLATE("Fine page content"), B_TRANSLATE("The page is made "
			"anew from the text read and the pictures cut from the scan, on "
			"clean white. Tidies up scanned pages."), pp::kOcrFinePageContent},
	};
	for (const auto& type : kOutputs) {
		BMessage* message = new BMessage('outp');
		message->AddInt32("output", type.type);
		BMenuItem* item = new DescribedMenuItem(type.label, type.description,
			message);
		item->SetMarked(type.type == output);
		outputMenu->AddItem(item);
	}
	if (outputMenu->FindMarked() == NULL)
		outputMenu->ItemAt(0)->SetMarked(true);
	fOutput = new BMenuField("type", B_TRANSLATE("Type:"), outputMenu);

	fFixPage = new BCheckBox("fix page",
		B_TRANSLATE("Fix content skew and incorrect page rotation"), NULL);
	fFixPage->SetValue(fixPage);
	fNewDocument = new BCheckBox("new document",
		B_TRANSLATE("Create a new document"), NULL);
	fNewDocument->SetValue(newDocument);

	grid = BoxGrid(outputBox, labelWidth);
	AddMenuRow(grid, 0, fOutput, B_TRANSLATE("What becomes of each page: "
		"open the menu to see what every type does."));
	BLayoutBuilder::Grid<>(grid)
		.Add(WithInfo(fFixPage, B_TRANSLATE("Also levels and turns the page "
			"itself, not only the text read from it.")), 1, 1)
		.Add(WithInfo(fNewDocument, B_TRANSLATE("Puts the recognised pages "
			"in a new journal in its own tab and leaves this one as it "
			"is.")), 1, 2);

	BStringView* note = NULL;
	if (!fUsable)
		note = new BStringView("note", status.Message().c_str());

	BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
		new BMessage(B_QUIT_REQUESTED));
	fRecognise = new BButton("recognise", B_TRANSLATE("Recognise"),
		new BMessage(kMsgOk));

	BGroupLayout* layout;
	BLayoutBuilder::Group<>(this, B_VERTICAL)
		.SetInsets(B_USE_WINDOW_SPACING)
		.GetLayout(&layout)
		.Add(fRangeBox)
		.Add(recognition)
		.Add(outputBox)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(cancel)
			.Add(fRecognise)
		.End();
	if (note != NULL)
		layout->AddView(0, note);

	_UpdatePages();
	_UpdateLanguages();
	fFixPage->SetEnabled(detectSkew || detectRotation);
	fRecognise->MakeDefault(true);
	AddToSubset(parent);
	CenterIn(parent->Frame());
}


status_t
OcrDialog::_SelectedPages(std::vector<int>* _pages)
{
	pp::Status status = pp::SelectPages((pp::PageChoice)fPages->Value(),
		fCurrentPage, fRange->Text(), (pp::PageSubset)fSubset->Value(),
		fPageCount, _pages);
	return status.Ok() ? B_OK : B_BAD_VALUE;
}


void
OcrDialog::_UpdatePages()
{
	bool custom = fPages->Value() == pp::kPagesCustom;
	if (fRange->IsEnabled() != custom) {
		fRange->SetEnabled(custom);
		if (custom)
			fRange->MakeFocus(true);
	}
	std::vector<int> pages;
	status_t status = _SelectedPages(&pages);
	BString label;
	label.SetToFormat(B_TRANSLATE("Page range: %d of %d pages selected"),
		(int)pages.size(), (int)fPageCount);
	fRangeBox->SetLabel(label.String());
	// a wrong list keeps the button: Recognise says what is wrong with it
	fRecognise->SetEnabled(fUsable && (status != B_OK || !pages.empty()));
}


void
OcrDialog::_UpdateLanguages()
{
	BString names;
	BMenu* menu = fLanguages->Menu();
	for (int32 i = 0; i < menu->CountItems(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (!item->IsMarked())
			continue;
		if (!names.IsEmpty())
			names << ", ";
		names << pp::OcrLanguageName(fCodes[i]).c_str();
	}
	if (menu->Superitem() != NULL)
		menu->Superitem()->SetLabel(names.IsEmpty() ? "-" : names.String());
}


void
OcrDialog::_Run()
{
	std::vector<int> pages;
	pp::Status status = pp::SelectPages((pp::PageChoice)fPages->Value(),
		fCurrentPage, fRange->Text(), (pp::PageSubset)fSubset->Value(),
		fPageCount, &pages);
	if (!status.Ok()) {
		BAlert* alert = new BAlert(B_TRANSLATE("Page range"),
			status.Message().c_str(), B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->Go(NULL);
		fRange->MakeFocus(true);
		return;
	}
	if (pages.empty())
		return;

	BMessage run(kMsgRunOcr);
	for (int page : pages)
		run.AddInt32("pages", page);
	BString languages;
	BMenu* menu = fLanguages->Menu();
	for (int32 i = 0; i < (int32)fCodes.size(); i++) {
		BMenuItem* item = menu->ItemAt(i);
		if (item == NULL || !item->IsMarked())
			continue;
		run.AddString("language", fCodes[i].c_str());
		if (!languages.IsEmpty())
			languages << "+";
		languages << fCodes[i].c_str();
	}
	BMenuItem* accuracy = fAccuracy->Menu()->FindMarked();
	int32 dpi = accuracy != NULL ? accuracy->Message()->GetInt32("dpi", 0)
		: 0;
	BMenuItem* type = fOutput->Menu()->FindMarked();
	int32 output = type != NULL ? type->Message()->GetInt32("output",
		pp::kOcrSearchableImage) : pp::kOcrSearchableImage;
	bool skip = fSkipText->Value() == B_CONTROL_ON;
	bool detectSkew = fDetectSkew->Value() == B_CONTROL_ON;
	bool detectRotation = fDetectRotation->Value() == B_CONTROL_ON;
	bool fixPage = fFixPage->Value() == B_CONTROL_ON;
	bool ignoreText = fIgnoreText->Value() == B_CONTROL_ON;
	bool ignoreComments = fIgnoreComments->Value() == B_CONTROL_ON;
	bool ignoreFormFields = fIgnoreFormFields->Value() == B_CONTROL_ON;
	bool newDocument = fNewDocument->Value() == B_CONTROL_ON;

	run.AddInt32("dpi", dpi);
	run.AddBool("skip text", skip);
	run.AddBool("detect skew", detectSkew);
	run.AddBool("detect rotation", detectRotation);
	run.AddBool("fix page", fixPage && (detectSkew || detectRotation));
	run.AddBool("ignore text", ignoreText);
	run.AddBool("ignore comments", ignoreComments);
	run.AddBool("ignore form fields", ignoreFormFields);
	run.AddInt32("output", output);
	run.AddBool("new document", newDocument);

	Settings& settings = Settings::Get();
	settings.Lock();
	settings.OcrLanguages = languages;
	settings.OcrDpi = dpi;
	settings.OcrSkipPagesWithText = skip;
	settings.OcrDetectSkew = detectSkew;
	settings.OcrDetectRotation = detectRotation;
	settings.OcrIgnoreExistingText = ignoreText;
	settings.OcrIgnoreComments = ignoreComments;
	settings.OcrIgnoreFormFields = ignoreFormFields;
	settings.OcrOutput = output;
	settings.OcrFixPage = fixPage;
	settings.OcrNewDocument = newDocument;
	settings.Unlock();

	fTarget.SendMessage(&run);
	Quit();
}


void
OcrDialog::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOcrPagesChanged:
			_UpdatePages();
			break;
		case kMsgOcrLanguageToggled:
		{
			BMenu* menu = fLanguages->Menu();
			BMenuItem* item = menu->ItemAt(message->GetInt32("index", -1));
			if (item == NULL)
				break;
			// at least one stays ticked
			int32 marked = 0;
			for (int32 i = 0; i < menu->CountItems(); i++)
				marked += menu->ItemAt(i)->IsMarked() ? 1 : 0;
			if (!item->IsMarked() || marked > 1)
				item->SetMarked(!item->IsMarked());
			_UpdateLanguages();
			break;
		}
		case kMsgOcrDetectToggled:
			fFixPage->SetEnabled(fDetectSkew->Value() == B_CONTROL_ON
				|| fDetectRotation->Value() == B_CONTROL_ON);
			break;
		case kMsgOk:
			_Run();
			break;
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
