/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_CANVAS_GEOMETRY_H
#define POWERPAGE_CANVAS_GEOMETRY_H

// The canvas's pure geometry: paper rulings, pressure widths, dashes,
// drawing-assist shapes, selection handles and the lasso, kept free of
// BeAPI types so `make test` covers them.
//
// Clean-room: paper measurements come from Xournal++ 1.3.8 run as a black
// box (its SVG export of each background style); no Xournal++ code was read.

#include <string>
#include <vector>

#include "Journal.h"


namespace pp {


// #pragma mark - Paper


struct PaperLine {
	PointF a;
	PointF b;
	float width = 0.5f;
	uint32_t color = 0;
};

struct PaperDot {
	PointF center;
	float diameter = 1.5f;
	uint32_t color = 0;
};

struct PaperRuling {
	std::vector<PaperLine> lines;
	std::vector<PaperDot> dots;
};

// A value from a background's "key=value,..." config; false if absent.
bool PaperConfigValue(const std::string& config, const std::string& key,
	float* _value);
// A colour from it ("ff0000", "#ff0000" or "0xff0000"), made opaque.
bool PaperConfigColor(const std::string& config, const std::string& key,
	uint32_t* _color);

// The lines and dots of a paper background, in page coordinates.
// Nothing for plain paper and for PDF and image backgrounds.
void ComputePaperRuling(const Background& background, SizeF size,
	PaperRuling* _ruling);


// #pragma mark - Strokes


// A segment's width for a stylus pressure in [0, 1]: half pressure draws
// the nominal width, a light touch down to a tenth, a hard one double.
float PressureWidth(float nominal, float pressure);

// The pieces of a polyline a dash style leaves visible, each a polyline
// (one piece, the polyline itself, for kLineSolid).
std::vector<std::vector<PointF> > DashPolyline(
	const std::vector<PointF>& points, LineStyle style);

enum AssistShape {
	kShapeLine = 0,
	kShapeRectangle,
	kShapeEllipse,
	kShapeArrow,
	kShapeDoubleArrow
};

// The points of an assist shape dragged from start to end. fromCenter:
// start is the centre (rectangle, ellipse); square: equal sides
// (rectangle, ellipse) or a multiple of 15 degrees (lines, arrows).
// headSize: the arrowheads' length.
std::vector<PointF> AssistShapePoints(AssistShape shape, PointF start,
	PointF end, bool fromCenter, bool square, float headSize);


// #pragma mark - Selection


enum SelectionHandle {
	kHandleNone = -1,
	kHandleTopLeft = 0,
	kHandleTop,
	kHandleTopRight,
	kHandleRight,
	kHandleBottomRight,
	kHandleBottom,
	kHandleBottomLeft,
	kHandleLeft
};

// The centre of a handle on a box's outline.
PointF HandlePosition(const RectF& box, int handle);
// The handle within radius of point (corners first), or kHandleNone.
int HandleAt(const RectF& box, PointF point, float radius);
// The box after dragging a handle by delta; never smaller than minSize,
// and never turned inside out.
RectF ResizeBox(const RectF& box, int handle, PointF delta, float minSize);
// The offset and scale that take from onto to, for TransformElement().
void BoxTransform(const RectF& from, const RectF& to, PointF* _offset,
	PointF* _scale);

// Even-odd rule; the polygon is closed implicitly.
bool PointInPolygon(const std::vector<PointF>& polygon, PointF point);


}	// namespace pp


#endif	// POWERPAGE_CANVAS_GEOMETRY_H
