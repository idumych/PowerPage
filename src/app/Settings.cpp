/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "Settings.h"

#include <Directory.h>
#include <File.h>
#include <FindDirectory.h>
#include <Locker.h>
#include <Path.h>

#include <algorithm>

#include "Constants.h"
#include "Engine.h"
#include "JournalView.h"


static BLocker sLock("PowerPage settings");


static status_t
SettingsPath(BPath* path, bool create)
{
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, path, create);
	if (status != B_OK)
		return status;
	path->Append("PowerPage");
	if (create)
		create_directory(path->Path(), 0755);
	return path->Append("settings");
}


Settings::Settings()
	:
	WindowFrame(80, 60, 1080, 760),
	ShowToolbars(true),
	ShowSidePane(true),
	SidePaneWidth(150),
	SidePaneTab(kPanePages),
	ZoomMode(kZoomFitWidth),
	Zoom(1.0f),
	Tool(kToolPen),
	PenColor(0xff3333cc),
	HighlighterColor(0xffffff00),
	TextColor(0xff000000),
	CustomColor(0xff3333cc),
	PenWidth(kWidthMedium),
	HighlighterWidth(kWidthMedium),
	EraserWidth(kWidthMedium),
	PenLineStyle(pp::kLineSolid),
	PenAssist(kAssistNone),
	HighlighterAssist(kAssistNone),
	PenFill(false),
	HighlighterFill(false),
	FillAlpha(128),
	EraserMode(kEraserStandard),
	Font("Sans"),
	FontSize(12),
	OcrLanguages("eng"),
	OcrDpi(0),
	OcrSkipPagesWithText(false),
	OcrDetectSkew(true),
	OcrDetectRotation(true),
	OcrIgnoreExistingText(true),
	OcrIgnoreComments(true),
	OcrIgnoreFormFields(true),
	OcrOutput(pp::kOcrSearchableImage),
	OcrFixPage(true),
	OcrNewDocument(false)
{
}


Settings&
Settings::Get()
{
	static Settings sSettings;
	return sSettings;
}


bool
Settings::Lock()
{
	return sLock.Lock();
}


void
Settings::Unlock()
{
	sLock.Unlock();
}


status_t
Settings::Load()
{
	BPath path;
	status_t status = SettingsPath(&path, false);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage archive;
	status = archive.Unflatten(&file);
	if (status != B_OK)
		return status;

	BRect frame;
	if (archive.FindRect("window frame", &frame) == B_OK && frame.IsValid()
		&& frame.Width() >= 300 && frame.Height() >= 200)
		WindowFrame = frame;
	archive.FindBool("show toolbars", &ShowToolbars);
	archive.FindBool("show side pane", &ShowSidePane);
	archive.FindFloat("side pane width", &SidePaneWidth);
	archive.FindInt32("side pane tab", &SidePaneTab);
	archive.FindInt32("zoom mode", &ZoomMode);
	archive.FindFloat("zoom", &Zoom);
	archive.FindString("ocr languages", &OcrLanguages);
	archive.FindInt32("ocr dpi", &OcrDpi);
	archive.FindBool("ocr skip pages with text", &OcrSkipPagesWithText);
	archive.FindBool("ocr detect skew", &OcrDetectSkew);
	archive.FindBool("ocr detect rotation", &OcrDetectRotation);
	archive.FindBool("ocr ignore existing text", &OcrIgnoreExistingText);
	archive.FindBool("ocr ignore comments", &OcrIgnoreComments);
	archive.FindBool("ocr ignore form fields", &OcrIgnoreFormFields);
	archive.FindInt32("ocr output", &OcrOutput);
	archive.FindBool("ocr fix page", &OcrFixPage);
	archive.FindBool("ocr new document", &OcrNewDocument);
	archive.FindString("last folder", &LastFolder);
	archive.FindInt32("tool", &Tool);
	archive.FindUInt32("pen color", &PenColor);
	archive.FindUInt32("highlighter color", &HighlighterColor);
	archive.FindUInt32("text color", &TextColor);
	archive.FindUInt32("custom color", &CustomColor);
	archive.FindInt32("pen width", &PenWidth);
	archive.FindInt32("highlighter width", &HighlighterWidth);
	archive.FindInt32("eraser width", &EraserWidth);
	archive.FindInt32("pen line style", &PenLineStyle);
	archive.FindInt32("pen assist", &PenAssist);
	archive.FindInt32("highlighter assist", &HighlighterAssist);
	archive.FindBool("pen fill", &PenFill);
	archive.FindBool("highlighter fill", &HighlighterFill);
	archive.FindInt32("fill alpha", &FillAlpha);
	archive.FindInt32("eraser mode", &EraserMode);
	archive.FindString("font", &Font);
	archive.FindFloat("font size", &FontSize);
	SidePaneWidth = std::max(100.0f, std::min(600.0f, SidePaneWidth));
	FontSize = std::max(2.0f, std::min(400.0f, FontSize));
	// a tool this version doesn't have
	if (Tool < kToolPen || Tool > kToolStraighten)
		Tool = kToolPen;
	if (Zoom < 0.05f || Zoom > 32)
		Zoom = 1.0f;
	// before the journals there was an "actual size" mode
	if (ZoomMode < kZoomCustom || ZoomMode > kZoomFitWidth)
		ZoomMode = kZoomFitWidth;
	return B_OK;
}


