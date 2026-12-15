/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Menus, toolbars and tools follow Xournal++ 1.3's (clean room: from its
// user guide, file format, screenshots and running it as a black box; no
// Xournal++ code read), with Haiku's conventions for wording and shortcuts
// (docs/ui.md lists every difference).

#include "MainWindow.h"

#include <Alert.h>
#include <Application.h>
#include <Bitmap.h>
#include <Button.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <File.h>
#include <FilePanel.h>
#include <GroupView.h>
#include <LayoutBuilder.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Mime.h>
#include <Node.h>
#include <NodeInfo.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <RecentItems.h>
#include <Roster.h>
#include <Screen.h>
#include <SeparatorView.h>
#include <StringView.h>
#include <TextControl.h>
#include <TextView.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"
#include "Dialogs.h"
#include "DocumentView.h"
#include "Engine.h"
#include "FindBar.h"
#include "Icons.h"
#include "LayersView.h"
#include "Settings.h"
#include "StatusView.h"
#include "TabBar.h"
#include "ToolBar.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MainWindow"


static const char* kWebsite = "https://github.com/idumych/PowerPage";
static const uint32 kMsgWebsite = 'Webs';

// Thickness steps in points. The pen's are Xournal's documented presets;
// the highlighter's and eraser's middle one is Xournal++'s default (8.5).
static const float kPenWidths[kWidthLevels]
	= {0.42f, 0.85f, 1.41f, 2.26f, 5.67f};
static const float kHighlighterWidths[kWidthLevels]
	= {2.83f, 5.67f, 8.50f, 12.75f, 19.84f};
static const float kEraserWidths[kWidthLevels]
	= {2.83f, 5.67f, 8.50f, 12.75f, 19.84f};

// Xournal++'s default palette (black first, white last)
static const struct {
	uint32		color;
	const char*	name;
} kPalette[] = {
	{0xff000000, B_TRANSLATE_MARK("Black")},
	{0xff008000, B_TRANSLATE_MARK("Green")},
	{0xff00c0ff, B_TRANSLATE_MARK("Light blue")},
	{0xff00ff00, B_TRANSLATE_MARK("Light green")},
	{0xff3333cc, B_TRANSLATE_MARK("Blue")},
	{0xff808080, B_TRANSLATE_MARK("Grey")},
	{0xffff0000, B_TRANSLATE_MARK("Red")},
	{0xffff00ff, B_TRANSLATE_MARK("Magenta")},
	{0xffff8000, B_TRANSLATE_MARK("Orange")},
	{0xffffff00, B_TRANSLATE_MARK("Yellow")},
	{0xffffffff, B_TRANSLATE_MARK("White")},
};
static const int32 kCustomColor = B_COUNT_OF(kPalette);

// Journal > Paper background, with the .xopp style and config of each
static const struct {
	const char*		label;
	pp::PaperStyle	style;
	const char*		config;
} kPaperStyles[] = {
	{B_TRANSLATE_MARK("Plain"), pp::kPaperPlain, ""},
	{B_TRANSLATE_MARK("Ruled"), pp::kPaperRuled, ""},
	{B_TRANSLATE_MARK("Ruled with vertical line"), pp::kPaperLined, ""},
	{B_TRANSLATE_MARK("Ruled with vertical line on the right"),
		pp::kPaperLined, "m1=-72"},
	{B_TRANSLATE_MARK("Staves"), pp::kPaperStaves, ""},
	{B_TRANSLATE_MARK("Graph"), pp::kPaperGraph, ""},
	{B_TRANSLATE_MARK("Dotted"), pp::kPaperDotted, ""},
	{B_TRANSLATE_MARK("Isometric dotted"), pp::kPaperIsoDotted, ""},
	{B_TRANSLATE_MARK("Isometric graph"), pp::kPaperIsoGraph, ""},
	{B_TRANSLATE_MARK("Graph with border"), pp::kPaperGraph, "m1=40,rm=1"},
	{B_TRANSLATE_MARK("Graph with border (bold every 5th line)"),
		pp::kPaperGraph, "m1=20,rm=1,bli=5,blw=1"},
};


// Leaf name of a ref: entry_ref::name is a full path on Cosmoe.
static BString
LeafName(const entry_ref& ref)
{
	BPath path(&ref);
	return path.InitCheck() == B_OK ? BString(path.Leaf()) : BString(ref.name);
}


static BString
FileType(const entry_ref& ref)
{
	BNode node(&ref);
	char type[B_MIME_TYPE_LENGTH] = "";
	BNodeInfo info(&node);
	if (info.InitCheck() != B_OK || info.GetType(type) != B_OK)
		return "";
	return type;
}


static bool
IsJournal(const entry_ref& ref)
{
	BString type = FileType(ref);
	BString name = LeafName(ref);
	return type == kXoppType || type == kXojType || name.IEndsWith(".xopp")
		|| name.IEndsWith(".xoj");
}


static bool
IsPdf(const entry_ref& ref)
{
	if (FileType(ref) == "application/pdf" || LeafName(ref).IEndsWith(".pdf"))
		return true;
	// no type and no extension: look at the first bytes
	BFile file(&ref, B_READ_ONLY);
	char magic[5] = "";
	return file.Read(magic, 5) == 5 && memcmp(magic, "%PDF-", 5) == 0;
}


static bool
IsImage(const entry_ref& ref)
{
	if (FileType(ref).StartsWith("image/"))
		return true;
	BString name = LeafName(ref);
	for (const char* extension : {".png", ".jpg", ".jpeg", ".tif", ".tiff",
			".bmp", ".gif", ".pnm", ".jp2"}) {
		if (name.IEndsWith(extension))
			return true;
	}
	return false;
}


static bool
HasElements(const pp::JournalPage& page)
{
	for (const pp::Layer& layer : page.layers) {
		if (!layer.elements.empty())
			return true;
	}
	return false;
}


static bool
IsSelectTool(int32 tool)
{
	return tool == kToolSelectRect || tool == kToolSelectLasso
		|| tool == kToolSelectObject || tool == kToolSelectText;
}


// The tool whose colour, thickness and options the palette and the
// thickness buttons change: the pen for every tool that has none.
static int32
DrawingTool(int32 tool)
{
	return tool == kToolHighlighter || tool == kToolEraser
		|| tool == kToolText ? tool : kToolPen;
}


// The settings fields of a tool (only touched on the window's thread)
static int32&
WidthLevel(int32 tool)
{
	Settings& settings = Settings::Get();
	return tool == kToolHighlighter ? settings.HighlighterWidth
		: tool == kToolEraser ? settings.EraserWidth : settings.PenWidth;
}


static uint32&
ToolColor(int32 tool)
{
	Settings& settings = Settings::Get();
	return tool == kToolHighlighter ? settings.HighlighterColor
		: tool == kToolText ? settings.TextColor : settings.PenColor;
}


static int32&
ToolAssist(int32 tool)
{
	Settings& settings = Settings::Get();
	return tool == kToolHighlighter ? settings.HighlighterAssist
		: settings.PenAssist;
}


static bool&
ToolFill(int32 tool)
{
	Settings& settings = Settings::Get();
	return tool == kToolHighlighter ? settings.HighlighterFill
		: settings.PenFill;
}


MainWindow::MainWindow(BRect frame)
	:
	BWindow(frame, kAppName, B_DOCUMENT_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fActive(-1),
	fLastSelectTool(kToolSelectRect),
	fLastFindCase(false),
	fFullscreen(false),
	fUndoItem(NULL),
	fRedoItem(NULL),
	fSavePanel(NULL),
	fExportPanel(NULL),
	fImagesPanel(NULL),
	fRecentMenu(NULL)
{
	fMenuBar = _BuildMenuBar();
	_BuildToolBars();
	fTabBar = new TabBar();
	fFindBar = new FindBar();
	fStatus = new StatusView();

	// shown when no journal is open
	fEmptyView = new BView("empty", 0);
	fEmptyView->SetViewUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_1_TINT);
	BStringView* hint = new BStringView("hint", B_TRANSLATE("Start a new "
		"journal, open one, or drop journals, PDF documents and images "
		"here."));
	hint->SetAlignment(B_ALIGN_CENTER);
	hint->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	BButton* newJournal = new BButton("new", B_TRANSLATE("New"),
		new BMessage(kMsgNew));
	BButton* open = new BButton("open", B_TRANSLATE("Open" B_UTF8_ELLIPSIS),
		new BMessage(kMsgOpenPanel));
	BLayoutBuilder::Group<>(fEmptyView, B_VERTICAL)
		.AddGlue()
		.Add(hint)
		.AddGroup(B_HORIZONTAL)
			.AddGlue()
			.Add(newJournal)
			.Add(open)
			.AddGlue()
		.End()
		.AddGlue();

	BView* cards = new BView("documents", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fEmptyView);

	BLayoutBuilder::Group<>(this, B_VERTICAL, 0)
		.Add(fMenuBar)
		.Add(fToolBars)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(fTabBar)
		.Add(fFindBar)
		.Add(cards)
		.Add(new BSeparatorView(B_HORIZONTAL))
		.Add(fStatus);
	fFindBar->Hide();
	fTabBar->Hide();

	Settings& settings = Settings::Get();
	if (!settings.ShowToolbars)
		fToolBars->Hide();
	for (int32* level : {&settings.PenWidth, &settings.HighlighterWidth,
			&settings.EraserWidth})
		*level = std::max((int32)0, std::min(*level, kWidthLevels - 1));
	if (IsSelectTool(settings.Tool))
		fLastSelectTool = settings.Tool;
	_UpdateTools();
	_UpdateStatus();
}


MainWindow::~MainWindow()
{
	delete fSavePanel;
	delete fExportPanel;
	delete fImagesPanel;
}


// #pragma mark - Menus


