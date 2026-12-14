/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Clean-room: expected values measured from Xournal++ 1.3.8's SVG export,
// run as a black box; no Xournal++ code was read.

#include <cmath>

#include "CanvasClipboard.h"
#include "CanvasGeometry.h"
#include "Test.h"

using namespace pp;


static bool
Near(float a, float b, float tolerance = 0.01f)
{
	return fabsf(a - b) <= tolerance;
}


static PaperRuling
Ruling(PaperStyle style, const std::string& config, float w = 300,
	float h = 400)
{
	Background background;
	background.style = style;
	background.config = config;
	PaperRuling ruling;
	ComputePaperRuling(background, SizeF{w, h}, &ruling);
	return ruling;
}


TEST(CanvasPaperConfig)
{
	float value = 0;
	CHECK(PaperConfigValue("m1=40,rm=1", "m1", &value));
	CHECK(Near(value, 40));
	CHECK(PaperConfigValue("m1=-72", "m1", &value));
	CHECK(Near(value, -72));
	CHECK(PaperConfigValue("r1 = 30 , lw=2", "lw", &value));
	CHECK(Near(value, 2));
	CHECK(!PaperConfigValue("m1=40", "r1", &value));
	CHECK(!PaperConfigValue("", "r1", &value));

	uint32_t color = 0;
	CHECK(PaperConfigColor("f1=ff0000", "f1", &color));
	CHECK_EQ(color, 0xffff0000u);
	CHECK(PaperConfigColor("f2=#00ff00", "f2", &color));
	CHECK_EQ(color, 0xff00ff00u);
	CHECK(PaperConfigColor("f1=0x0000ffff", "f1", &color));
	CHECK_EQ(color, 0xff0000ffu);
	CHECK(!PaperConfigColor("f1=red", "f1", &color));
}


TEST(CanvasPaperRuled)
{
	// lines from 80 every 24, none within 56 of the bottom
	PaperRuling ruled = Ruling(kPaperRuled, "");
	CHECK_EQ(ruled.lines.size(), (size_t)11);
	CHECK(Near(ruled.lines.front().a.y, 80));
	CHECK(Near(ruled.lines.back().a.y, 320));
	CHECK_EQ(ruled.lines[0].color, 0xff40a0ffu);
	CHECK(Near(ruled.lines[0].width, 0.5f));
	CHECK_EQ(Ruling(kPaperRuled, "", 300, 190).lines.size(), (size_t)3);
	CHECK_EQ(Ruling(kPaperRuled, "", 300, 150).lines.size(), (size_t)1);

	PaperRuling custom = Ruling(kPaperRuled, "r1=30,lw=2,f1=ff0000");
	CHECK_EQ(custom.lines.size(), (size_t)9);
	CHECK(Near(custom.lines[1].a.y, 110));
	CHECK(Near(custom.lines[0].width, 2));
	CHECK_EQ(custom.lines[0].color, 0xffff0000u);

	// the margin line: 72 from the left, or from the right if negative
	PaperRuling lined = Ruling(kPaperLined, "");
	CHECK(Near(lined.lines.back().a.x, 72));
	CHECK_EQ(lined.lines.back().color, 0xffff0080u);
	CHECK(Near(Ruling(kPaperLined, "m1=-72", 200, 150).lines.back().a.x,
		128));
	CHECK_EQ(Ruling(kPaperLined, "m1=100,f2=00ff00").lines.back().color,
		0xff00ff00u);
}


TEST(CanvasPaperStaves)
{
	// 5 lines 5 apart from 80, a staff every 62.5, 50 from the sides
	PaperRuling staves = Ruling(kPaperStaves, "");
	CHECK_EQ(staves.lines.size(), (size_t)(5 * 7));
	CHECK(Near(staves.lines[0].a.x, 50));
	CHECK(Near(staves.lines[0].b.x, 250));
	CHECK(Near(staves.lines[1].a.y, 85));
	CHECK(Near(staves.lines[7].a.y, 142.5f));
	CHECK(Near(staves.lines.back().b.y, 350));
	CHECK_EQ(Ruling(kPaperStaves, "", 300, 500).lines.size(), (size_t)42);
}


