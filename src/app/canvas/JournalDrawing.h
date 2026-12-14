/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_JOURNAL_DRAWING_H
#define POWERPAGE_JOURNAL_DRAWING_H

// Drawing a journal page's paper and elements into a BView (private to the
// canvas). Page coordinates map to view coordinates as origin + p * scale.
//
// Clean-room: drawn to match Xournal++'s screenshots and its SVG export
// run as a black box; no Xournal++ code was read.

#include <Font.h>
#include <GraphicsDefs.h>
#include <Rect.h>

#include <memory>
#include <string>

#include "Journal.h"


class BBitmap;
class BView;


rgb_color ColorFromARGB(uint32 color);

// The paper colour, an image background and the ruling. PDF backgrounds
// get only their white; the caller draws the render over it.
void DrawPaperBackground(BView* view, const pp::JournalPage& page,
	float scale, BPoint origin, BRect updateRect);
// The visible layers' elements that reach into updateRect.
void DrawPageElements(BView* view, const pp::JournalPage& page, float scale,
	BPoint origin, BRect updateRect);
void DrawElement(BView* view, const pp::Element& element, float scale,
	BPoint origin);

// A text element's font at scale; the family is the element's if it is
// installed, else the system's plain font ("Sans") or fixed one.
BFont TextFont(const pp::TextElement& text, float scale);
// Bounds as drawn: text measured with its font, everything else from
// pp::ElementBounds().
pp::RectF MeasuredBounds(const pp::Element& element);

// A PNG decoded through the Translation Kit, cached; NULL if it can't be.
std::shared_ptr<BBitmap> DecodedImage(const std::string& png);


#endif	// POWERPAGE_JOURNAL_DRAWING_H