BMenuItem*
MainWindow::_Item(BMenu* menu, const char* label, uint32 what, char shortcut,
	uint32 modifiers)
{
	BMenuItem* item = new BMenuItem(label, new BMessage(what), shortcut,
		modifiers);
	menu->AddItem(item);
	return item;
}


BMenuItem*
MainWindow::_ToolItem(BMenu* menu, const char* label, int32 tool,
	char shortcut)
{
	BMessage* message = new BMessage(kMsgSetTool);
	message->AddInt32("tool", tool);
	// Xournal++'s Ctrl+Shift+letter
	BMenuItem* item = new BMenuItem(label, message, shortcut,
		shortcut != 0 ? B_SHIFT_KEY : 0);
	menu->AddItem(item);
	return item;
}


void
MainWindow::_AddWidthItems(BMenu* menu, int32 tool)
{
	const char* labels[kWidthLevels] = {B_TRANSLATE("Very fine"),
		B_TRANSLATE("Fine"), B_TRANSLATE("Medium"), B_TRANSLATE("Thick"),
		B_TRANSLATE("Very thick")};
	for (int32 level = 0; level < kWidthLevels; level++) {
		BMessage* message = new BMessage(kMsgSetWidth);
		message->AddInt32("tool", tool);
		message->AddInt32("level", level);
		menu->AddItem(new BMenuItem(labels[level], message));
	}
}


void
MainWindow::_AddLineStyleItems(BMenu* menu)
{
	const struct {
		const char*		label;
		pp::LineStyle	style;
	} kStyles[] = {
		{B_TRANSLATE("Standard"), pp::kLineSolid},
		{B_TRANSLATE("Dashed"), pp::kLineDash},
		{B_TRANSLATE("Dash-dotted"), pp::kLineDashDot},
		{B_TRANSLATE("Dotted"), pp::kLineDot},
	};
	for (const auto& style : kStyles) {
		BMessage* message = new BMessage(kMsgSetLineStyle);
		message->AddInt32("style", style.style);
		menu->AddItem(new BMenuItem(style.label, message));
	}
}


void
MainWindow::_AddAssistItems(BMenu* menu, bool shortcuts)
{
	// Xournal++'s drawing types and their Ctrl+number, without the
	// coordinate system (6) and the spline (8)
	const struct {
		const char*	label;
		int32		assist;
		char		shortcut;
	} kAssists[] = {
		{B_TRANSLATE("Shape recogniser"), kAssistShapes, '1'},
		{B_TRANSLATE("Draw rectangle"), kAssistRectangle, '2'},
		{B_TRANSLATE("Draw ellipse"), kAssistEllipse, '3'},
		{B_TRANSLATE("Draw arrow"), kAssistArrow, '4'},
		{B_TRANSLATE("Draw double arrow"), kAssistDoubleArrow, '5'},
		{B_TRANSLATE("Draw line"), kAssistRuler, '7'},
	};
	for (const auto& assist : kAssists) {
		// the toolbar's ruler has a button of its own
		if (!shortcuts && assist.assist == kAssistRuler)
			continue;
		BMessage* message = new BMessage(kMsgSetAssist);
		message->AddInt32("assist", assist.assist);
		menu->AddItem(new BMenuItem(assist.label, message,
			shortcuts ? assist.shortcut : 0));
	}
}


BMenuBar*
MainWindow::_BuildMenuBar()
{
	BMenuBar* bar = new BMenuBar("menu bar");

	BMenu* menu = new BMenu(B_TRANSLATE("File"));
	_Item(menu, B_TRANSLATE("New"), kMsgNew, 'N');
	_Item(menu, B_TRANSLATE("Open" B_UTF8_ELLIPSIS), kMsgOpenPanel, 'O');
	BMessage* openMessage = new BMessage(B_REFS_RECEIVED);
	fRecentMenu = BRecentFilesList::NewFileListMenu(
		B_TRANSLATE("Open recent"), openMessage, NULL, be_app, 10, false,
		NULL, kAppSignature);
	menu->AddItem(fRecentMenu);
	_Item(menu, B_TRANSLATE("Annotate PDF" B_UTF8_ELLIPSIS), kMsgAnnotatePdf);
	_Item(menu, B_TRANSLATE("Close"), kMsgCloseTab, 'W');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Save"), kMsgSave, 'S');
	_Item(menu, B_TRANSLATE("Save as" B_UTF8_ELLIPSIS), kMsgSaveAs, 'S',
		B_SHIFT_KEY);
	_Item(menu, B_TRANSLATE("Export as PDF" B_UTF8_ELLIPSIS), kMsgExportPdf,
		'E');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Print" B_UTF8_ELLIPSIS), kMsgPrint, 'P');
	menu->AddSeparatorItem();
	BMenuItem* item = _Item(menu, B_TRANSLATE("About PowerPage"
		B_UTF8_ELLIPSIS), B_ABOUT_REQUESTED);
	item->SetTarget(be_app);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Quit"), B_QUIT_REQUESTED, 'Q');
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Edit"));
	fUndoItem = _Item(menu, B_TRANSLATE("Undo"), kMsgUndo, 'Z');
	fRedoItem = _Item(menu, B_TRANSLATE("Redo"), kMsgRedo, 'Z', B_SHIFT_KEY);
	menu->AddSeparatorItem();
	// the window hands these to a focused text field (find, page), else
	// to the canvas
	_Item(menu, B_TRANSLATE("Cut"), B_CUT, 'X');
	_Item(menu, B_TRANSLATE("Copy"), B_COPY, 'C');
	_Item(menu, B_TRANSLATE("Paste"), B_PASTE, 'V');
	_Item(menu, B_TRANSLATE("Delete"), kMsgDelete);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Select all"), B_SELECT_ALL, 'A');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Find" B_UTF8_ELLIPSIS), kMsgFind, 'F');
	_Item(menu, B_TRANSLATE("Find again"), kMsgFindNext, 'G');
	_Item(menu, B_TRANSLATE("Find previous"), kMsgFindPrevious);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("View"));
	_Item(menu, B_TRANSLATE("Fullscreen"), kMsgFullscreen);
	_Item(menu, B_TRANSLATE("Show toolbars"), kMsgShowToolbars);
	_Item(menu, B_TRANSLATE("Show sidebar"), kMsgToggleSidebar);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Zoom in"), kMsgZoomIn, '+');
	_Item(menu, B_TRANSLATE("Zoom out"), kMsgZoomOut, '-');
	BMessage* zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomCustom);
	zoom->AddFloat("zoom", 1);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Normal size"), zoom, '0'));
	zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomFitWidth);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Zoom to fit"), zoom));
	zoom = new BMessage(kMsgZoomSet);
	zoom->AddInt32("mode", kZoomFitPage);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Whole page"), zoom));
	bar->AddItem(menu);

	// Home, Page up, Page down and End do these in the canvas; menu
	// shortcuts can't show those keys
	menu = new BMenu(B_TRANSLATE("Navigation"));
	_Item(menu, B_TRANSLATE("First page"), kMsgFirstPage);
	_Item(menu, B_TRANSLATE("Previous page"), kMsgPreviousPage);
	_Item(menu, B_TRANSLATE("Go to page"), kMsgGoToPage, 'J');
	_Item(menu, B_TRANSLATE("Next page"), kMsgNextPage);
	_Item(menu, B_TRANSLATE("Last page"), kMsgLastPage);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Previous layer"), kMsgPreviousLayer);
	_Item(menu, B_TRANSLATE("Next layer"), kMsgNextLayer);
	_Item(menu, B_TRANSLATE("Top layer"), kMsgTopLayer);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Next annotated page"), kMsgNextAnnotated);
	_Item(menu, B_TRANSLATE("Previous annotated page"),
		kMsgPreviousAnnotated);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Journal"));
	_Item(menu, B_TRANSLATE("New page before"), kMsgNewPageBefore);
	_Item(menu, B_TRANSLATE("New page after"), kMsgNewPageAfter, 'D');
	_Item(menu, B_TRANSLATE("New page at end"), kMsgNewPageAtEnd);
	_Item(menu, B_TRANSLATE("Duplicate page"), kMsgDuplicatePage);
	_Item(menu, B_TRANSLATE("Append new PDF pages"), kMsgAppendPdfPages);
	_Item(menu, B_TRANSLATE("Insert images as pages" B_UTF8_ELLIPSIS),
		kMsgInsertImages);
	_Item(menu, B_TRANSLATE("Delete page"), kMsgDeletePage);
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Add layer above the current one"),
		kMsgAddLayerAbove);
	_Item(menu, B_TRANSLATE("Add layer below the current one"),
		kMsgAddLayerBelow);
	_Item(menu, B_TRANSLATE("Delete layer"), kMsgDeleteLayer);
	_Item(menu, B_TRANSLATE("Merge layer down"), kMsgMergeLayerDown, 'M');
	_Item(menu, B_TRANSLATE("Rename layer" B_UTF8_ELLIPSIS), kMsgRenameLayer,
		'R');
	menu->AddSeparatorItem();
	_Item(menu, B_TRANSLATE("Paper format" B_UTF8_ELLIPSIS), kMsgPaperFormat);
	_Item(menu, B_TRANSLATE("Paper colour" B_UTF8_ELLIPSIS), kMsgPaperColor);
	BMenu* paper = new BMenu(B_TRANSLATE("Paper background"));
	for (const auto& style : kPaperStyles) {
		BMessage* message = new BMessage(kMsgPaperStyle);
		message->AddInt32("style", style.style);
		message->AddString("config", style.config);
		paper->AddItem(new BMenuItem(B_TRANSLATE_NOCOLLECT(style.label),
			message));
	}
	paper->AddSeparatorItem();
	_Item(paper, B_TRANSLATE("Apply to all pages"), kMsgPaperToAllPages);
	menu->AddItem(paper);
	menu->AddSeparatorItem();
	// PowerPage's own, for the background PDF
	_Item(menu, B_TRANSLATE("Rotate pages" B_UTF8_ELLIPSIS), kMsgRotatePages);
	_Item(menu, B_TRANSLATE("Rotate page clockwise"), kMsgRotateCurrentCW);
	_Item(menu, B_TRANSLATE("Rotate page counterclockwise"),
		kMsgRotateCurrentCCW);
	_Item(menu, B_TRANSLATE("Auto straighten" B_UTF8_ELLIPSIS),
		kMsgAutoStraighten);
	_Item(menu, B_TRANSLATE("Auto rotate pages" B_UTF8_ELLIPSIS),
		kMsgAutoRotate);
	_Item(menu, B_TRANSLATE("Straighten page"), kMsgStraightenPage);
	_Item(menu, B_TRANSLATE("Recognise text (OCR)" B_UTF8_ELLIPSIS),
		kMsgOcrPages);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Tools"));
	_ToolItem(menu, B_TRANSLATE("Pen"), kToolPen, 'P');
	_ToolItem(menu, B_TRANSLATE("Eraser"), kToolEraser, 'E');
	_ToolItem(menu, B_TRANSLATE("Highlighter"), kToolHighlighter, 'H');
	_ToolItem(menu, B_TRANSLATE("Text"), kToolText, 'T');
	_ToolItem(menu, B_TRANSLATE("Image"), kToolImage, 'I');
	_ToolItem(menu, B_TRANSLATE("Select text"), kToolSelectText, 'W');
	_Item(menu, B_TRANSLATE("Default tool"), kMsgDefaultTool, 'D',
		B_SHIFT_KEY);
	BMenu* assists = new BMenu(B_TRANSLATE("Drawing type"));
	_AddAssistItems(assists, true);
	menu->AddItem(assists);
	menu->AddSeparatorItem();
	_ToolItem(menu, B_TRANSLATE("Select rectangle"), kToolSelectRect, 'R');
	_ToolItem(menu, B_TRANSLATE("Select region"), kToolSelectLasso, 'G');
	_ToolItem(menu, B_TRANSLATE("Select object"), kToolSelectObject, 'O');
	_ToolItem(menu, B_TRANSLATE("Vertical space"), kToolVerticalSpace, 'V');
	_ToolItem(menu, B_TRANSLATE("Hand"), kToolHand, 'A');
	_ToolItem(menu, B_TRANSLATE("Straighten"), kToolStraighten);
	menu->AddSeparatorItem();
	BMenu* options = new BMenu(B_TRANSLATE("Pen options"));
	_AddWidthItems(options, kToolPen);
	options->AddSeparatorItem();
	_AddLineStyleItems(options);
	options->AddSeparatorItem();
	BMessage* fill = new BMessage(kMsgToggleFill);
	fill->AddInt32("tool", kToolPen);
	options->AddItem(new BMenuItem(B_TRANSLATE("Fill"), fill));
	_Item(options, B_TRANSLATE("Fill opacity" B_UTF8_ELLIPSIS),
		kMsgFillOpacity);
	menu->AddItem(options);
	options = new BMenu(B_TRANSLATE("Eraser options"));
	_AddWidthItems(options, kToolEraser);
	options->AddSeparatorItem();
	const char* modes[] = {B_TRANSLATE("Standard"), B_TRANSLATE("Whiteout"),
		B_TRANSLATE("Delete strokes")};
	for (int32 mode = kEraserStandard; mode <= kEraserDeleteStroke; mode++) {
		BMessage* message = new BMessage(kMsgEraserMode);
		message->AddInt32("mode", mode);
		options->AddItem(new BMenuItem(modes[mode], message));
	}
	menu->AddItem(options);
	options = new BMenu(B_TRANSLATE("Highlighter options"));
	_AddWidthItems(options, kToolHighlighter);
	options->AddSeparatorItem();
	fill = new BMessage(kMsgToggleFill);
	fill->AddInt32("tool", kToolHighlighter);
	options->AddItem(new BMenuItem(B_TRANSLATE("Fill"), fill));
	_Item(options, B_TRANSLATE("Fill opacity" B_UTF8_ELLIPSIS),
		kMsgFillOpacity);
	menu->AddItem(options);
	_Item(menu, B_TRANSLATE("Text font" B_UTF8_ELLIPSIS), kMsgTextFont, 'F',
		B_SHIFT_KEY);
	bar->AddItem(menu);

	menu = new BMenu(B_TRANSLATE("Help"));
	_Item(menu, B_TRANSLATE("PowerPage website"), kMsgWebsite);
	bar->AddItem(menu);
	return bar;
}


