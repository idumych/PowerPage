/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Element geometry and the standard eraser.
//
// Clean-room: from Xournal++'s user documentation and file format only.

#include "Journal.h"

#include <algorithm>
#include <cmath>


namespace pp {


namespace {


// Text boxes without font metrics: the portable core has none. Matches
// how the PDF export lays text out (first baseline at 1.08 em, lines
// 1.36 em apart, as Xournal++'s Sans exports measure).
// shortcut: average glyph width 0.55 em; the canvas measures real text,
// pass its box in if selection of long text lines feels off.
const float kTextLineHeight = 1.36f;
const float kTextCharWidth = 0.55f;


double
SegmentDistance(PointF p, PointF a, PointF b)
{
	double dx = b.x - a.x;
	double dy = b.y - a.y;
	double length2 = dx * dx + dy * dy;
	double t = 0;
	if (length2 > 0) {
		t = ((p.x - a.x) * dx + (p.y - a.y) * dy) / length2;
		t = std::min(1.0, std::max(0.0, t));
	}
	return std::hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
}


RectF
TextBounds(const TextElement& text)
{
	int lines = 1;
	int longest = 0;
	int column = 0;
	for (unsigned char c : text.text) {
		if (c == '\n') {
			lines++;
			column = 0;
		} else if ((c & 0xc0) != 0x80) {
			// Count code points, not UTF-8 continuation bytes.
			longest = std::max(longest, ++column);
		}
	}
	RectF box;
	box.left = text.origin.x;
	box.top = text.origin.y;
	box.right = box.left + std::max(1, longest) * kTextCharWidth * text.size;
	box.bottom = box.top + lines * kTextLineHeight * text.size;
	return box;
}


RectF
NormalisedRect(RectF r)
{
	if (r.left > r.right)
		std::swap(r.left, r.right);
	if (r.top > r.bottom)
		std::swap(r.top, r.bottom);
	return r;
}


}	// namespace


// #pragma mark - Geometry


RectF
ElementBounds(const Element& element)
{
	if (const Stroke* stroke = std::get_if<Stroke>(&element)) {
		if (stroke->points.empty())
			return RectF();
		float widest = stroke->width;
		for (float width : stroke->widths)
			widest = std::max(widest, width);
		RectF box = {stroke->points[0].x, stroke->points[0].y,
			stroke->points[0].x, stroke->points[0].y};
		for (const PointF& p : stroke->points) {
			box.left = std::min(box.left, p.x);
			box.top = std::min(box.top, p.y);
			box.right = std::max(box.right, p.x);
			box.bottom = std::max(box.bottom, p.y);
		}
		float half = widest / 2;
		box.left -= half;
		box.top -= half;
		box.right += half;
		box.bottom += half;
		return box;
	}
	if (const TextElement* text = std::get_if<TextElement>(&element))
		return TextBounds(*text);
	return NormalisedRect(std::get<ImageElement>(element).rect);
}


bool
HitTest(const Element& element, PointF point, float radius)
{
	if (const Stroke* stroke = std::get_if<Stroke>(&element)) {
		const std::vector<PointF>& points = stroke->points;
		if (points.size() == 1)
			return SegmentDistance(point, points[0], points[0])
				<= radius + stroke->width / 2;
		for (size_t i = 0; i + 1 < points.size(); i++) {
			if (SegmentDistance(point, points[i], points[i + 1])
					<= radius + stroke->SegmentWidth(i) / 2)
				return true;
		}
		return false;
	}
	RectF box = ElementBounds(element);
	return point.x >= box.left - radius && point.x <= box.right + radius
		&& point.y >= box.top - radius && point.y <= box.bottom + radius;
}


void
TransformElement(Element& element, PointF offset, PointF scale)
{
	auto map = [&](PointF p) {
		return PointF{p.x * scale.x + offset.x, p.y * scale.y + offset.y};
	};
	float mean = (std::fabs(scale.x) + std::fabs(scale.y)) / 2;
	if (Stroke* stroke = std::get_if<Stroke>(&element)) {
		for (PointF& p : stroke->points)
			p = map(p);
		stroke->width *= mean;
		for (float& width : stroke->widths)
			width *= mean;
	} else if (TextElement* text = std::get_if<TextElement>(&element)) {
		text->origin = map(text->origin);
		text->size *= mean;
	} else {
		RectF& rect = std::get<ImageElement>(element).rect;
		PointF topLeft = map({rect.left, rect.top});
		PointF bottomRight = map({rect.right, rect.bottom});
		rect = NormalisedRect({topLeft.x, topLeft.y, bottomRight.x,
			bottomRight.y});
	}
}


// #pragma mark - Eraser


std::vector<Stroke>
EraseFromStroke(const Stroke& stroke, PointF center, float radius)
{
	const std::vector<PointF>& points = stroke.points;
	if (points.size() < 2 || !(radius > 0))
		return {stroke};

	Stroke empty = stroke;
	empty.points.clear();
	empty.widths.clear();
	bool pressure = !stroke.widths.empty();

	std::vector<Stroke> pieces;
	Stroke current = empty;
	bool touched = false;

	auto add = [&](PointF p, size_t segment) {
		if (!current.points.empty() && pressure)
			current.widths.push_back(stroke.widths[segment]);
		current.points.push_back(p);
	};
	auto finish = [&] {
		if (current.points.size() >= 2)
			pieces.push_back(std::move(current));
		current = empty;
	};

	double r2 = (double)radius * radius;
	for (size_t i = 0; i + 1 < points.size(); i++) {
		PointF a = points[i];
		PointF b = points[i + 1];
		// The part of a + t (b - a), t in [0, 1], inside the circle:
		// |a - c + t d|^2 = r^2.
		double dx = b.x - a.x;
		double dy = b.y - a.y;
		double fx = a.x - center.x;
		double fy = a.y - center.y;
		double qa = dx * dx + dy * dy;
		double qb = 2 * (fx * dx + fy * dy);
		double qc = fx * fx + fy * fy - r2;
		double t0 = 1;
		double t1 = 0;
		if (qa == 0) {
			if (qc < 0) {
				t0 = 0;
				t1 = 1;
			}
		} else {
			double discriminant = qb * qb - 4 * qa * qc;
			if (discriminant > 0) {
				double root = std::sqrt(discriminant);
				t0 = std::max(0.0, (-qb - root) / (2 * qa));
				t1 = std::min(1.0, (-qb + root) / (2 * qa));
			}
		}

		if (t1 <= t0) {
			// Not touched.
			if (current.points.empty())
				add(a, i);
			add(b, i);
			continue;
		}

		touched = true;
		if (t0 > 0) {
			if (current.points.empty())
				add(a, i);
			add({(float)(a.x + t0 * dx), (float)(a.y + t0 * dy)}, i);
		}
		finish();
		if (t1 < 1) {
			add({(float)(a.x + t1 * dx), (float)(a.y + t1 * dy)}, i);
			add(b, i);
		}
	}
	finish();

	if (!touched)
		return {stroke};

	// Slivers left where the circle grazed the line are not worth keeping.
	std::vector<Stroke> result;
	for (Stroke& piece : pieces) {
		double length = 0;
		for (size_t i = 0; i + 1 < piece.points.size(); i++)
			length += std::hypot(piece.points[i + 1].x - piece.points[i].x,
				piece.points[i + 1].y - piece.points[i].y);
		if (length > 0.01)
			result.push_back(std::move(piece));
	}
	return result;
}


}	// namespace pp
