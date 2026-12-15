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
			bool				ShowToolbars;
			bool				ShowSidePane;
			float				SidePaneWidth;
			int32				SidePaneTab;
			int32				ZoomMode;
			float				Zoom;

	// Tools: each drawing tool keeps its own colour and thickness, as in
	// Xournal++. Colours 0xAARRGGBB, thicknesses width_level.
			int32				Tool;
			uint32				PenColor;
			uint32				HighlighterColor;
			uint32				TextColor;
			uint32				CustomColor;	// the palette's last swatch
			int32				PenWidth;
			int32				HighlighterWidth;
			int32				EraserWidth;
			int32				PenLineStyle;
			int32				PenAssist;
			int32				HighlighterAssist;
			bool				PenFill;
			bool				HighlighterFill;
			int32				FillAlpha;
			int32				EraserMode;
			BString				Font;
			float				FontSize;

	// The OCR dialog's last choices (pp::OcrOptions)
			BString				OcrLanguages;	// "eng+deu"
			int32				OcrDpi;			// 0 = automatic
			bool				OcrSkipPagesWithText;
			bool				OcrDetectSkew;
			bool				OcrDetectRotation;
			bool				OcrIgnoreExistingText;
			bool				OcrIgnoreComments;
			bool				OcrIgnoreFormFields;
			int32				OcrOutput;		// pp::OcrOutput
			bool				OcrFixPage;
			bool				OcrNewDocument;
			BString				LastFolder;

private:
								Settings();
};


#endif	// POWERPAGE_SETTINGS_H