TEST(CanvasPaperGraph)
{
	PaperRuling graph = Ruling(kPaperGraph, "");
	// 21 vertical (14.17 .. 297.57) and 28 horizontal lines
	CHECK_EQ(graph.lines.size(), (size_t)49);
	CHECK(Near(graph.lines[0].a.x, 14.17f));
	CHECK(Near(graph.lines[0].a.y, 0));
	CHECK(Near(graph.lines[0].b.y, 400));
	CHECK(Near(graph.lines.back().a.y, 396.76f));
	CHECK_EQ(graph.lines[0].color, 0xffbdbdbdu);

	// a margin rounded to whole squares
	PaperRuling border = Ruling(kPaperGraph, "m1=40,rm=1");
	CHECK(Near(border.lines[0].a.x, 42.51f));
	CHECK(Near(border.lines[0].a.y, 42.51f));
	CHECK(Near(border.lines[0].b.y, 354.25f));

	// and not rounded
	PaperRuling margin = Ruling(kPaperGraph, "m1=40");
	CHECK(Near(margin.lines[0].a.x, 42.51f));
	CHECK(Near(margin.lines[0].a.y, 40));
	CHECK(Near(margin.lines[0].b.y, 360));

	// bold every fifth line, drawn after the thin ones
	PaperRuling bold = Ruling(kPaperGraph, "m1=20,rm=1,bli=5,blw=1");
	CHECK(Near(bold.lines[0].a.x, 28.34f));
	CHECK(Near(bold.lines[0].b.y, 368.42f));
	CHECK(Near(bold.lines[2].a.x, 56.68f));	// 70.85 is bold
	CHECK(Near(bold.lines.back().width, 1));
	CHECK(Near(bold.lines.back().a.y, 354.25f));
	CHECK(Near(bold.lines.back().b.x, 269.23f));
}


TEST(CanvasPaperDots)
{
	PaperRuling dotted = Ruling(kPaperDotted, "");
	CHECK(dotted.lines.empty());
	CHECK_EQ(dotted.dots.size(), (size_t)(21 * 28));
	CHECK(Near(dotted.dots[0].center.x, 14.17f));
	CHECK(Near(dotted.dots[0].diameter, 1.5f));
	CHECK(Near(dotted.dots.back().center.x, 297.57f));
	CHECK(Near(dotted.dots.back().center.y, 396.76f));
	CHECK(Near(Ruling(kPaperDotted, "r1=20").dots[1].center.y, 40));

	// isometric: 23 columns 12.27 apart, centred; even ones offset
	PaperRuling iso = Ruling(kPaperIsoDotted, "");
	CHECK(Near(iso.dots[0].center.x, 15.01f));
	CHECK(Near(iso.dots[0].center.y, 22.875f));
	CHECK(Near(iso.dots[26].center.x, 27.29f));
	CHECK(Near(iso.dots[26].center.y, 15.79f));
	CHECK(Near(iso.dots.back().center.x, 284.99f));
	CHECK(Near(iso.dots.back().center.y, 377.125f));
	CHECK_EQ(iso.dots.size(), (size_t)(12 * 26 + 11 * 27));
}


TEST(CanvasPaperIsoGraph)
{
	PaperRuling iso = Ruling(kPaperIsoGraph, "");
	// border, 23 columns and the diagonals: 99 paths in Xournal++'s export
	CHECK_EQ(iso.lines.size(), (size_t)99);
	CHECK(Near(iso.lines[0].a.y, 15.79f));
	CHECK(Near(iso.lines[1].a.y, 384.21f));
	CHECK(Near(iso.lines[0].width, 1));
	for (const PaperLine& line : iso.lines) {
		CHECK(line.a.x >= 15.0f && line.b.x <= 285.0f);
		CHECK(line.a.y >= 15.7f && line.b.y <= 384.3f);
	}
	CHECK(Ruling(kPaperPlain, "").lines.empty());
}