// #pragma mark - Toolbars


void
MainWindow::_BuildToolBars()
{
	// Row 1, as Xournal++'s: files, edit, navigation, pages, fullscreen,
	// then PowerPage's recognition and straightening, and the font
	ToolBar* bar = fFileBar = new ToolBar();
	bar->AddButton("save", NULL, B_TRANSLATE("Save"), kMsgSave);
	bar->AddButton("new", NULL, B_TRANSLATE("New"), kMsgNew);
	bar->AddButton("open", NULL, B_TRANSLATE("Open"), kMsgOpenPanel);
	bar->AddSeparator();
	bar->AddButton("export-pdf", NULL, B_TRANSLATE("Export as PDF"),
		kMsgExportPdf);
	bar->AddButton("print", NULL, B_TRANSLATE("Print"), kMsgPrint);
	bar->AddSeparator();
	bar->AddButton("cut", NULL, B_TRANSLATE("Cut"), B_CUT);
	bar->AddButton("copy", NULL, B_TRANSLATE("Copy"), B_COPY);
	bar->AddButton("paste", NULL, B_TRANSLATE("Paste"), B_PASTE);
	bar->AddSeparator();
	bar->AddButton("undo", NULL, B_TRANSLATE("Undo"), kMsgUndo);
	bar->AddButton("redo", NULL, B_TRANSLATE("Redo"), kMsgRedo);
	bar->AddSeparator();
	bar->AddButton("first-page", NULL, B_TRANSLATE("First page"),
		kMsgFirstPage);
	bar->AddButton("previous-page", NULL, B_TRANSLATE("Previous page"),
		kMsgPreviousPage);
	bar->AddButton("goto-page", NULL, B_TRANSLATE("Go to page"),
		kMsgGoToPage);
	bar->AddButton("next-page", NULL, B_TRANSLATE("Next page"),
		kMsgNextPage);
	bar->AddButton("last-page", NULL, B_TRANSLATE("Last page"),
		kMsgLastPage);
	bar->AddSeparator();
	BPopUpMenu* menu = new BPopUpMenu("insert page", false, false);
	_Item(menu, B_TRANSLATE("New page before"), kMsgNewPageBefore);
	_Item(menu, B_TRANSLATE("New page after"), kMsgNewPageAfter);
	_Item(menu, B_TRANSLATE("New page at end"), kMsgNewPageAtEnd);
	_Item(menu, B_TRANSLATE("Duplicate page"), kMsgDuplicatePage);
	_Item(menu, B_TRANSLATE("Insert images as pages" B_UTF8_ELLIPSIS),
		kMsgInsertImages);
	bar->AddMenuButton("insert-page", B_TRANSLATE("New page after"),
		kMsgNewPageAfter, menu);
	bar->Button("insert-page")->SetBehavior(BButton::B_BUTTON_BEHAVIOR);
	bar->AddButton("delete-page", NULL, B_TRANSLATE("Delete page"),
		kMsgDeletePage);
	bar->AddSeparator();
	bar->AddButton("fullscreen", NULL, B_TRANSLATE("Fullscreen"),
		kMsgFullscreen, true);
	bar->AddSeparator();
	bar->AddButton("ocr", NULL, pp::OcrAvailable()
		? B_TRANSLATE("Recognise text (OCR)")
		: B_TRANSLATE("Recognise text (OCR): not available in this build"),
		kMsgOcrPages);
	bar->AddButton("straighten", NULL, B_TRANSLATE("Auto straighten"),
		kMsgAutoStraighten);
	bar->AddSeparator();
	bar->AddButton("font", "Sans 12", B_TRANSLATE("Text font"),
		kMsgTextFont);
	bar->AddGlue();

	// Row 2: tools, thickness, colours
	bar = fToolBar = new ToolBar();
	BButton* button;
	menu = new BPopUpMenu("pen", false, false);
	_AddWidthItems(menu, kToolPen);
	menu->AddSeparatorItem();
	_AddLineStyleItems(menu);
	BMessage* fill = new BMessage(kMsgToggleFill);
	fill->AddInt32("tool", kToolPen);
	menu->AddSeparatorItem();
	menu->AddItem(new BMenuItem(B_TRANSLATE("Fill"), fill));
	_Item(menu, B_TRANSLATE("Fill opacity" B_UTF8_ELLIPSIS), kMsgFillOpacity);
	fToolMenus.push_back(menu);
	bar->AddMenuButton("pen", B_TRANSLATE("Pen"), kMsgSetTool, menu)
		->Message()->AddInt32("tool", kToolPen);

	menu = new BPopUpMenu("eraser", false, false);
	_AddWidthItems(menu, kToolEraser);
	menu->AddSeparatorItem();
	const char* modes[] = {B_TRANSLATE("Standard"), B_TRANSLATE("Whiteout"),
		B_TRANSLATE("Delete strokes")};
	for (int32 mode = kEraserStandard; mode <= kEraserDeleteStroke; mode++) {
		BMessage* message = new BMessage(kMsgEraserMode);
		message->AddInt32("mode", mode);
		menu->AddItem(new BMenuItem(modes[mode], message));
	}
	fToolMenus.push_back(menu);
	bar->AddMenuButton("eraser", B_TRANSLATE("Eraser"), kMsgSetTool, menu)
		->Message()->AddInt32("tool", kToolEraser);

	bar->AddButton("highlighter", NULL, B_TRANSLATE("Highlighter"),
		kMsgSetTool, true)->Message()->AddInt32("tool", kToolHighlighter);

	menu = new BPopUpMenu("shapes", false, false);
	_AddAssistItems(menu, false);
	fToolMenus.push_back(menu);
	button = bar->AddMenuButton("shapes", B_TRANSLATE("Drawing type"),
		kMsgSetAssist, menu);
	button->Message()->AddInt32("assist", kAssistShapes);
	button->Message()->AddBool("toggle shapes", true);
	bar->AddButton("ruler", NULL, B_TRANSLATE("Draw line"), kMsgSetAssist,
		true)->Message()->AddInt32("assist", kAssistRuler);
	bar->AddButton("image", NULL, B_TRANSLATE("Image"), kMsgSetTool, true)
		->Message()->AddInt32("tool", kToolImage);
	bar->AddButton("text", NULL, B_TRANSLATE("Text"), kMsgSetTool, true)
		->Message()->AddInt32("tool", kToolText);
	menu = new BPopUpMenu("line style", false, false);
	_AddLineStyleItems(menu);
	fToolMenus.push_back(menu);
	bar->AddMenuButton("fill", B_TRANSLATE("Fill"), kMsgToggleFill, menu);
	bar->AddSeparator();

	menu = new BPopUpMenu("select", false, false);
	_ToolItem(menu, B_TRANSLATE("Select rectangle"), kToolSelectRect);
	_ToolItem(menu, B_TRANSLATE("Select region"), kToolSelectLasso);
	_ToolItem(menu, B_TRANSLATE("Select object"), kToolSelectObject);
	_ToolItem(menu, B_TRANSLATE("Select text"), kToolSelectText);
	fToolMenus.push_back(menu);
	bar->AddMenuButton("select", B_TRANSLATE("Select"), kMsgSetTool, menu)
		->Message()->AddInt32("tool", kToolSelectRect);
	bar->AddButton("vertical-space", NULL, B_TRANSLATE("Vertical space"),
		kMsgSetTool, true)->Message()->AddInt32("tool", kToolVerticalSpace);
	bar->AddButton("hand", NULL, B_TRANSLATE("Hand"), kMsgSetTool, true)
		->Message()->AddInt32("tool", kToolHand);
	bar->AddButton("straighten-tool", NULL,
		B_TRANSLATE("Straighten: drag along a line of text that should be "
			"level"), kMsgSetTool, true)
		->Message()->AddInt32("tool", kToolStraighten);
	bar->AddSeparator();
	bar->AddButton("default-tool", NULL, B_TRANSLATE("Default tool"),
		kMsgDefaultTool);
	bar->AddSeparator();
	const char* widths[] = {B_TRANSLATE("Fine"), B_TRANSLATE("Medium"),
		B_TRANSLATE("Thick")};
	for (int32 i = 0; i < 3; i++) {
		BString name;
		name.SetToFormat("width %d", (int)i);
		button = bar->AddButton(name, NULL, widths[i], kMsgSetWidth, true);
		button->Message()->AddInt32("level", kWidthFine + i);
		// dots of three sizes, as Xournal++'s
		BBitmap* icon = ToolBar::SwatchIcon(0xff404040, ToolbarIconSize(),
			3 + 3 * i);
		button->SetIcon(icon);
		delete icon;
		button->SetLabel(NULL);
		button->SetExplicitSize(BSize(ToolbarIconSize() + 7,
			ToolbarIconSize() + 7));
	}
	bar->AddSeparator();
	bar->AddButton("fill-opacity", NULL, B_TRANSLATE("Fill opacity"),
		kMsgFillOpacity);
	bar->AddSeparator();
	for (int32 i = 0; i < kCustomColor; i++) {
		bar->AddColor(i, kPalette[i].color,
			B_TRANSLATE_NOCOLLECT(kPalette[i].name), kMsgSetColor);
	}
	// the custom colour is a square
	button = bar->AddColor(kCustomColor, Settings::Get().CustomColor,
		B_TRANSLATE("Custom colour"), kMsgCustomColor);
	BBitmap* icon = ToolBar::SwatchIcon(Settings::Get().CustomColor,
		ToolbarIconSize() * 2 / 3, ToolbarIconSize() / 2.0f, false);
	button->SetIcon(icon);
	delete icon;
	bar->AddGlue();

	fToolBars = new BGroupView(B_VERTICAL, 0);
	BLayoutBuilder::Group<>(fToolBars)
		.Add(fFileBar)
		.Add(fToolBar);
}