status_t
Settings::Save()
{
	BMessage archive;
	archive.AddRect("window frame", WindowFrame);
	archive.AddBool("show toolbars", ShowToolbars);
	archive.AddBool("show side pane", ShowSidePane);
	archive.AddFloat("side pane width", SidePaneWidth);
	archive.AddInt32("side pane tab", SidePaneTab);
	archive.AddInt32("zoom mode", ZoomMode);
	archive.AddFloat("zoom", Zoom);
	archive.AddString("ocr languages", OcrLanguages);
	archive.AddInt32("ocr dpi", OcrDpi);
	archive.AddBool("ocr skip pages with text", OcrSkipPagesWithText);
	archive.AddBool("ocr detect skew", OcrDetectSkew);
	archive.AddBool("ocr detect rotation", OcrDetectRotation);
	archive.AddBool("ocr ignore existing text", OcrIgnoreExistingText);
	archive.AddBool("ocr ignore comments", OcrIgnoreComments);
	archive.AddBool("ocr ignore form fields", OcrIgnoreFormFields);
	archive.AddInt32("ocr output", OcrOutput);
	archive.AddBool("ocr fix page", OcrFixPage);
	archive.AddBool("ocr new document", OcrNewDocument);
	archive.AddString("last folder", LastFolder);
	archive.AddInt32("tool", Tool);
	archive.AddUInt32("pen color", PenColor);
	archive.AddUInt32("highlighter color", HighlighterColor);
	archive.AddUInt32("text color", TextColor);
	archive.AddUInt32("custom color", CustomColor);
	archive.AddInt32("pen width", PenWidth);
	archive.AddInt32("highlighter width", HighlighterWidth);
	archive.AddInt32("eraser width", EraserWidth);
	archive.AddInt32("pen line style", PenLineStyle);
	archive.AddInt32("pen assist", PenAssist);
	archive.AddInt32("highlighter assist", HighlighterAssist);
	archive.AddBool("pen fill", PenFill);
	archive.AddBool("highlighter fill", HighlighterFill);
	archive.AddInt32("fill alpha", FillAlpha);
	archive.AddInt32("eraser mode", EraserMode);
	archive.AddString("font", Font);
	archive.AddFloat("font size", FontSize);

	BPath path;
	status_t status = SettingsPath(&path, true);
	if (status != B_OK)
		return status;
	BFile file(path.Path(), B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = file.InitCheck();
	if (status != B_OK)
		return status;
	return archive.Flatten(&file);
}