TEST(CanvasPressure)
{
	CHECK(Near(PressureWidth(2, 0.5f), 2));
	CHECK(Near(PressureWidth(2, 1), 4));
	CHECK(Near(PressureWidth(2, 0), 0.2f));
	CHECK(Near(PressureWidth(2, 5), 4));
	CHECK(Near(PressureWidth(2, NAN), 2));
}


TEST(CanvasDashes)
{
	std::vector<PointF> line{{0, 0}, {10, 0}, {20, 0}};
	auto solid = DashPolyline(line, kLineSolid);
	CHECK_EQ(solid.size(), (size_t)1);
	CHECK_EQ(solid[0].size(), (size_t)3);

	// 6 on, 3 off: dashes at 0-6, 9-15, 18-20
	auto dashes = DashPolyline(line, kLineDash);
	CHECK_EQ(dashes.size(), (size_t)3);
	CHECK(Near(dashes[0].back().x, 6));
	CHECK(Near(dashes[1].front().x, 9));
	CHECK_EQ(dashes[1].size(), (size_t)3);	// crosses the corner at 10
	CHECK(Near(dashes[1].back().x, 15));
	CHECK(Near(dashes[2].front().x, 18));
	CHECK(Near(dashes[2].back().x, 20));

	auto dots = DashPolyline(line, kLineDot);
	CHECK_EQ(dots.size(), (size_t)6);	// at 0, 3.5, 7, 10.5, 14, 17.5
	CHECK(Near(dots[1].front().x, 3.5f));

	auto dashDot = DashPolyline(line, kLineDashDot);
	CHECK(Near(dashDot[1].front().x, 9));
	CHECK(Near(dashDot[1].back().x, 9.5f));
	CHECK(Near(dashDot[2].front().x, 12.5f));
}


TEST(CanvasAssistShapes)
{
	PointF a{10, 10};
	PointF b{30, 20};
	auto rect = AssistShapePoints(kShapeRectangle, a, b, false, false, 0);
	CHECK_EQ(rect.size(), (size_t)5);
	CHECK(Near(rect[2].x, 30) && Near(rect[2].y, 20));

	auto centred = AssistShapePoints(kShapeRectangle, a, b, true, false, 0);
	CHECK(Near(centred[0].x, -10) && Near(centred[0].y, 0));

	auto square = AssistShapePoints(kShapeRectangle, a, b, false, true, 0);
	CHECK(Near(square[2].x, 30) && Near(square[2].y, 30));

	auto circle = AssistShapePoints(kShapeEllipse, a, b, true, true, 0);
	for (const PointF& p : circle)
		CHECK(Near(hypotf(p.x - 10, p.y - 10), 20, 0.01f));
	CHECK(Near(circle.front().x, circle.back().x));

	// a line at 26.6 degrees snaps to 30
	auto line = AssistShapePoints(kShapeLine, a, b, false, true, 0);
	CHECK_EQ(line.size(), (size_t)2);
	CHECK(Near(atan2f(line[1].y - 10, line[1].x - 10) * 180 / M_PI, 30,
		0.01f));

	auto arrow = AssistShapePoints(kShapeArrow, PointF{0, 0}, PointF{10, 0},
		false, false, 2);
	CHECK_EQ(arrow.size(), (size_t)5);
	CHECK(Near(arrow[3].x, 10));
	CHECK(arrow[2].x < 10 && arrow[4].x < 10);
	auto both = AssistShapePoints(kShapeDoubleArrow, PointF{0, 0},
		PointF{10, 0}, false, false, 2);
	CHECK_EQ(both.size(), (size_t)8);
	CHECK(Near(both[1].x, 0) && Near(both[3].x, 0) && both[0].x > 0);
}


