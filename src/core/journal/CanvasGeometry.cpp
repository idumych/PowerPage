/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Clean-room: paper measurements from Xournal++ 1.3.8's SVG export, run as
// a black box; no Xournal++ code was read.

#include "CanvasGeometry.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>


namespace pp {


// Measured defaults (points, 0xAARRGGBB)
static const float kRuledSpacing = 24;
static const float kRuledTop = 80;
static const float kRuledBottom = 56;		// no line closer to the bottom
static const float kLinedMargin = 72;
static const uint32_t kRuledColor = 0xff40a0ff;
static const uint32_t kMarginColor = 0xffff0080;
static const float kStaffLineSpacing = 5;
static const float kStaffPitch = 62.5f;
static const float kStaffMargin = 50;
static const float kGridSpacing = 14.17f;	// 5 mm
static const uint32_t kGridColor = 0xffbdbdbd;
static const float kDotDiameter = 1.5f;


// #pragma mark - Paper


static bool
FindConfigValue(const std::string& config, const std::string& key,
	std::string* _value)
{
	size_t start = 0;
	while (start <= config.size()) {
		size_t end = config.find(',', start);
		if (end == std::string::npos)
			end = config.size();
		std::string item = config.substr(start, end - start);
		size_t equals = item.find('=');
		if (equals != std::string::npos) {
			std::string name = item.substr(0, equals);
			name.erase(0, name.find_first_not_of(" \t"));
			name.erase(name.find_last_not_of(" \t") + 1);
			if (name == key) {
				*_value = item.substr(equals + 1);
				_value->erase(0, _value->find_first_not_of(" \t"));
				_value->erase(_value->find_last_not_of(" \t") + 1);
				return true;
			}
		}
		start = end + 1;
	}
	return false;
}


bool
PaperConfigValue(const std::string& config, const std::string& key,
	float* _value)
{
	std::string text;
	if (!FindConfigValue(config, key, &text) || text.empty())
		return false;
	char* end = NULL;
	float value = strtof(text.c_str(), &end);
	if (end == text.c_str() || !std::isfinite(value))
		return false;
	*_value = value;
	return true;
}


bool
PaperConfigColor(const std::string& config, const std::string& key,
	uint32_t* _color)
{
	std::string text;
	if (!FindConfigValue(config, key, &text))
		return false;
	if (!text.empty() && text[0] == '#')
		text.erase(0, 1);
	else if (text.size() > 2 && text[0] == '0'
		&& (text[1] == 'x' || text[1] == 'X'))
		text.erase(0, 2);
	if (text.size() != 6 && text.size() != 8)
		return false;
	char* end = NULL;
	unsigned long value = strtoul(text.c_str(), &end, 16);
	if (*end != '\0')
		return false;
	// eight digits are RRGGBBAA, as .xopp writes colours
	if (text.size() == 8)
		value >>= 8;
	*_color = 0xff000000 | (uint32_t)(value & 0xffffff);
	return true;
}


// Cuts the infinite line through p with direction d to the box; false if
// it misses.
static bool
ClipLine(PointF p, PointF d, const RectF& box, PaperLine* _line)
{
	float t0 = -1e9f;
	float t1 = 1e9f;
	const float pv[2] = {p.x, p.y};
	const float dv[2] = {d.x, d.y};
	const float lo[2] = {box.left, box.top};
	const float hi[2] = {box.right, box.bottom};
	for (int axis = 0; axis < 2; axis++) {
		if (fabsf(dv[axis]) < 1e-9f) {
			if (pv[axis] < lo[axis] || pv[axis] > hi[axis])
				return false;
			continue;
		}
		float a = (lo[axis] - pv[axis]) / dv[axis];
		float b = (hi[axis] - pv[axis]) / dv[axis];
		t0 = std::max(t0, std::min(a, b));
		t1 = std::min(t1, std::max(a, b));
	}
	if (t1 - t0 < 1e-3f)
		return false;
	_line->a = PointF{p.x + d.x * t0, p.y + d.y * t0};
	_line->b = PointF{p.x + d.x * t1, p.y + d.y * t1};
	return true;
}


// Grid positions along one axis: multiples of spacing inside the margins,
// and the range the crossing lines span.
static void
GridAxis(float length, float spacing, float margin, bool roundMargin,
	std::vector<float>* _positions, float* _from, float* _to)
{
	float from = margin;
	float to = length - margin;
	if (roundMargin) {
		from = ceilf(margin / spacing - 1e-4f) * spacing;
		to = floorf((length - margin) / spacing + 1e-4f) * spacing;
	}
	if (margin <= 0) {
		from = 0;
		to = length;
	}
	*_from = from;
	*_to = to;
	_positions->clear();
	for (int k = std::max(1, (int)ceilf(from / spacing - 1e-4f));; k++) {
		float position = k * spacing;
		if (position > to + 1e-3f || (margin <= 0 && position >= length))
			break;
		_positions->push_back(position);
	}
}


void
ComputePaperRuling(const Background& background, SizeF size,
	PaperRuling* _ruling)
{
	_ruling->lines.clear();
	_ruling->dots.clear();
	if (background.kind != kBackgroundPaper)
		return;
	const std::string& config = background.config;
	float w = size.width;
	float h = size.height;

	float spacing = 0;
	float width = 0;
	float margin = 0;
	float bold = 0;
	float boldWidth = 0;
	float round = 0;
	uint32_t color = 0;
	uint32_t color2 = kMarginColor;
	PaperConfigColor(config, "f2", &color2);

	auto add = [&](float x1, float y1, float x2, float y2, float lineWidth,
		uint32_t lineColor) {
		PaperLine line;
		line.a = PointF{x1, y1};
		line.b = PointF{x2, y2};
		line.width = lineWidth;
		line.color = lineColor;
		_ruling->lines.push_back(line);
	};
	auto read = [&](float defaultSpacing, float defaultWidth,
		uint32_t defaultColor) {
		spacing = defaultSpacing;
		width = defaultWidth;
		color = defaultColor;
		if (PaperConfigValue(config, "r1", &spacing) && spacing < 1)
			spacing = defaultSpacing;
		if (PaperConfigValue(config, "lw", &width) && width <= 0)
			width = defaultWidth;
		PaperConfigColor(config, "f1", &color);
	};

	switch (background.style) {
		case kPaperPlain:
			break;

		case kPaperRuled:
		case kPaperLined:
		{
			read(kRuledSpacing, 0.5f, kRuledColor);
			for (float y = kRuledTop; y < h - kRuledBottom; y += spacing)
				add(0, y, w, y, width, color);
			if (background.style == kPaperLined) {
				margin = kLinedMargin;
				PaperConfigValue(config, "m1", &margin);
				float x = margin < 0 ? w + margin : margin;
				add(x, 0, x, h, width, color2);
			}
			break;
		}

		case kPaperStaves:
		{
			read(kStaffLineSpacing, 0.5f, 0xff000000);
			margin = kStaffMargin;
			PaperConfigValue(config, "m1", &margin);
			float left = margin;
			float right = w - margin;
			float staff = 4 * spacing;
			for (float top = kRuledTop; top + staff <= h - kStaffMargin;
					top += kStaffPitch) {
				for (int i = 0; i < 5; i++)
					add(left, top + i * spacing, right, top + i * spacing,
						width, color);
				add(left, top, left, top + staff, width, color);
				add(right, top, right, top + staff, width, color);
			}
			break;
		}

		case kPaperGraph:
		case kPaperDotted:
		{
			bool dotted = background.style == kPaperDotted;
			read(kGridSpacing, dotted ? kDotDiameter : 0.5f, kGridColor);
			PaperConfigValue(config, "m1", &margin);
			margin = fabsf(margin);
			PaperConfigValue(config, "rm", &round);
			PaperConfigValue(config, "bli", &bold);
			boldWidth = width * 2;
			if (PaperConfigValue(config, "blw", &boldWidth) && boldWidth <= 0)
				boldWidth = width * 2;
			std::vector<float> xs;
			std::vector<float> ys;
			float x1, x2, y1, y2;
			GridAxis(w, spacing, margin, round != 0, &xs, &x1, &x2);
			GridAxis(h, spacing, margin, round != 0, &ys, &y1, &y2);
			if (dotted) {
				for (float x : xs) {
					for (float y : ys) {
						PaperDot dot;
						dot.center = PointF{x, y};
						dot.diameter = width;
						dot.color = color;
						_ruling->dots.push_back(dot);
					}
				}
				break;
			}
			int interval = (int)bold;
			auto isBold = [&](float position) {
				return interval > 0
					&& (int)lroundf(position / spacing) % interval == 0;
			};
			// the thin lines first, so bold ones cross over them
			for (int pass = 0; pass < 2; pass++) {
				for (float x : xs) {
					if (isBold(x) == (pass == 1))
						add(x, y1, x, y2, pass ? boldWidth : width, color);
				}
				for (float y : ys) {
					if (isBold(y) == (pass == 1))
						add(x1, y, x2, y, pass ? boldWidth : width, color);
				}
			}
			break;
		}

		case kPaperIsoDotted:
		case kPaperIsoGraph:
		{
			bool dotted = background.style == kPaperIsoDotted;
			read(kGridSpacing, dotted ? kDotDiameter : 1.0f, kGridColor);
			float side = spacing;
			float step = side * sqrtf(3) / 2;
			// whole triangles, centred, at least a side from the edges
			int columns = std::max(0, (int)floorf((w - 2 * side) / step));
			int rows = std::max(0, (int)floorf((h - 2 * side) / side));
			float x0 = (w - columns * step) / 2;
			float y0 = (h - rows * side) / 2;
			RectF box{x0, y0, x0 + columns * step, y0 + rows * side};
			if (dotted) {
				for (int i = 0; i <= columns; i++) {
					bool offset = i % 2 == 0;
					for (int j = 0; j <= rows - (offset ? 1 : 0); j++) {
						PaperDot dot;
						dot.center = PointF{x0 + i * step,
							y0 + j * side + (offset ? side / 2 : 0)};
						dot.diameter = width;
						dot.color = color;
						_ruling->dots.push_back(dot);
					}
				}
				break;
			}
			add(box.left, box.top, box.right, box.top, width, color);
			add(box.left, box.bottom, box.right, box.bottom, width, color);
			for (int i = 0; i <= columns; i++) {
				float x = x0 + i * step;
				add(x, box.top, x, box.bottom, width, color);
			}
			// the diagonals at 30 degrees pass through the lattice points,
			// which lie half a side apart on the left edge
			float rise = (side / 2) / step;
			float reach = columns * step * rise;
			for (int sign = -1; sign <= 1; sign += 2) {
				for (float c = y0 + side / 2 - ceilf(reach / side) * side;
						c < box.bottom + reach + side; c += side) {
					PaperLine line;
					if (ClipLine(PointF{x0, c}, PointF{1, sign * rise}, box,
							&line)) {
						line.width = width;
						line.color = color;
						_ruling->lines.push_back(line);
					}
				}
			}
			break;
		}
	}
}


// #pragma mark - Strokes


float
PressureWidth(float nominal, float pressure)
{
	if (!std::isfinite(pressure))
		return nominal;
	return nominal * std::max(0.1f, std::min(2 * pressure, 2.0f));
}


std::vector<std::vector<PointF> >
DashPolyline(const std::vector<PointF>& points, LineStyle style)
{
	// on/off lengths in points, as Xournal++'s export shows them; the
	// same at every width
	static const float kDash[] = {6, 3};
	static const float kDot[] = {0.5f, 3};
	static const float kDashDot[] = {6, 3, 0.5f, 3};
	const float* pattern = NULL;
	int count = 0;
	switch (style) {
		case kLineDash: pattern = kDash; count = 2; break;
		case kLineDot: pattern = kDot; count = 2; break;
		case kLineDashDot: pattern = kDashDot; count = 4; break;
		default: break;
	}
	std::vector<std::vector<PointF> > pieces;
	if (pattern == NULL || points.size() < 2) {
		pieces.push_back(points);
		return pieces;
	}

	int index = 0;
	float left = pattern[0];		// of the current dash or gap
	bool on = true;
	std::vector<PointF> piece{points[0]};
	for (size_t i = 1; i < points.size(); i++) {
		PointF a = points[i - 1];
		PointF b = points[i];
		float length = hypotf(b.x - a.x, b.y - a.y);
		float done = 0;
		while (length - done > left) {
			done += left;
			float t = done / length;
			PointF p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
			if (on) {
				piece.push_back(p);
				pieces.push_back(piece);
				piece.clear();
			} else
				piece.push_back(p);
			on = !on;
			index = (index + 1) % count;
			left = pattern[index];
		}
		left -= length - done;
		if (on)
			piece.push_back(b);
	}
	if (on && piece.size() >= 2)
		pieces.push_back(piece);
	return pieces;
}


static PointF
SnapAngle(PointF start, PointF end)
{
	float dx = end.x - start.x;
	float dy = end.y - start.y;
	float length = hypotf(dx, dy);
	float step = (float)M_PI / 12;
	float angle = roundf(atan2f(dy, dx) / step) * step;
	return PointF{start.x + length * cosf(angle),
		start.y + length * sinf(angle)};
}


static void
AddHead(std::vector<PointF>& points, PointF tail, PointF tip, float size)
{
	float angle = atan2f(tip.y - tail.y, tip.x - tail.x);
	float spread = (float)M_PI / 6;
	PointF left{tip.x - size * cosf(angle - spread),
		tip.y - size * sinf(angle - spread)};
	PointF right{tip.x - size * cosf(angle + spread),
		tip.y - size * sinf(angle + spread)};
	points.push_back(left);
	points.push_back(tip);
	points.push_back(right);
}


std::vector<PointF>
AssistShapePoints(AssistShape shape, PointF start, PointF end,
	bool fromCenter, bool square, float headSize)
{
	std::vector<PointF> points;
	if (shape == kShapeLine || shape == kShapeArrow
		|| shape == kShapeDoubleArrow) {
		if (square)
			end = SnapAngle(start, end);
		// one polyline: the heads are drawn out and back from their tips
		if (shape == kShapeDoubleArrow)
			AddHead(points, end, start, headSize);
		points.push_back(start);
		points.push_back(end);
		if (shape != kShapeLine)
			AddHead(points, start, end, headSize);
		return points;
	}

	float dx = end.x - start.x;
	float dy = end.y - start.y;
	if (square) {
		float side = std::max(fabsf(dx), fabsf(dy));
		dx = dx < 0 ? -side : side;
		dy = dy < 0 ? -side : side;
	}
	PointF center = fromCenter ? start
		: PointF{start.x + dx / 2, start.y + dy / 2};
	float rx = fromCenter ? fabsf(dx) : fabsf(dx) / 2;
	float ry = fromCenter ? fabsf(dy) : fabsf(dy) / 2;

	if (shape == kShapeRectangle) {
		points.push_back(PointF{center.x - rx, center.y - ry});
		points.push_back(PointF{center.x + rx, center.y - ry});
		points.push_back(PointF{center.x + rx, center.y + ry});
		points.push_back(PointF{center.x - rx, center.y + ry});
		points.push_back(points[0]);
		return points;
	}

	// ellipse: enough points that it looks round at any zoom we offer
	const int kSteps = 72;
	for (int i = 0; i <= kSteps; i++) {
		float angle = 2 * (float)M_PI * (i % kSteps) / kSteps;
		points.push_back(PointF{center.x + rx * cosf(angle),
			center.y + ry * sinf(angle)});
	}
	return points;
}


// #pragma mark - Selection


PointF
HandlePosition(const RectF& box, int handle)
{
	float cx = (box.left + box.right) / 2;
	float cy = (box.top + box.bottom) / 2;
	switch (handle) {
		case kHandleTopLeft: return PointF{box.left, box.top};
		case kHandleTop: return PointF{cx, box.top};
		case kHandleTopRight: return PointF{box.right, box.top};
		case kHandleRight: return PointF{box.right, cy};
		case kHandleBottomRight: return PointF{box.right, box.bottom};
		case kHandleBottom: return PointF{cx, box.bottom};
		case kHandleBottomLeft: return PointF{box.left, box.bottom};
		case kHandleLeft: return PointF{box.left, cy};
	}
	return PointF{cx, cy};
}


int
HandleAt(const RectF& box, PointF point, float radius)
{
	// corners win where handles overlap on a small box
	static const int kOrder[] = {kHandleTopLeft, kHandleTopRight,
		kHandleBottomRight, kHandleBottomLeft, kHandleTop, kHandleRight,
		kHandleBottom, kHandleLeft};
	for (int handle : kOrder) {
		PointF center = HandlePosition(box, handle);
		if (fabsf(point.x - center.x) <= radius
			&& fabsf(point.y - center.y) <= radius)
			return handle;
	}
	return kHandleNone;
}


RectF
ResizeBox(const RectF& box, int handle, PointF delta, float minSize)
{
	RectF result = box;
	bool left = handle == kHandleTopLeft || handle == kHandleLeft
		|| handle == kHandleBottomLeft;
	bool right = handle == kHandleTopRight || handle == kHandleRight
		|| handle == kHandleBottomRight;
	bool top = handle == kHandleTopLeft || handle == kHandleTop
		|| handle == kHandleTopRight;
	bool bottom = handle == kHandleBottomLeft || handle == kHandleBottom
		|| handle == kHandleBottomRight;
	if (left)
		result.left = std::min(box.left + delta.x, box.right - minSize);
	if (right)
		result.right = std::max(box.right + delta.x, box.left + minSize);
	if (top)
		result.top = std::min(box.top + delta.y, box.bottom - minSize);
	if (bottom)
		result.bottom = std::max(box.bottom + delta.y, box.top + minSize);
	return result;
}


void
BoxTransform(const RectF& from, const RectF& to, PointF* _offset,
	PointF* _scale)
{
	_scale->x = from.Width() > 1e-6f ? to.Width() / from.Width() : 1;
	_scale->y = from.Height() > 1e-6f ? to.Height() / from.Height() : 1;
	_offset->x = to.left - from.left * _scale->x;
	_offset->y = to.top - from.top * _scale->y;
}


bool
PointInPolygon(const std::vector<PointF>& polygon, PointF point)
{
	bool inside = false;
	size_t count = polygon.size();
	for (size_t i = 0, j = count - 1; i < count; j = i++) {
		const PointF& a = polygon[i];
		const PointF& b = polygon[j];
		if ((a.y > point.y) != (b.y > point.y)
			&& point.x < (b.x - a.x) * (point.y - a.y) / (b.y - a.y) + a.x)
			inside = !inside;
	}
	return inside;
}


}	// namespace pp
