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

#include "Constants.h"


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
	ShowSidePane(true),
	SidePaneWidth(200),
	SidePaneTab(0),
	ZoomMode(kZoomFitWidth),
	Zoom(1.0f),
	OcrLanguages("eng"),
	OcrDpi(300),
	OcrStraightenFirst(true),
	OcrSkipPagesWithText(true)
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
	archive.FindBool("show side pane", &ShowSidePane);
	archive.FindFloat("side pane width", &SidePaneWidth);
	archive.FindInt32("side pane tab", &SidePaneTab);
	archive.FindInt32("zoom mode", &ZoomMode);
	archive.FindFloat("zoom", &Zoom);
	archive.FindString("ocr languages", &OcrLanguages);
	archive.FindInt32("ocr dpi", &OcrDpi);
	archive.FindBool("ocr straighten first", &OcrStraightenFirst);
	archive.FindBool("ocr skip pages with text", &OcrSkipPagesWithText);
	archive.FindString("last folder", &LastFolder);
	if (Zoom < 0.05f || Zoom > 32)
		Zoom = 1.0f;
	return B_OK;
}


status_t
Settings::Save()
{
	BMessage archive;
	archive.AddRect("window frame", WindowFrame);
	archive.AddBool("show side pane", ShowSidePane);
	archive.AddFloat("side pane width", SidePaneWidth);
	archive.AddInt32("side pane tab", SidePaneTab);
	archive.AddInt32("zoom mode", ZoomMode);
	archive.AddFloat("zoom", Zoom);
	archive.AddString("ocr languages", OcrLanguages);
	archive.AddInt32("ocr dpi", OcrDpi);
	archive.AddBool("ocr straighten first", OcrStraightenFirst);
	archive.AddBool("ocr skip pages with text", OcrSkipPagesWithText);
	archive.AddString("last folder", LastFolder);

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
