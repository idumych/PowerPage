/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The shape recogniser, on wobbly hand-drawn-like strokes.

#include <cmath>
#include <cstdlib>

#include "Journal.h"
#include "Test.h"

using namespace pp;


namespace {


const float kPi = 3.14159265f;


// A small deterministic wobble, like a hand's.
float
Wobble(int i, float amount)
{
	return amount * std::sin(i * 2.3f) * std::cos(i * 0.7f);
}


Stroke
Polyline(const std::vector<PointF>& corners, int perSide, float wobble)
{
	Stroke stroke;
	stroke.color = 0xffff0000;
	stroke.width = 2.26f;
	int n = 0;
	for (size_t c = 0; c + 1 < corners.size(); c++) {
		for (int i = 0; i < perSide; i++, n++) {
			float t = (float)i / perSide;
			stroke.points.push_back({
				corners[c].x + t * (corners[c + 1].x - corners[c].x)
					+ Wobble(n, wobble),
				corners[c].y + t * (corners[c + 1].y - corners[c].y)
					+ Wobble(n + 5, wobble)});
		}
	}
	stroke.points.push_back(corners.back());
	return stroke;
}


Stroke
Ellipse(float cx, float cy, float a, float b, float angle, float wobble,
	float sweep = 2 * kPi)
{
	Stroke stroke;
	for (int i = 0; i <= 80; i++) {
		float t = sweep * i / 80;
		float u = a * std::cos(t) + Wobble(i, wobble);
		float v = b * std::sin(t) + Wobble(i + 3, wobble);
		stroke.points.push_back({cx + u * std::cos(angle) - v * std::sin(angle),
			cy + u * std::sin(angle) + v * std::cos(angle)});
	}
	return stroke;
}


bool
Near(float a, float b, float tolerance)
{
	return std::fabs(a - b) <= tolerance;
}


}	// namespace


TEST(ShapeLine)
{
	Stroke stroke = Polyline({{10, 10}, {200, 14}}, 30, 1.0f);
	Stroke shape;
	CHECK(RecognizeShape(stroke, &shape));
	CHECK_EQ(shape.points.size(), (size_t)2);
	CHECK_EQ(shape.color, stroke.color);
	CHECK(Near(shape.width, stroke.width, 0.001f));
	// Within 5 degrees of level: made level.
	CHECK(Near(shape.points[0].y, shape.points[1].y, 0.01f));

	Stroke slanted = Polyline({{10, 10}, {100, 100}}, 20, 0.5f);
	CHECK(RecognizeShape(slanted, &shape));
	CHECK(Near(shape.points[1].x - shape.points[0].x,
		shape.points[1].y - shape.points[0].y, 1));
}


TEST(ShapeRectangle)
{
	Stroke stroke = Polyline({{50, 50}, {250, 52}, {251, 150}, {49, 151},
		{51, 53}}, 25, 1.5f);
	Stroke shape;
	CHECK(RecognizeShape(stroke, &shape));
	CHECK_EQ(shape.points.size(), (size_t)5);
	if (shape.points.size() != 5)
		return;
	// Axis-aligned, about the drawn size.
	CHECK(Near(shape.points[0].y, shape.points[1].y, 0.01f));
	CHECK(Near(shape.points[1].x, shape.points[2].x, 0.01f));
	CHECK(Near(std::fabs(shape.points[1].x - shape.points[0].x), 200, 6));
	CHECK(Near(std::fabs(shape.points[2].y - shape.points[1].y), 99, 6));

	// Rotated by 30 degrees.
	float c = std::cos(kPi / 6);
	float s = std::sin(kPi / 6);
	std::vector<PointF> corners;
	for (PointF p : std::vector<PointF>{{-80, -40}, {80, -40}, {80, 40},
			{-80, 40}, {-79, -38}})
		corners.push_back({200 + p.x * c - p.y * s, 200 + p.x * s + p.y * c});
	CHECK(RecognizeShape(Polyline(corners, 25, 1.0f), &shape));
	CHECK_EQ(shape.points.size(), (size_t)5);
	if (shape.points.size() == 5) {
		float angle = std::atan2(shape.points[1].y - shape.points[0].y,
			shape.points[1].x - shape.points[0].x);
		// Some edge runs at 30 degrees (mod 90).
		float mod = std::fmod(angle * 180 / kPi + 360, 90);
		CHECK(Near(mod, 30, 3) || Near(mod, 60, 3));
	}
}


TEST(ShapeTriangle)
{
	Stroke stroke = Polyline({{100, 20}, {180, 160}, {20, 158}, {98, 24}},
		30, 1.0f);
	Stroke shape;
	CHECK(RecognizeShape(stroke, &shape));
	CHECK_EQ(shape.points.size(), (size_t)4);
}


TEST(ShapeCircleAndEllipse)
{
	Stroke shape;
	CHECK(RecognizeShape(Ellipse(300, 300, 100, 97, 0, 2), &shape));
	CHECK(shape.points.size() > 16);
	// A circle: every point about 98.5 from the centre.
	for (const PointF& p : shape.points)
		CHECK(Near(std::hypot(p.x - 300, p.y - 300), 98.5f, 4));
	CHECK(shape.points.front().x == shape.points.back().x);

	CHECK(RecognizeShape(Ellipse(200, 200, 120, 50, 0.5f, 1.5f), &shape));
	float longest = 0;
	float shortest = 1e9f;
	for (const PointF& p : shape.points) {
		float r = std::hypot(p.x - 200, p.y - 200);
		longest = std::max(longest, r);
		shortest = std::min(shortest, r);
	}
	CHECK(Near(longest, 120, 6));
	CHECK(Near(shortest, 50, 6));
}


TEST(ShapeNothing)
{
	Stroke shape;
	// A zigzag, an open arc, a scribble, and too little.
	CHECK(!RecognizeShape(Polyline({{0, 0}, {50, 50}, {100, 0}, {150, 50}},
		10, 0), &shape));
	CHECK(!RecognizeShape(Ellipse(100, 100, 80, 80, 0, 0, kPi), &shape));
	Stroke scribble;
	for (int i = 0; i < 60; i++)
		scribble.points.push_back({100 + 50 * std::sin(i * 1.7f),
			100 + 40 * std::cos(i * 2.9f)});
	CHECK(!RecognizeShape(scribble, &shape));
	Stroke tiny = Polyline({{0, 0}, {1, 1}}, 3, 0);
	CHECK(!RecognizeShape(tiny, &shape));
}