// #pragma mark - Tools


ToolSettings
MainWindow::_ToolSettings() const
{
	Settings& settings = Settings::Get();
	ToolSettings tools;
	tools.tool = settings.Tool;
	int32 tool = DrawingTool(settings.Tool);
	tools.color = ToolColor(tool);
	int32 level = WidthLevel(tool);
	tools.width = tool == kToolHighlighter ? kHighlighterWidths[level]
		: tool == kToolEraser ? kEraserWidths[level] : kPenWidths[level];
	if (tool == kToolPen)
		tools.lineStyle = (pp::LineStyle)settings.PenLineStyle;
	if (tool == kToolPen || tool == kToolHighlighter) {
		tools.assist = ToolAssist(tool);
		tools.fillAlpha = ToolFill(tool) ? settings.FillAlpha : 0;
	}
	tools.eraserMode = settings.EraserMode;
	tools.font = settings.Font;
	tools.fontSize = settings.FontSize;
	return tools;
}


// The tool settings changed: every journal's canvas gets them
void
MainWindow::_ToolsChanged()
{
	ToolSettings tools = _ToolSettings();
	for (DocumentView* view : fDocuments)
		view->Canvas()->SetToolSettings(tools);
	_UpdateTools();
}


// Handles the tool messages; false for any other.
bool
MainWindow::_ToolMessage(BMessage* message)
{
	Settings& settings = Settings::Get();
	int32 tool = DrawingTool(settings.Tool);
	switch (message->what) {
		case kMsgSetTool:
			settings.Tool = message->GetInt32("tool", kToolPen);
			if (IsSelectTool(settings.Tool))
				fLastSelectTool = settings.Tool;
			if (settings.Tool == kToolStraighten) {
				fStatus->SetText(B_TRANSLATE("Drag along a line of text that "
					"should be level."));
			}
			break;
		case kMsgDefaultTool:
			// Xournal++'s default: the pen, black, medium, no drawing type
			settings.Tool = kToolPen;
			settings.PenColor = kPalette[0].color;
			settings.PenWidth = kWidthMedium;
			settings.PenLineStyle = pp::kLineSolid;
			settings.PenAssist = kAssistNone;
			settings.PenFill = false;
			break;
		case kMsgSetAssist:
		{
			// the drawing types belong to the pen and the highlighter;
			// choosing the current one again turns it off
			if (tool != kToolHighlighter)
				tool = settings.Tool = kToolPen;
			int32 assist = message->GetInt32("assist", kAssistNone);
			int32& current = ToolAssist(tool);
			// the toolbar's shapes button turns any shape off
			bool shape = current != kAssistNone && current != kAssistRuler;
			if (message->GetBool("toggle shapes", false))
				current = shape ? (int32)kAssistNone : (int32)kAssistShapes;
			else
				current = current == assist ? (int32)kAssistNone : assist;
			break;
		}
		case kMsgSetWidth:
			if (message->HasInt32("tool"))
				tool = message->GetInt32("tool", tool);
			WidthLevel(tool) = std::max((int32)0, std::min(
				message->GetInt32("level", kWidthMedium), kWidthLevels - 1));
			break;
		case kMsgSetLineStyle:
			settings.PenLineStyle = message->GetInt32("style",
				pp::kLineSolid);
			if (tool != kToolPen)
				settings.Tool = kToolPen;
			break;
		case kMsgToggleFill:
		{
			if (message->HasInt32("tool"))
				tool = message->GetInt32("tool", tool);
			else if (tool != kToolHighlighter)
				tool = kToolPen;
			bool& fill = ToolFill(tool);
			fill = !fill;
			break;
		}
		case kMsgFillOpacityChosen:
			settings.FillAlpha = std::max((int32)1, std::min((int32)255,
				message->GetInt32("alpha", 128)));
			break;
		case kMsgEraserMode:
			settings.EraserMode = message->GetInt32("mode", kEraserStandard);
			settings.Tool = kToolEraser;
			break;
		case kMsgCustomColorChosen:
			settings.CustomColor = message->GetUInt32("color", 0xff000000);
			if (BButton* button = fToolBar->Button("color 11")) {
				BBitmap* icon = ToolBar::SwatchIcon(settings.CustomColor,
					ToolbarIconSize() * 2 / 3, ToolbarIconSize() / 2.0f,
					false);
				button->SetIcon(icon);
				delete icon;
			}
			// and draw with it
			// fall through
		case kMsgSetColor:
		{
			// a colour is for drawing: tools without one switch to the pen
			if (tool == kToolEraser || DrawingTool(settings.Tool)
					!= settings.Tool)
				tool = settings.Tool = kToolPen;
			uint32 color = message->GetUInt32("color", 0xff000000);
			ToolColor(tool) = color;
			break;
		}
		case kMsgFontChosen:
			settings.Font = message->GetString("family", "Sans");
			settings.FontSize = message->GetFloat("size", 12);
			break;
		default:
			return false;
	}
	_ToolsChanged();
	return true;
}


// #pragma mark - State


DocumentView*
MainWindow::_Active() const
{
	if (fActive < 0 || fActive >= (int32)fDocuments.size())
		return NULL;
	return fDocuments[fActive];
}


