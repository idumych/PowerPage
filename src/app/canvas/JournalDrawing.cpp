/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Clean-room: drawn to match Xournal++'s screenshots and its SVG export run
// as a black box; no Xournal++ code was read.

#include "JournalDrawing.h"

#include <Bitmap.h>
#include <DataIO.h>
#include <Shape.h>
#include <TranslationUtils.h>
#include <View.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <mutex>

#include "CanvasGeometry.h"
#include "JournalView.h"


rgb_color
ColorFromARGB(uint32 color)
{
	rgb_color result;
	result.alpha = (color >> 24) & 0xff;
	result.red = (color >> 16) & 0xff;
	result.green = (color >> 8) & 0xff;
	result.blue = color & 0xff;
	return result;
}


static inline BPoint
ToView(pp::PointF point, float scale, BPoint origin)
{
	return BPoint(origin.x + point.x * scale, origin.y + point.y * scale);
}


static BRect
ToView(const pp::RectF& rect, float scale, BPoint origin)
{
	return BRect(origin.x + rect.left * scale, origin.y + rect.top * scale,
		origin.x + rect.right * scale, origin.y + rect.bottom * scale);
}


// #pragma mark - Images


std::shared_ptr<BBitmap>
DecodedImage(const std::string& png)
{
	// shortcut: keyed by the bytes' hash, so each lookup hashes the whole
	// PNG and the cache is simply emptied past 64 images; key by element
	// identity if big images make drawing slow.
	static std::mutex sLock;
	static std::map<std::pair<size_t, size_t>, std::shared_ptr<BBitmap> >
		sImages;
	if (png.empty())
		return NULL;
	std::pair<size_t, size_t> key(png.size(), std::hash<std::string>()(png));
	{
		std::lock_guard<std::mutex> _(sLock);
		auto it = sImages.find(key);
		if (it != sImages.end())
			return it->second;
	}
	BMemoryIO stream(png.data(), png.size());
	std::shared_ptr<BBitmap> bitmap(BTranslationUtils::GetBitmap(&stream));
	if (bitmap != NULL && bitmap->InitCheck() != B_OK)
		bitmap.reset();
	std::lock_guard<std::mutex> _(sLock);
	if (sImages.size() >= 64)
		sImages.clear();
	// a failed decode is remembered too, so it isn't retried every Draw()
	sImages[key] = bitmap;
	return bitmap;
}


static void
DrawImage(BView* view, const std::string& png, BRect target)
{
	std::shared_ptr<BBitmap> bitmap = DecodedImage(png);
	if (bitmap == NULL) {
		// a placeholder, so the element can still be found and deleted
		view->SetHighColor(160, 160, 160);
		view->StrokeRect(target);
		view->StrokeLine(target.LeftTop(), target.RightBottom());
		view->StrokeLine(target.LeftBottom(), target.RightTop());
		return;
	}
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmap(bitmap.get(), bitmap->Bounds(), target,
		B_FILTER_BITMAP_BILINEAR);
	view->SetDrawingMode(B_OP_COPY);
}


// #pragma mark - Paper


void
DrawPaperBackground(BView* view, const pp::JournalPage& page, float scale,
	BPoint origin, BRect updateRect)
{
	const pp::Background& background = page.background;
	BRect frame(origin.x, origin.y,
		origin.x + ceilf(page.size.width * scale) - 1,
		origin.y + ceilf(page.size.height * scale) - 1);
	rgb_color paper = ColorFromARGB(background.color);
	paper.alpha = 255;
	if (background.kind != pp::kBackgroundPaper)
		paper = make_color(255, 255, 255);
	view->SetHighColor(paper);
	view->FillRect(frame & updateRect);

	if (background.kind == pp::kBackgroundImage) {
		view->PushState();
		view->ClipToRect(frame & updateRect);
		DrawImage(view, background.png, frame);
		view->PopState();
		return;
	}
	if (background.kind != pp::kBackgroundPaper)
		return;

	// shortcut: the ruling is worked out on every Draw(); cache it per page
	// if dotted paper at high zoom turns out slow.
	pp::PaperRuling ruling;
	pp::ComputePaperRuling(background, page.size, &ruling);
	if (ruling.lines.empty() && ruling.dots.empty())
		return;
	BRect area = updateRect.InsetByCopy(-4, -4);
	view->PushState();
	view->ClipToRect(frame & updateRect);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->SetLineMode(B_BUTT_CAP, B_MITER_JOIN);
	for (const pp::PaperLine& line : ruling.lines) {
		BPoint a = ToView(line.a, scale, origin);
		BPoint b = ToView(line.b, scale, origin);
		BRect bounds(std::min(a.x, b.x), std::min(a.y, b.y),
			std::max(a.x, b.x), std::max(a.y, b.y));
		if (!bounds.InsetByCopy(-1, -1).Intersects(area))
			continue;
		view->SetPenSize(std::max(0.5f, line.width * scale));
		view->SetHighColor(ColorFromARGB(line.color));
		view->StrokeLine(a, b);
	}
	for (const pp::PaperDot& dot : ruling.dots) {
		BPoint center = ToView(dot.center, scale, origin);
		if (!area.Contains(center))
			continue;
		float radius = std::max(0.5f, dot.diameter * scale / 2);
		view->SetHighColor(ColorFromARGB(dot.color));
		view->FillEllipse(center, radius, radius);
	}
	view->PopState();
}


