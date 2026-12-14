/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_ICONS_H
#define POWERPAGE_ICONS_H

#include <SupportDefs.h>


class BBitmap;


// A toolbar icon from the app's resources ("tb:<name>" vector icons, made
// by tools/make-toolbar-icons.py), size x size pixels. Cached; the caller
// doesn't own it. NULL if there is no such icon.
const BBitmap* ToolbarIcon(const char* name, int32 size);

// Toolbar icon size for the current font size (24 at 12 pt, as
// Xournal++'s).
int32 ToolbarIconSize();


#endif	// POWERPAGE_ICONS_H