void
MainWindow::MenusBeginning()
{
	DocumentView* document = _Active();
	if (fUndoItem != NULL) {
		JournalView* canvas = document != NULL ? document->Canvas() : NULL;
		BString undo = canvas != NULL && canvas->CanUndo()
			? canvas->UndoLabel() : BString();
		BString redo = canvas != NULL && canvas->CanRedo()
			? canvas->RedoLabel() : BString();
		fUndoItem->SetLabel(undo.IsEmpty() ? B_TRANSLATE("Undo") : undo.String());
		fRedoItem->SetLabel(redo.IsEmpty() ? B_TRANSLATE("Redo") : redo.String());
	}
	_UpdateMenu(fMenuBar);
	if (fRecentMenu != NULL)
		fRecentMenu->Superitem()->SetEnabled(true);
}


// Enables and marks a menu's items (and its submenus') for the active
// journal and the tool settings.
void
MainWindow::_UpdateMenu(BMenu* menu)
{
	DocumentView* document = _Active();
	bool has = document != NULL;
	bool idle = has && !document->IsBusy();
	JournalView* canvas = has ? document->Canvas() : NULL;
	pp::Journal* journal = has ? document->Journal() : NULL;
	bool pdf = has && journal->Pdf() != NULL;
	const pp::JournalPage* page = has
		? &journal->Pages()[document->CurrentPage()] : NULL;
	bool paper = page != NULL
		&& page->background.kind == pp::kBackgroundPaper;
	Settings& settings = Settings::Get();
	int32 tool = DrawingTool(settings.Tool);

	for (int32 i = 0; BMenuItem* item = menu->ItemAt(i); i++) {
		if (item->Submenu() != NULL) {
			_UpdateMenu(item->Submenu());
			continue;
		}
		BMessage* message = item->Message();
		if (message == NULL)
			continue;
		switch (message->what) {
			case kMsgOpenPanel:
			case kMsgNew:
			case kMsgAnnotatePdf:
			case kMsgWebsite:
			case B_ABOUT_REQUESTED:
			case B_QUIT_REQUESTED:
			case B_REFS_RECEIVED:	// Open recent
				break;
			case kMsgShowToolbars:
				item->SetMarked(!fToolBars->IsHidden());
				break;
			case kMsgFullscreen:
				item->SetMarked(fFullscreen);
				break;

			// tools work without a journal too: they are the settings for
			// the next one
			case kMsgSetTool:
				item->SetMarked(settings.Tool
					== message->GetInt32("tool", -1));
				break;
			case kMsgSetAssist:
				item->SetMarked((tool == kToolPen || tool == kToolHighlighter)
					&& ToolAssist(tool) == message->GetInt32("assist", -1));
				break;
			case kMsgSetWidth:
				item->SetMarked(WidthLevel(message->GetInt32("tool", tool))
					== message->GetInt32("level", -1));
				break;
			case kMsgSetLineStyle:
				item->SetMarked(settings.PenLineStyle
					== message->GetInt32("style", -1));
				break;
			case kMsgToggleFill:
				item->SetMarked(ToolFill(message->GetInt32("tool", tool)));
				break;
			case kMsgEraserMode:
				item->SetMarked(settings.EraserMode
					== message->GetInt32("mode", -1));
				break;
			case kMsgDefaultTool:
			case kMsgFillOpacity:
			case kMsgTextFont:
				break;

			case kMsgUndo:
				item->SetEnabled(has && canvas->CanUndo());
				break;
			case kMsgRedo:
				item->SetEnabled(has && canvas->CanRedo());
				break;
			case B_CUT:
			case kMsgDelete:
				item->SetEnabled(has && canvas->HasSelection());
				break;
			case B_COPY:
				item->SetEnabled(has && (canvas->HasSelection()
					|| !canvas->SelectedText().IsEmpty()));
				break;
			case kMsgFind:
			case kMsgFindNext:
			case kMsgFindPrevious:
				// the background PDF's text is what can be searched
				item->SetEnabled(pdf);
				break;
			case kMsgToggleSidebar:
				item->SetEnabled(has);
				item->SetMarked(has && document->IsSidePaneShown());
				break;
			case kMsgZoomSet:
			{
				int32 mode = message->GetInt32("mode", kZoomCustom);
				item->SetEnabled(has);
				item->SetMarked(has && mode != kZoomCustom
					&& canvas->ZoomMode() == mode);
				break;
			}

			case kMsgSave:
			case kMsgSaveAs:
			case kMsgExportPdf:
			case kMsgPrint:
			case kMsgNewPageBefore:
			case kMsgNewPageAfter:
			case kMsgNewPageAtEnd:
			case kMsgDuplicatePage:
			case kMsgInsertImages:
			case kMsgAddLayerAbove:
			case kMsgAddLayerBelow:
			case kMsgRenameLayer:
			case kMsgRotatePages:
			case kMsgRotateCurrentCW:
			case kMsgRotateCurrentCCW:
				item->SetEnabled(idle);
				break;
			case kMsgDeletePage:
				item->SetEnabled(idle && document->PageCount() > 1);
				break;
			case kMsgDeleteLayer:
				item->SetEnabled(idle && page->layers.size() > 1);
				break;
			case kMsgMergeLayerDown:
				item->SetEnabled(idle && document->CurrentLayer() > 0);
				break;
			case kMsgAppendPdfPages:
			case kMsgAutoStraighten:
			case kMsgStraightenPage:
				item->SetEnabled(idle && pdf);
				break;
			case kMsgAutoRotate:
				// orientation detection needs text recognition
				item->SetEnabled(idle && pdf && pp::OcrAvailable());
				break;
			case kMsgOcrPages:
				item->SetEnabled(idle && pdf && pp::OcrAvailable());
				break;
			case kMsgPaperFormat:
				// a PDF or image page has the size of what it shows
				item->SetEnabled(idle && paper);
				break;
			case kMsgPaperColor:
			case kMsgPaperToAllPages:
				item->SetEnabled(idle && paper);
				break;
			case kMsgPaperStyle:
				item->SetEnabled(idle);
				item->SetMarked(paper && page->background.style
						== message->GetInt32("style", -1)
					&& page->background.config
						== message->GetString("config", ""));
				break;
			default:
				item->SetEnabled(has);
		}
	}
}


void
MainWindow::_UpdateTitle()
{
	DocumentView* document = _Active();
	if (document == NULL) {
		SetTitle(kAppName);
		return;
	}
	BString title = document->Title();
	title << " - " << kAppName;
	SetTitle(title);
	for (int32 i = 0; i < (int32)fDocuments.size(); i++)
		fTabBar->SetLabel(i, fDocuments[i]->Title());
}


void
MainWindow::_UpdateStatus()
{
	DocumentView* document = _Active();
	fStatus->SetHasDocument(document != NULL);
	if (document == NULL) {
		fStatus->SetZoom(1, kZoomCustom);
		_UpdateTools();
		return;
	}
	JournalView* canvas = document->Canvas();
	int32 page = document->CurrentPage();
	fStatus->SetPage(page, document->PageCount());
	const pp::JournalPage& journalPage = document->Journal()->Pages()[page];
	std::vector<BString> names;
	for (int32 i = 0; i < (int32)journalPage.layers.size(); i++)
		names.push_back(LayersView::LayerName(journalPage, i));
	fStatus->SetLayers(names, document->CurrentLayer());
	fStatus->SetZoom(canvas->Zoom(), canvas->ZoomMode());
	if (document->IsBusy())
		fStatus->SetText(B_TRANSLATE("Working…"));
	_UpdateTools();
}


// The toolbar's buttons: enabled for the active journal, pressed for the
// tool settings.
void
MainWindow::_UpdateTools()
{
	DocumentView* document = _Active();
	bool has = document != NULL;
	bool idle = has && !document->IsBusy();
	JournalView* canvas = has ? document->Canvas() : NULL;
	bool pdf = has && document->Journal()->Pdf() != NULL;

	for (uint32 what : std::initializer_list<uint32>{kMsgSave, kMsgExportPdf,
			kMsgPrint, kMsgNewPageAfter, kMsgDeletePage})
		fFileBar->SetEnabled(what, idle);
	for (uint32 what : std::initializer_list<uint32>{kMsgFirstPage,
			kMsgPreviousPage, kMsgGoToPage, kMsgNextPage, kMsgLastPage,
			kMsgFullscreen, B_PASTE})
		fFileBar->SetEnabled(what, has);
	fFileBar->SetEnabled(B_CUT, has && canvas->HasSelection());
	fFileBar->SetEnabled(B_COPY, has && (canvas->HasSelection()
		|| !canvas->SelectedText().IsEmpty()));
	fFileBar->SetEnabled(kMsgUndo, has && canvas->CanUndo());
	fFileBar->SetEnabled(kMsgRedo, has && canvas->CanRedo());
	fFileBar->SetEnabled(kMsgOcrPages, idle && pdf && pp::OcrAvailable());
	fFileBar->SetEnabled(kMsgAutoStraighten, idle && pdf);
	fFileBar->SetPressed(kMsgFullscreen, fFullscreen);
	if (has)
		fFileBar->SetEnabled(kMsgDeletePage, idle && document->PageCount() > 1);

	Settings& settings = Settings::Get();
	int32 tool = DrawingTool(settings.Tool);
	BString font;
	font.SetToFormat("%s %g", settings.Font.String(), settings.FontSize);
	if (BButton* button = fFileBar->Button("font"))
		button->SetLabel(font);

	const struct {
		const char*	name;
		bool		pressed;
	} kPressed[] = {
		{"pen", settings.Tool == kToolPen},
		{"eraser", settings.Tool == kToolEraser},
		{"highlighter", settings.Tool == kToolHighlighter},
		{"image", settings.Tool == kToolImage},
		{"text", settings.Tool == kToolText},
		{"select", IsSelectTool(settings.Tool)},
		{"vertical-space", settings.Tool == kToolVerticalSpace},
		{"hand", settings.Tool == kToolHand},
		{"straighten-tool", settings.Tool == kToolStraighten},
		{"shapes", (tool == kToolPen || tool == kToolHighlighter)
			&& ToolAssist(tool) != kAssistNone
			&& ToolAssist(tool) != kAssistRuler},
		{"ruler", (tool == kToolPen || tool == kToolHighlighter)
			&& ToolAssist(tool) == kAssistRuler},
		{"fill", (tool == kToolPen || tool == kToolHighlighter)
			&& ToolFill(tool)},
	};
	for (const auto& entry : kPressed) {
		if (BButton* button = fToolBar->Button(entry.name))
			button->SetValue(entry.pressed ? B_CONTROL_ON : B_CONTROL_OFF);
	}
	// the select button chooses the selection tool used last
	if (BButton* button = fToolBar->Button("select"))
		button->Message()->ReplaceInt32("tool", fLastSelectTool);

	bool hasWidth = tool != kToolText;
	for (int32 i = 0; i < 3; i++) {
		BString name;
		name.SetToFormat("width %d", (int)i);
		if (BButton* button = fToolBar->Button(name)) {
			button->SetEnabled(hasWidth);
			button->SetValue(hasWidth && WidthLevel(tool) == kWidthFine + i
				? B_CONTROL_ON : B_CONTROL_OFF);
		}
	}

	// the current tool's colour: its swatch, or the custom one
	uint32 color = ToolColor(tool) | 0xff000000;
	bool colored = tool != kToolEraser;
	bool found = false;
	for (int32 i = 0; i <= kCustomColor; i++) {
		BString name;
		name.SetToFormat("color %d", (int)i);
		BButton* button = fToolBar->Button(name);
		if (button == NULL)
			continue;
		bool pressed = colored && (i < kCustomColor
			? kPalette[i].color == color && !found
			: !found && settings.CustomColor == color);
		found |= pressed;
		button->SetValue(pressed ? B_CONTROL_ON : B_CONTROL_OFF);
	}

	for (BMenu* menu : fToolMenus)
		_UpdateMenu(menu);
}