// #pragma mark - Elements


BFont
TextFont(const pp::TextElement& text, float scale)
{
	BFont font(be_plain_font);
	if (text.font == "Monospace" || text.font == "Mono")
		font = *be_fixed_font;
	else if (!text.font.empty() && text.font != "Sans")
		font.SetFamilyAndFace(text.font.c_str(), B_REGULAR_FACE);
	font.SetSize(std::max(0.5f, text.size * scale));
	return font;
}


static std::vector<std::string>
SplitLines(const std::string& text)
{
	std::vector<std::string> lines;
	size_t start = 0;
	while (true) {
		size_t end = text.find('\n', start);
		lines.push_back(text.substr(start, end == std::string::npos
			? std::string::npos : end - start));
		if (end == std::string::npos)
			break;
		start = end + 1;
	}
	return lines;
}


static float
LineHeight(const BFont& font, float* _ascent = NULL)
{
	font_height height;
	font.GetHeight(&height);
	if (_ascent != NULL)
		*_ascent = height.ascent;
	return ceilf(height.ascent + height.descent + height.leading);
}


pp::RectF
MeasuredBounds(const pp::Element& element)
{
	const pp::TextElement* text = std::get_if<pp::TextElement>(&element);
	if (text == NULL)
		return pp::ElementBounds(element);
	BFont font = TextFont(*text, 1);
	std::vector<std::string> lines = SplitLines(text->text);
	float width = 0;
	for (const std::string& line : lines)
		width = std::max(width, font.StringWidth(line.c_str()));
	pp::RectF bounds;
	bounds.left = text->origin.x;
	bounds.top = text->origin.y;
	// measured unhinted at 100%: drawn hinted at other zooms, and with a
	// glyph's overhang, the text comes out a little wider
	bounds.right = text->origin.x + std::max(width, text->size / 2)
		+ text->size * 0.15f;
	bounds.bottom = text->origin.y + lines.size() * LineHeight(font);
	return bounds;
}


static void
DrawStroke(BView* view, const pp::Stroke& stroke, float scale, BPoint origin)
{
	const std::vector<pp::PointF>& points = stroke.points;
	if (points.empty())
		return;
	rgb_color color = ColorFromARGB(stroke.color);
	view->PushState();
	// BShapes are drawn from the pen's location
	view->MovePenTo(B_ORIGIN);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);

	if (stroke.fillAlpha > 0 && points.size() >= 3) {
		BShape fill;
		fill.MoveTo(ToView(points[0], scale, origin));
		for (size_t i = 1; i < points.size(); i++)
			fill.LineTo(ToView(points[i], scale, origin));
		fill.Close();
		rgb_color fillColor = color;
		fillColor.alpha = stroke.fillAlpha;
		view->SetHighColor(fillColor);
		view->FillShape(&fill);
	}

	if (stroke.tool == pp::kStrokeHighlighter) {
		// Xournal++ multiplies the highlighter into the page. Taking the
		// darker of each channel looks the same over paper and text, and
		// overlapping segments don't darken each other.
		float alpha = std::min(color.alpha, (uint8)0x7f) / 255.0f;
		color.red = 255 - (uint8)((255 - color.red) * alpha);
		color.green = 255 - (uint8)((255 - color.green) * alpha);
		color.blue = 255 - (uint8)((255 - color.blue) * alpha);
		color.alpha = 255;
		view->SetDrawingMode(B_OP_MIN);
	}
	view->SetHighColor(color);
	cap_mode cap = B_ROUND_CAP;
	if (stroke.cap == pp::kCapButt)
		cap = B_BUTT_CAP;
	else if (stroke.cap == pp::kCapSquare)
		cap = B_SQUARE_CAP;
	view->SetLineMode(cap, B_ROUND_JOIN);

	bool dot = true;
	for (const pp::PointF& point : points) {
		if (point.x != points[0].x || point.y != points[0].y) {
			dot = false;
			break;
		}
	}
	if (dot) {
		float radius = std::max(0.5f, stroke.SegmentWidth(0) * scale / 2);
		view->FillEllipse(ToView(points[0], scale, origin), radius, radius);
	} else if (stroke.widths.empty() || stroke.widths.size()
			!= points.size() - 1) {
		BShape shape;
		for (const std::vector<pp::PointF>& piece
				: pp::DashPolyline(points, stroke.style)) {
			shape.MoveTo(ToView(piece[0], scale, origin));
			for (size_t i = 1; i < piece.size(); i++)
				shape.LineTo(ToView(piece[i], scale, origin));
		}
		view->SetPenSize(std::max(0.1f, stroke.width * scale));
		view->StrokeShape(&shape);
	} else {
		// shortcut: pressure strokes are drawn solid, segment by segment
		// with round ends; dash them if anyone draws dashed with a stylus.
		view->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
		for (size_t i = 0; i + 1 < points.size(); i++) {
			view->SetPenSize(std::max(0.1f, stroke.widths[i] * scale));
			view->StrokeLine(ToView(points[i], scale, origin),
				ToView(points[i + 1], scale, origin));
		}
	}
	view->PopState();
}


