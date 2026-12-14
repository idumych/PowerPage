/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Paper rulings: the lines and dots of each paper style.
//
// Clean-room: spacings, colours and widths measured from PDFs exported by
// xournalpp 1.3.8 run as a black box; no Xournal++ code was read.

#include "Journal.h"

#include <cmath>
#include <cstdlib>
#include <map>


namespace pp {


namespace {


const uint32_t kRuleBlue = 0xff40a0ff;
const uint32_t kMarginRed = 0xffff0080;
const uint32_t kGridGrey = 0xffbdbdbd;
const uint32_t kStaffBlack = 0xff000000;

// Ruled paper: first line 80 pt down, then every 24 pt while 60 pt above
// the bottom; the margin line 72 pt from the left.
const float kRuleHeader = 80;
const float kRuleFooter = 60;
const float kRuleSpacing = 24;
const float kMarginLine = 72;
// Staves: five lines 5 pt apart, a staff every 62.5 pt, 50 pt side margins.
const float kStaffMargin = 50;
const float kStaffLine = 5;
const float kStaffPitch = 62.5f;
// Graph and dots: 5 mm.
const float kGridSpacing = 14.17f;


// "r1=14.17,m1=20,rm=1" -> its numbers.
// shortcut: colour keys (f1, f2, af1, af2) are ignored, the default
// colours are used; read them if someone uses coloured rulings.
std::map<std::string, float>
ParseConfig(const std::string& config)
{
	std::map<std::string, float> values;
	size_t at = 0;
	while (at < config.size()) {
		size_t end = config.find(',', at);
		if (end == std::string::npos)
			end = config.size();
		std::string item = config.substr(at, end - at);
		size_t equals = item.find('=');
		if (equals != std::string::npos) {
			const char* value = item.c_str() + equals + 1;
			char* stop = nullptr;
			float number = strtof(value, &stop);
			if (stop != value)
				values[item.substr(0, equals)] = number;
		}
		at = end + 1;
	}
	return values;
}


float
Value(const std::map<std::string, float>& values, const char* key,
	float fallback)
{
	auto found = values.find(key);
	return found != values.end() ? found->second : fallback;
}


void
Line(std::vector<PaperLine>& lines, float x0, float y0, float x1, float y1,
	float width, uint32_t color)
{
	PaperLine line;
	line.from = {x0, y0};
	line.to = {x1, y1};
	line.width = width;
	line.color = color;
	lines.push_back(line);
}


}	// namespace


std::vector<PaperLine>
PaperRuling(const Background& background, SizeF size)
{
	std::vector<PaperLine> lines;
	if (background.kind != kBackgroundPaper)
		return lines;
	std::map<std::string, float> config = ParseConfig(background.config);
	float width = size.width;
	float height = size.height;
	float lineWidth = Value(config, "lw", 0.5f);

	switch (background.style) {
		case kPaperPlain:
			break;

		case kPaperRuled:
		case kPaperLined:
		{
			float spacing = Value(config, "r1", kRuleSpacing);
			if (spacing <= 0)
				break;
			for (float y = kRuleHeader; y <= height - kRuleFooter;
					y += spacing)
				Line(lines, 0, y, width, y, lineWidth, kRuleBlue);
			if (background.style == kPaperLined) {
				// A negative margin counts from the right.
				float x = Value(config, "m1", kMarginLine);
				if (x < 0)
					x += width;
				Line(lines, x, 0, x, height, lineWidth, kMarginRed);
			}
			break;
		}

		case kPaperStaves:
			for (float top = kRuleHeader;
					top + 4 * kStaffLine <= height - kStaffMargin;
					top += kStaffPitch) {
				float right = width - kStaffMargin;
				for (int i = 0; i < 5; i++) {
					float y = top + i * kStaffLine;
					Line(lines, kStaffMargin, y, right, y, lineWidth,
						kStaffBlack);
				}
				float bottom = top + 4 * kStaffLine;
				Line(lines, kStaffMargin, top, kStaffMargin, bottom,
					lineWidth, kStaffBlack);
				Line(lines, right, top, right, bottom, lineWidth,
					kStaffBlack);
			}
			break;

		case kPaperGraph:
		case kPaperDotted:
		{
			float spacing = Value(config, "r1", kGridSpacing);
			if (spacing <= 0)
				break;
			// A margin (m1), rounded out to the grid with rm=1; without
			// one the grid starts one square in and runs to the edge.
			float margin = Value(config, "m1", 0);
			bool round = Value(config, "rm", 0) != 0;
			float left = spacing;
			float right = width;
			float top = spacing;
			float bottom = height;
			if (margin > 0) {
				left = top = round ? std::ceil(margin / spacing) * spacing
					: margin;
				right = round ? std::floor((width - margin) / spacing)
					* spacing : width - margin;
				bottom = round ? std::floor((height - margin) / spacing)
					* spacing : height - margin;
			}
			int boldEvery = (int)Value(config, "bli", 0);
			float boldWidth = Value(config, "blw", 1);
			const float slack = 0.01f;

			if (background.style == kPaperDotted) {
				for (float x = left; x < right - slack; x += spacing) {
					for (float y = top; y < bottom - slack; y += spacing)
						Line(lines, x, y, x, y, 1.5f, kGridGrey);
				}
				break;
			}
			bool boxed = margin > 0;
			auto bold = [&](float at) {
				return boldEvery > 0
					&& (int)std::lround(at / spacing) % boldEvery == 0;
			};
			for (float x = left; boxed ? x <= right + slack
					: x < right - slack; x += spacing) {
				Line(lines, x, boxed ? top : 0, x, boxed ? bottom : height,
					bold(x) ? boldWidth : lineWidth, kGridGrey);
			}
			for (float y = top; boxed ? y <= bottom + slack
					: y < bottom - slack; y += spacing) {
				Line(lines, boxed ? left : 0, y, boxed ? right : width, y,
					bold(y) ? boldWidth : lineWidth, kGridGrey);
			}
			break;
		}

		case kPaperIsoDotted:
		case kPaperIsoGraph:
		{
			// Triangles of side r1 with vertical edges: columns r1 * sqrt(3)
			// / 2 apart, points r1 apart in a column, every other column
			// shifted by half; centred, at least r1 from the edges.
			float side = Value(config, "r1", kGridSpacing);
			if (side <= 0)
				break;
			float dx = side * std::sqrt(3.0f) / 2;
			float dy = side / 2;
			int columns = (int)std::floor((width - 2 * side) / dx);
			int rows = (int)std::floor((height - 2 * side) / dy);
			if (columns < 1 || rows < 1)
				break;
			float x0 = (width - columns * dx) / 2;
			float y0 = (height - rows * dy) / 2;
			auto at = [&](int i, int j) {
				return PointF{x0 + i * dx, y0 + j * dy};
			};

			if (background.style == kPaperIsoDotted) {
				for (int i = 0; i <= columns; i++) {
					for (int j = (i + 1) % 2; j <= rows; j += 2) {
						PointF p = at(i, j);
						Line(lines, p.x, p.y, p.x, p.y, 1.5f, kGridGrey);
					}
				}
				break;
			}
			float isoWidth = Value(config, "lw", 1);
			PointF topLeft = at(0, 0);
			PointF bottomRight = at(columns, rows);
			Line(lines, topLeft.x, topLeft.y, bottomRight.x, topLeft.y,
				isoWidth, kGridGrey);
			Line(lines, topLeft.x, bottomRight.y, bottomRight.x,
				bottomRight.y, isoWidth, kGridGrey);
			for (int i = 0; i <= columns; i++) {
				Line(lines, at(i, 0).x, topLeft.y, at(i, 0).x, bottomRight.y,
					isoWidth, kGridGrey);
			}
			// Diagonals through the lattice points (i + j odd): j - i
			// constant going down right, j + i constant going up right.
			for (int c = -columns; c <= rows; c++) {
				if ((c & 1) == 0)
					continue;
				int first = std::max(0, -c);
				int last = std::min(columns, rows - c);
				if (last > first) {
					PointF a = at(first, first + c);
					PointF b = at(last, last + c);
					Line(lines, a.x, a.y, b.x, b.y, isoWidth, kGridGrey);
				}
			}
			for (int c = 1; c <= columns + rows; c += 2) {
				int first = std::max(0, c - rows);
				int last = std::min(columns, c);
				if (last > first) {
					PointF a = at(first, c - first);
					PointF b = at(last, c - last);
					Line(lines, a.x, a.y, b.x, b.y, isoWidth, kGridGrey);
				}
			}
			break;
		}
	}
	return lines;
}


}	// namespace pp