// #pragma mark - Messages


void
MainWindow::MessageReceived(BMessage* message)
{
	DocumentView* document = _Active();
	JournalView* canvas = document != NULL ? document->Canvas() : NULL;

	if (message->WasDropped()) {
		_HandleDrop(message);
		return;
	}
	if (_ToolMessage(message))
		return;
	switch (message->what) {
		case B_CUT:
		case B_COPY:
		case B_PASTE:
		case B_SELECT_ALL:
			// the find and page fields
			if (BTextView* text = dynamic_cast<BTextView*>(CurrentFocus())) {
				text->MessageReceived(message);
				return;
			}
			break;
		case kMsgUndo:
		case kMsgRedo:
			// the find and page fields' own; the canvas's text box ends
			// and undoes in the journal
			if (BTextView* text = dynamic_cast<BTextView*>(CurrentFocus())) {
				if (dynamic_cast<BTextControl*>(text->Parent()) != NULL) {
					BMessage edit(message->what == kMsgUndo ? B_UNDO : B_REDO);
					text->MessageReceived(&edit);
					return;
				}
			}
			break;

		// replies for a view that has been closed come to the window
		// instead (an unknown handler token): free what they carry
		case kMsgPageRendered:
		{
			BBitmap* bitmap = NULL;
			if (message->FindPointer("bitmap", (void**)&bitmap) == B_OK)
				delete bitmap;
			return;
		}
		case kMsgSearchDone:
		{
			std::vector<pp::SearchHit>* hits = NULL;
			if (message->FindPointer("hits", (void**)&hits) == B_OK) {
				delete hits;
				return;
			}
			break;
		}
	}

	switch (message->what) {
		// File
		case kMsgNew:
			_NewJournal();
			break;
		case kMsgNewAtStart:
			// a blank journal to start with, as Xournal++, unless files
			// were opened
			if (fDocuments.empty())
				_NewJournal();
			break;
		case kMsgOpenPanel:
		case kMsgAnnotatePdf:
		{
			BMessage open(kMsgOpenPanel);
			open.AddBool("pdf", message->what == kMsgAnnotatePdf);
			be_app->PostMessage(&open);
			break;
		}
		case B_REFS_RECEIVED:
			_OpenRefs(message);
			break;
		case kMsgImagesPanelDone:
		{
			std::vector<entry_ref> refs;
			entry_ref ref;
			for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++)
				refs.push_back(ref);
			if (refs.empty())
				break;
			if (document != NULL && !document->IsBusy()) {
				std::vector<BString> paths;
				for (const entry_ref& r : refs)
					paths.push_back(BPath(&r).Path());
				document->InsertImagePages(paths,
					document->CurrentPage() + 1);
			} else if (document == NULL)
				_NewFromImages(refs);
			break;
		}
		case kMsgSave:
			if (document == NULL || document->IsBusy())
				break;
			if (document->Journal()->Path().empty())
				_ShowSavePanel(document);
			else
				document->Save(NULL);
			_UpdateTitle();
			break;
		case kMsgSaveAs:
			if (document != NULL && !document->IsBusy())
				_ShowSavePanel(document);
			break;
		case kMsgSavePanelDone:
		{
			// the journal the panel was opened for, not the active one
			document = _PanelDocument(message);
			entry_ref directory;
			const char* name;
			if (document == NULL
				|| message->FindRef("directory", &directory) != B_OK
				|| message->FindString("name", &name) != B_OK)
				break;
			BString leaf = name;
			if (!leaf.IEndsWith(".xopp"))
				leaf << ".xopp";
			BPath path(&directory);
			path.Append(leaf);
			if (document->Save(path.Path()) == B_OK) {
				document->SetTitle(path.Leaf());
				entry_ref ref;
				if (get_ref_for_path(path.Path(), &ref) == B_OK) {
					BNode node(&ref);
					BNodeInfo(&node).SetType(kXoppType);
					be_roster->AddToRecentDocuments(&ref, kAppSignature);
				}
			}
			_UpdateTitle();
			break;
		}
		case kMsgExportPdf:
			if (document != NULL && !document->IsBusy())
				_ShowExportPanel(document);
			break;
		case kMsgExportPanelDone:
		{
			document = _PanelDocument(message);
			entry_ref directory;
			const char* name;
			if (document == NULL
				|| message->FindRef("directory", &directory) != B_OK
				|| message->FindString("name", &name) != B_OK)
				break;
			BPath path(&directory);
			path.Append(name);
			// the export is a new file: never the PDF the journal annotates
			std::shared_ptr<pp::Document> pdf = document->Journal()->Pdf();
			if (pdf != NULL && !pdf->Path().empty()
				&& BPath(pdf->Path().c_str(), NULL, true)
					== BPath(path.Path(), NULL, true)) {
				(new BAlert(B_TRANSLATE("Export as PDF"), B_TRANSLATE("This "
					"is the PDF the journal annotates. Choose another name "
					"for the export."), B_TRANSLATE("OK"), NULL, NULL,
					B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
				_ShowExportPanel(document);
				break;
			}
			document->ExportPdf(path.Path());
			break;
		}
		case kMsgPrint:
			if (document != NULL)
				document->Print();
			break;
		case kMsgCloseTab:
			_Close(message->GetInt32("tab", fActive));
			break;
		case kMsgTabSelected:
			_Select(message->GetInt32("tab", 0));
			break;

		// Edit
		case kMsgUndo:
			if (canvas != NULL)
				canvas->Undo();
			_UpdateStatus();
			break;
		case kMsgRedo:
			if (canvas != NULL)
				canvas->Redo();
			_UpdateStatus();
			break;
		case B_CUT:
			if (canvas != NULL)
				canvas->Cut();
			break;
		case B_COPY:
			if (canvas != NULL)
				canvas->Copy();
			break;
		case B_PASTE:
			if (canvas != NULL)
				canvas->Paste();
			break;
		case kMsgDelete:
			if (canvas != NULL)
				canvas->DeleteSelection();
			break;
		case B_SELECT_ALL:
			if (canvas != NULL)
				canvas->SelectAll();
			break;
		case kMsgFind:
			_ShowFind(true);
			break;
		case kMsgFindNext:
		case kMsgFindPrevious:
			if (fFindBar->IsHidden())
				_ShowFind(true);
			_Find(message->what == kMsgFindPrevious);
			break;
		case kMsgFindClose:
			_ShowFind(false);
			break;
		case kMsgFindTextChanged:
			// also sent when nothing changed (Enter); only a new query
			// drops the hits
			if (fLastFind != fFindBar->Text()
				|| fLastFindCase != fFindBar->CaseSensitive()) {
				if (document != NULL)
					document->ClearFind();
				fFindBar->SetResult("");
			}
			break;

		// View
		case kMsgFullscreen:
			_SetFullscreen(!fFullscreen);
			break;
		case kMsgShowToolbars:
			if (fToolBars->IsHidden())
				fToolBars->Show();
			else
				fToolBars->Hide();
			Settings::Get().ShowToolbars = !fToolBars->IsHidden();
			break;
		case kMsgToggleSidebar:
			if (document != NULL)
				document->ShowSidePane(!document->IsSidePaneShown());
			break;
		case kMsgZoomIn:
			if (canvas != NULL)
				canvas->ZoomIn();
			break;
		case kMsgZoomOut:
			if (canvas != NULL)
				canvas->ZoomOut();
			break;
		case kMsgZoomSet:
			if (canvas != NULL) {
				canvas->SetZoom(message->GetInt32("mode", kZoomCustom),
					message->GetFloat("zoom", 1));
			}
			break;
		case kMsgZoomSlider:
			if (canvas != NULL) {
				canvas->SetZoom(kZoomCustom, StatusView::SliderZoom(
					message->GetInt32("be:value", 0)));
			}
			break;

		// Navigation
		case kMsgFirstPage:
		case kMsgPreviousPage:
		case kMsgNextPage:
		case kMsgLastPage:
		{
			if (document == NULL)
				break;
			int32 page = document->CurrentPage();
			if (message->what == kMsgFirstPage)
				page = 0;
			else if (message->what == kMsgPreviousPage)
				page--;
			else if (message->what == kMsgNextPage)
				page++;
			else
				page = document->PageCount() - 1;
			canvas->GoToPage(std::max((int32)0,
				std::min(page, document->PageCount() - 1)));
			break;
		}
		case kMsgGoToPage:
			// the menu item and the button put the cursor in the page field
			if (BTextControl* field
					= dynamic_cast<BTextControl*>(FindView("page"))) {
				field->MakeFocus(true);
				field->TextView()->SelectAll();
			}
			break;
		case kMsgPageTyped:
		{
			BTextControl* field = dynamic_cast<BTextControl*>(FindView("page"));
			if (canvas != NULL && field != NULL) {
				int32 page = atoi(field->Text()) - 1;
				canvas->GoToPage(std::max((int32)0,
					std::min(page, document->PageCount() - 1)));
				canvas->MakeFocus(true);
			}
			break;
		}
		case kMsgNextAnnotated:
		case kMsgPreviousAnnotated:
		{
			if (document == NULL)
				break;
			const std::vector<pp::JournalPage>& pages
				= document->Journal()->Pages();
			int32 step = message->what == kMsgNextAnnotated ? 1 : -1;
			for (int32 page = document->CurrentPage() + step;
					page >= 0 && page < (int32)pages.size(); page += step) {
				if (HasElements(pages[page])) {
					canvas->GoToPage(page);
					break;
				}
			}
			break;
		}

		// Journal: the active journal does them
		case kMsgNewPageBefore:
		case kMsgNewPageAfter:
		case kMsgNewPageAtEnd:
		case kMsgDuplicatePage:
		case kMsgDeletePage:
		case kMsgAppendPdfPages:
		case kMsgPaperStyle:
		case kMsgPaperToAllPages:
		case kMsgAddLayerAbove:
		case kMsgAddLayerBelow:
		case kMsgDeleteLayer:
		case kMsgMergeLayerDown:
		case kMsgRenameLayer:
		case kMsgSelectLayer:
		case kMsgPreviousLayer:
		case kMsgNextLayer:
		case kMsgTopLayer:
			if (document != NULL && !document->IsBusy())
				PostMessage(message, document);
			break;
		case kMsgInsertImages:
			if (document != NULL && !document->IsBusy())
				_ShowImagesPanel();
			break;
		case kMsgPaperFormat:
		{
			if (document == NULL)
				break;
			const pp::JournalPage& page
				= document->Journal()->Pages()[document->CurrentPage()];
			(new PaperFormatDialog(this, page.size.width, page.size.height,
				BMessenger(document)))->Show();
			break;
		}
		case kMsgPaperColor:
		{
			if (document == NULL)
				break;
			const pp::JournalPage& page
				= document->Journal()->Pages()[document->CurrentPage()];
			(new ColorDialog(this, B_TRANSLATE("Paper colour"),
				page.background.color, BMessenger(document),
				kMsgPaperColorChosen))->Show();
			break;
		}
		case kMsgRotatePages:
		case kMsgAutoStraighten:
		case kMsgAutoRotate:
		{
			if (document == NULL || document->IsBusy())
				break;
			PagesDialog::mode mode = message->what == kMsgRotatePages
				? PagesDialog::kRotate : message->what == kMsgAutoStraighten
					? PagesDialog::kStraighten : PagesDialog::kAutoRotate;
			(new PagesDialog(this, mode, document->CurrentPage(),
				document->PageCount(), BMessenger(document)))->Show();
			break;
		}
		case kMsgRotateCurrentCW:
		case kMsgRotateCurrentCCW:
		{
			if (document == NULL || document->IsBusy())
				break;
			BMessage run(kMsgRunRotate);
			run.AddInt32("pages", document->CurrentPage());
			run.AddInt32("delta", message->what == kMsgRotateCurrentCW
				? 90 : 270);
			BMessenger(document).SendMessage(&run);
			break;
		}
		case kMsgStraightenPage:
		{
			if (document == NULL || document->IsBusy())
				break;
			BMessage start(kMsgStraightenAngle);
			start.AddInt32("page", document->CurrentPage());
			start.AddFloat("angle", NAN);
			BMessenger(document).SendMessage(&start);
			fStatus->SetText(B_TRANSLATE("Move the slider until the text is "
				"level, or drag along a line with the Straighten tool."));
			break;
		}
		case kMsgOcrPages:
			if (document == NULL || document->IsBusy())
				break;
			(new OcrDialog(this, document->CurrentPage(),
				document->PageCount(), BMessenger(document)))->Show();
			break;

		// Tools' dialogs
		case kMsgFillOpacity:
			(new OpacityDialog(this, Settings::Get().FillAlpha,
				BMessenger(this)))->Show();
			break;
		case kMsgCustomColor:
			(new ColorDialog(this, B_TRANSLATE("Custom colour"),
				Settings::Get().CustomColor, BMessenger(this),
				kMsgCustomColorChosen))->Show();
			_UpdateTools();
			break;
		case kMsgTextFont:
			(new FontDialog(this, Settings::Get().Font,
				Settings::Get().FontSize, BMessenger(this)))->Show();
			break;

		case kMsgWebsite:
		{
			const char* args[] = {kWebsite, NULL};
			be_roster->Launch("application/x-vnd.Be.URL.https", 1, args);
			break;
		}

		// notifications from the journals
		case kMsgOpenJournal:
		{
			// a recognised copy (the OCR dialog's "Create a new document")
			pp::Journal* journal = NULL;
			if (message->FindPointer("journal", (void**)&journal) != B_OK
				|| journal == NULL)
				break;
			_AddDocument(new DocumentView(
				std::unique_ptr<pp::Journal>(journal),
				message->GetString("title", B_TRANSLATE("Untitled"))));
			fStatus->SetText(message->GetString("text", ""));
			break;
		}
		case kMsgDocumentChanged:
		case kMsgSearchDone:
		case kMsgStatusText:
		{
			DocumentView* source = NULL;
			message->FindPointer("source", (void**)&source);
			if (source != document)
				break;
			if (message->what == kMsgStatusText)
				fStatus->SetText(message->GetString("text", ""));
			else if (message->what == kMsgSearchDone) {
				BString result;
				if (document->IsSearching())
					result = B_TRANSLATE("Searching…");
				else if (document->HitCount() == 0)
					result = B_TRANSLATE("Not found");
				else {
					result.SetToFormat(B_TRANSLATE("%d of %d"),
						(int)document->CurrentHit() + 1,
						(int)document->HitCount());
				}
				fFindBar->SetResult(result);
			}
			_UpdateStatus();
			_UpdateTitle();
			break;
		}
		default:
			BWindow::MessageReceived(message);
	}
}


// #pragma mark - Files


void
MainWindow::_OpenRefs(BMessage* message)
{
	std::vector<entry_ref> images;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (IsJournal(ref) || IsPdf(ref))
			_Open(ref);
		else if (IsImage(ref))
			images.push_back(ref);
		else {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" is neither a journal, a PDF "
				"document nor an image."), LeafName(ref).String());
			(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL,
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
		}
	}
	if (!images.empty())
		_NewFromImages(images);
}