static void
DrawText(BView* view, const pp::TextElement& text, float scale,
	BPoint origin)
{
	BFont font = TextFont(text, scale);
	float ascent = 0;
	float lineHeight = LineHeight(font, &ascent);
	view->PushState();
	view->SetFont(&font);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->SetHighColor(ColorFromARGB(text.color));
	BPoint where = ToView(text.origin, scale, origin);
	where.y += ascent;
	for (const std::string& line : SplitLines(text.text)) {
		view->DrawString(line.c_str(), where);
		where.y += lineHeight;
	}
	view->PopState();
}


void
DrawElement(BView* view, const pp::Element& element, float scale,
	BPoint origin)
{
	if (const pp::Stroke* stroke = std::get_if<pp::Stroke>(&element))
		DrawStroke(view, *stroke, scale, origin);
	else if (const pp::TextElement* text
			= std::get_if<pp::TextElement>(&element))
		DrawText(view, *text, scale, origin);
	else if (const pp::ImageElement* image
			= std::get_if<pp::ImageElement>(&element)) {
		view->PushState();
		DrawImage(view, image->png, ToView(image->rect, scale, origin));
		view->PopState();
	}
}


void
DrawPageElements(BView* view, const pp::JournalPage& page, float scale,
	BPoint origin, BRect updateRect)
{
	BRect frame(origin.x, origin.y,
		origin.x + ceilf(page.size.width * scale) - 1,
		origin.y + ceilf(page.size.height * scale) - 1);
	// a little beyond the page, so ink at its edge isn't cut off sharply
	// at a pixel the page frame rounds away
	BRect clip = frame.InsetByCopy(-1, -1) & updateRect;
	if (!clip.IsValid())
		return;
	// shortcut: every element's bounds are worked out on each Draw(), so a
	// small invalidated area still costs a pass over all the page's points;
	// keep bounds with the elements if pages with thousands of strokes lag.
	view->PushState();
	view->ClipToRect(clip);
	for (const pp::Layer& layer : page.layers) {
		if (!layer.visible)
			continue;
		for (const pp::Element& element : layer.elements) {
			BRect bounds = ToView(MeasuredBounds(element), scale, origin);
			if (bounds.InsetByCopy(-2, -2).Intersects(updateRect))
				DrawElement(view, element, scale, origin);
		}
	}
	view->PopState();
}


// #pragma mark - DrawJournalPage


void
DrawJournalPage(BView* view, const pp::JournalPage& page, float scale,
	BPoint origin, const BBitmap* pdfRender)
{
	BRect frame(origin.x, origin.y,
		origin.x + ceilf(page.size.width * scale) - 1,
		origin.y + ceilf(page.size.height * scale) - 1);
	view->PushState();
	DrawPaperBackground(view, page, scale, origin, frame);
	if (page.background.kind == pp::kBackgroundPdf && pdfRender != NULL) {
		view->DrawBitmap(pdfRender, pdfRender->Bounds(), frame,
			B_FILTER_BITMAP_BILINEAR);
	}
	DrawPageElements(view, page, scale, origin, frame);
	view->PopState();
}