TEST(CanvasHandles)
{
	RectF box{10, 10, 110, 60};
	CHECK_EQ(HandleAt(box, PointF{11, 9}, 4), (int)kHandleTopLeft);
	CHECK_EQ(HandleAt(box, PointF{60, 61}, 4), (int)kHandleBottom);
	CHECK_EQ(HandleAt(box, PointF{108, 35}, 4), (int)kHandleRight);
	CHECK_EQ(HandleAt(box, PointF{60, 35}, 4), (int)kHandleNone);
	// a tiny box: the corner wins over the edge handle
	CHECK_EQ(HandleAt(RectF{0, 0, 2, 2}, PointF{2, 2}, 4),
		(int)kHandleTopLeft);

	RectF bigger = ResizeBox(box, kHandleBottomRight, PointF{10, 20}, 1);
	CHECK(Near(bigger.right, 120) && Near(bigger.bottom, 80));
	CHECK(Near(bigger.left, 10));
	RectF clamped = ResizeBox(box, kHandleLeft, PointF{500, 0}, 5);
	CHECK(Near(clamped.left, 105));
	RectF top = ResizeBox(box, kHandleTop, PointF{30, -5}, 1);
	CHECK(Near(top.top, 5) && Near(top.left, 10));

	PointF offset, scale;
	BoxTransform(box, bigger, &offset, &scale);
	CHECK(Near(scale.x, 1.1f) && Near(scale.y, 1.4f));
	CHECK(Near(10 * scale.x + offset.x, 10));
	CHECK(Near(60 * scale.y + offset.y, 80));
}


TEST(CanvasLasso)
{
	std::vector<PointF> square{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
	CHECK(PointInPolygon(square, PointF{5, 5}));
	CHECK(!PointInPolygon(square, PointF{15, 5}));
	// a concave "C"
	std::vector<PointF> c{{0, 0}, {10, 0}, {10, 3}, {3, 3}, {3, 7}, {10, 7},
		{10, 10}, {0, 10}};
	CHECK(PointInPolygon(c, PointF{1, 5}));
	CHECK(!PointInPolygon(c, PointF{6, 5}));
}


TEST(CanvasClipboardRoundTrip)
{
	Stroke stroke;
	stroke.tool = kStrokeHighlighter;
	stroke.color = 0x7fffff00;
	stroke.width = 8.5f;
	stroke.style = kLineDashDot;
	stroke.cap = kCapSquare;
	stroke.fillAlpha = 128;
	stroke.points = {{1, 2}, {3, 4}, {5, 6}};
	stroke.widths = {1, 2};
	TextElement text;
	text.text = "Hello\nwörld";
	text.font = "Serif";
	text.size = 14;
	text.origin = {7, 8};
	ImageElement image;
	image.rect = {1, 2, 3, 4};
	image.png = std::string("\x89PNG\0\1", 6);

	std::string bytes = FlattenElements({stroke, text, image});
	std::vector<Element> back;
	CHECK(UnflattenElements(bytes, &back));
	CHECK_EQ(back.size(), (size_t)3);
	const Stroke& s = std::get<Stroke>(back[0]);
	CHECK_EQ((int)s.tool, (int)kStrokeHighlighter);
	CHECK_EQ(s.color, 0x7fffff00u);
	CHECK_EQ((int)s.style, (int)kLineDashDot);
	CHECK_EQ((int)s.cap, (int)kCapSquare);
	CHECK_EQ((int)s.fillAlpha, 128);
	CHECK_EQ(s.points.size(), (size_t)3);
	CHECK(Near(s.points[2].y, 6));
	CHECK_EQ(s.widths.size(), (size_t)2);
	const TextElement& t = std::get<TextElement>(back[1]);
	CHECK_EQ(t.text, text.text);
	CHECK_EQ(t.font, std::string("Serif"));
	CHECK(Near(t.origin.y, 8));
	CHECK_EQ(std::get<ImageElement>(back[2]).png, image.png);

	// damaged bytes are refused whole
	std::vector<Element> none;
	CHECK(!UnflattenElements(bytes.substr(0, bytes.size() - 1), &none));
	CHECK(!UnflattenElements("PPEL1", &none));
	CHECK(!UnflattenElements("hello", &none));
	CHECK(none.empty());
}