void
MainWindow::_Open(const entry_ref& ref)
{
	BPath path(&ref);
	// already open: show it
	for (int32 i = 0; i < (int32)fDocuments.size(); i++) {
		pp::Journal* journal = fDocuments[i]->Journal();
		if (journal->Path() == path.Path() || (journal->Path().empty()
				&& journal->Pdf() != NULL
				&& journal->Pdf()->Path() == path.Path())) {
			_Select(i);
			return;
		}
	}

	std::unique_ptr<pp::Journal> journal;
	pp::Status status;
	if (IsJournal(ref)) {
		status = pp::Journal::Load(path.Path(), &journal);
		if (status.Code() == pp::kStatusNotFound) {
			// the journal is there, so its background PDF isn't
			// shortcut: no way to point Load() at a PDF found elsewhere
			// yet (docs/ui.md); the user moves it back instead
			BString text;
			text.SetToFormat(B_TRANSLATE("The PDF that \"%s\" annotates "
				"could not be found.\n\n%s\n\nPut the PDF back where it was, "
				"or next to the journal, and open the journal again."),
				path.Leaf(), status.Message().c_str());
			(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL,
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
			return;
		}
	} else {
		std::unique_ptr<pp::Document> document;
		status = pp::Document::Open(path.Path(), &document);
		if (status.Code() == pp::kStatusNeedsPassword) {
			status = pp::Status(pp::kStatusUnsupported, B_TRANSLATE("This "
				"document is protected by a password. PowerPage cannot open "
				"protected documents yet."));
		}
		if (status.Ok()) {
			status = pp::Journal::FromPdf(
				std::shared_ptr<pp::Document>(document.release()), &journal);
		}
	}
	if (!status.Ok()) {
		BString text;
		text.SetToFormat(B_TRANSLATE("Could not open \"%s\".\n\n%s"),
			path.Leaf(), status.Message().c_str());
		(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT))->Go(NULL);
		return;
	}
	be_roster->AddToRecentDocuments(&ref, kAppSignature);
	Settings& settings = Settings::Get();
	settings.Lock();
	BPath parent;
	if (path.GetParent(&parent) == B_OK)
		settings.LastFolder = parent.Path();
	settings.Unlock();

	_AddDocument(new DocumentView(std::move(journal), path.Leaf()));
}


static BString
UntitledName()
{
	static int32 sUntitled = 0;
	BString title = B_TRANSLATE("Untitled");
	if (++sUntitled > 1)
		title << " " << sUntitled;
	return title;
}


