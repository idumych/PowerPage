/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_SETTINGS_H
#define POWERPAGE_SETTINGS_H

#include <Message.h>
#include <Rect.h>
#include <String.h>


// The app's settings, a flattened BMessage in
// B_USER_SETTINGS_DIRECTORY/PowerPage/settings. Access from any thread
// through Settings::Get(), under its lock.
class Settings {
public:
	static	Settings&			Get();

			bool				Lock();
			void				Unlock();

			status_t			Load();
			status_t			Save();

			BRect				WindowFrame;
			bool				ShowSidePane;
			float				SidePaneWidth;
			int32				SidePaneTab;
			int32				ZoomMode;
			float				Zoom;
			BString				OcrLanguages;	// "eng+deu"
			int32				OcrDpi;
			bool				OcrStraightenFirst;
			bool				OcrSkipPagesWithText;
			BString				LastFolder;

private:
								Settings();
};


#endif	// POWERPAGE_SETTINGS_H