void
MainWindow::_NewJournal()
{
	std::unique_ptr<pp::Journal> journal(new pp::Journal());
	_AddDocument(new DocumentView(std::move(journal), UntitledName()));
}


void
MainWindow::_NewFromImages(const std::vector<entry_ref>& refs)
{
	// scans: a PDF of them to annotate, so that they can be straightened
	// and recognised
	std::vector<std::string> paths;
	for (const entry_ref& ref : refs)
		paths.push_back(BPath(&ref).Path());
	std::unique_ptr<pp::Document> document;
	pp::Status status = pp::Document::CreateFromImages(paths, &document);
	std::unique_ptr<pp::Journal> journal;
	if (status.Ok()) {
		status = pp::Journal::FromPdf(
			std::shared_ptr<pp::Document>(document.release()), &journal);
	}
	if (!status.Ok()) {
		(new BAlert(B_TRANSLATE("Open"), status.Message().c_str(),
			B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT))
			->Go(NULL);
		return;
	}
	_AddDocument(new DocumentView(std::move(journal), UntitledName()));
}


void
MainWindow::_AddDocument(DocumentView* view)
{
	view->Canvas()->SetToolSettings(_ToolSettings());
	fDocuments.push_back(view);
	fCards->AddView(view);
	fTabBar->AddTab(view->Title());
	if (fTabBar->IsHidden())
		fTabBar->Show();
	_Select(fDocuments.size() - 1);
}


void
MainWindow::_Select(int32 index)
{
	if (index < 0 || index >= (int32)fDocuments.size()) {
		fActive = -1;
		fCards->SetVisibleItem((int32)0);
		_UpdateTitle();
		_UpdateStatus();
		return;
	}
	fActive = index;
	fCards->SetVisibleItem(index + 1);
	fTabBar->Select(index);
	fDocuments[index]->Canvas()->MakeFocus(true);
	fStatus->SetText("");
	if (!fFindBar->IsHidden()) {
		fFindBar->SetResult("");
		fDocuments[index]->ClearFind();
	}
	_UpdateTitle();
	_UpdateStatus();
}


bool
MainWindow::_ConfirmClose(DocumentView* view)
{
	// a text box being typed in counts as a change
	view->Canvas()->EndTextEdit();
	if (!view->Journal()->IsModified())
		return true;
	BString text;
	text.SetToFormat(B_TRANSLATE("Save changes to \"%s\" before closing?"),
		view->Title().String() + (view->Title().StartsWith("*") ? 1 : 0));
	BAlert* alert = new BAlert(B_TRANSLATE("Close"), text,
		B_TRANSLATE("Cancel"), B_TRANSLATE("Don't save"), B_TRANSLATE("Save"),
		B_WIDTH_AS_USUAL, B_OFFSET_SPACING, B_WARNING_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	int32 choice = alert->Go();
	if (choice == 0)
		return false;
	if (choice == 1)
		return true;
	if (view->Journal()->Path().empty()) {
		// never saved: Save as first, then close it from the menu
		_ShowSavePanel(view);
		return false;
	}
	return view->Save(NULL) == B_OK;
}


bool
MainWindow::_Close(int32 index)
{
	if (index < 0 || index >= (int32)fDocuments.size())
		return true;
	DocumentView* view = fDocuments[index];
	if (view->IsBusy()) {
		(new BAlert(B_TRANSLATE("Close"), B_TRANSLATE("Wait until the "
			"journal's current task has finished, or cancel it."),
			B_TRANSLATE("OK")))->Go(NULL);
		return false;
	}
	if (index != fActive)
		_Select(index);
	if (!_ConfirmClose(view))
		return false;

	fCards->RemoveView(view);
	view->RemoveSelf();
	delete view;
	fDocuments.erase(fDocuments.begin() + index);
	fTabBar->RemoveTab(index);
	if (fDocuments.empty())
		fTabBar->Hide();
	_Select(std::min(index, (int32)fDocuments.size() - 1));
	return true;
}


// The folder of the journal, or of the PDF it annotates
static bool
DocumentFolder(DocumentView* document, BPath* _folder)
{
	pp::Journal* journal = document->Journal();
	std::string file = !journal->Path().empty() ? journal->Path()
		: journal->Pdf() != NULL ? journal->Pdf()->Path() : std::string();
	return !file.empty() && BPath(file.c_str()).GetParent(_folder) == B_OK;
}


// The panel's journal, if it is still open and free to save or export
DocumentView*
MainWindow::_PanelDocument(BMessage* message) const
{
	DocumentView* document = NULL;
	message->FindPointer("document", (void**)&document);
	if (std::find(fDocuments.begin(), fDocuments.end(), document)
			== fDocuments.end() || document->IsBusy())
		return NULL;
	return document;
}


void
MainWindow::_ShowSavePanel(DocumentView* document)
{
	if (fSavePanel == NULL) {
		fSavePanel = new BFilePanel(B_SAVE_PANEL, new BMessenger(this), NULL,
			0, false);
	}
	// the panel isn't modal: its reply names the journal it is for
	BMessage message(kMsgSavePanelDone);
	message.AddPointer("document", document);
	fSavePanel->SetMessage(&message);
	BPath folder;
	if (DocumentFolder(document, &folder))
		fSavePanel->SetPanelDirectory(folder.Path());
	BString name = document->BaseName();
	name << ".xopp";
	fSavePanel->SetSaveText(name);
	fSavePanel->Window()->SetTitle(B_TRANSLATE("Save as"));
	fSavePanel->Show();
}


void
MainWindow::_ShowExportPanel(DocumentView* document)
{
	if (fExportPanel == NULL) {
		fExportPanel = new BFilePanel(B_SAVE_PANEL, new BMessenger(this),
			NULL, 0, false);
	}
	BMessage message(kMsgExportPanelDone);
	message.AddPointer("document", document);
	fExportPanel->SetMessage(&message);
	BPath folder;
	if (DocumentFolder(document, &folder))
		fExportPanel->SetPanelDirectory(folder.Path());
	// Xournal++'s default name
	BString name = document->BaseName();
	name << "_annotated.pdf";
	fExportPanel->SetSaveText(name);
	fExportPanel->Window()->SetTitle(B_TRANSLATE("Export as PDF"));
	fExportPanel->Show();
}


void
MainWindow::_ShowImagesPanel()
{
	if (fImagesPanel == NULL) {
		fImagesPanel = new BFilePanel(B_OPEN_PANEL, new BMessenger(this),
			NULL, B_FILE_NODE, true, NULL, NULL, false, true);
		BMessage message(kMsgImagesPanelDone);
		fImagesPanel->SetMessage(&message);
	}
	fImagesPanel->Window()->SetTitle(B_TRANSLATE("Insert images as pages"));
	fImagesPanel->Show();
}


void
MainWindow::_HandleDrop(BMessage* message)
{
	std::vector<entry_ref> documents;
	std::vector<BString> images;
	std::vector<entry_ref> imageRefs;
	entry_ref ref;
	for (int32 i = 0; message->FindRef("refs", i, &ref) == B_OK; i++) {
		if (IsJournal(ref) || IsPdf(ref))
			documents.push_back(ref);
		else if (IsImage(ref)) {
			images.push_back(BPath(&ref).Path());
			imageRefs.push_back(ref);
		}
	}
	for (const entry_ref& document : documents)
		_Open(document);
	if (images.empty())
		return;

	// images dropped on the pages become image elements on the current
	// page; on the sidebar or the bars, pages after the current one; with
	// no journal open, a new journal
	DocumentView* document = _Active();
	BPoint where;
	if (document == NULL || !documents.empty() || document->IsBusy()) {
		_NewFromImages(imageRefs);
		return;
	}
	JournalView* canvas = document->Canvas();
	if (message->FindPoint("_drop_point_", &where) == B_OK
		&& canvas->Bounds().Contains(canvas->ConvertFromScreen(where))) {
		// shortcut: centred on the current page, as the canvas can't map a
		// point to a page yet (docs/ui.md)
		document->InsertImages(images);
	} else
		document->InsertImagePages(images, document->CurrentPage() + 1);
}


// #pragma mark - View


void
MainWindow::_SetFullscreen(bool fullscreen)
{
	if (fullscreen == fFullscreen)
		return;
	fFullscreen = fullscreen;
	if (fullscreen) {
		fNormalFrame = Frame();
		BRect screen = BScreen(this).Frame();
		SetLook(B_NO_BORDER_WINDOW_LOOK);
		MoveTo(screen.LeftTop());
		ResizeTo(screen.Width(), screen.Height());
	} else {
		SetLook(B_DOCUMENT_WINDOW_LOOK);
		MoveTo(fNormalFrame.LeftTop());
		ResizeTo(fNormalFrame.Width(), fNormalFrame.Height());
	}
	_UpdateTools();
}


void
MainWindow::_ShowFind(bool show)
{
	if (show) {
		DocumentView* document = _Active();
		if (document == NULL || document->Journal()->Pdf() == NULL)
			return;
		if (fFindBar->IsHidden())
			fFindBar->Show();
		fFindBar->Focus();
	} else {
		if (!fFindBar->IsHidden())
			fFindBar->Hide();
		if (DocumentView* document = _Active()) {
			document->ClearFind();
			document->Canvas()->MakeFocus(true);
		}
	}
}


void
MainWindow::_Find(bool backwards)
{
	DocumentView* document = _Active();
	if (document == NULL)
		return;
	fLastFind = fFindBar->Text();
	fLastFindCase = fFindBar->CaseSensitive();
	document->Find(fLastFind, fLastFindCase, backwards);
}


bool
MainWindow::QuitRequested()
{
	while (!fDocuments.empty()) {
		if (!_Close(fDocuments.size() - 1))
			return false;
	}
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.WindowFrame = fFullscreen ? fNormalFrame : Frame();
	settings.Save();
	settings.Unlock();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}
