/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Journal export to PDF: paper pages are drawn from scratch; pages on the
// background PDF are copied from it (grafted), so their text and
// PowerPage's OCR layer stay searchable, and get the annotations on top as
// one form XObject. Everything is drawn through MuPDF's PDF-writing device
// in page space (as displayed), so strokes stay vectors.
//
// Clean-room: what to draw (dash lengths, the highlighter's multiply
// blend, text placement) measured from PDFs exported by xournalpp 1.3.8
// run as a black box; no Xournal++ code was read.

#include "EngineInternal.h"
#include "CanvasGeometry.h"
#include "Journal.h"

#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>


namespace pp {


namespace {


// These take a const pointer in newer MuPDF versions, a plain one in
// older ones.
void DropPath(fz_context* ctx, fz_path* path) { fz_drop_path(ctx, path); }
void DropStrokeState(fz_context* ctx, fz_stroke_state* state)
	{ fz_drop_stroke_state(ctx, state); }
void DropText(fz_context* ctx, fz_text* text) { fz_drop_text(ctx, text); }

typedef MuRef<fz_path, DropPath> PathRef;
typedef MuRef<fz_stroke_state, DropStrokeState> StrokeStateRef;
typedef MuRef<fz_text, DropText> TextRef;
typedef MuRef<fz_font, fz_drop_font> FontRef;
typedef MuRef<pdf_document, pdf_drop_document> PdfRef;
typedef MuRef<pdf_graft_map, pdf_drop_graft_map> GraftMapRef;


// As Xournal++ exports them, in points whatever the line width.
const float kDash[] = {6, 3};
const float kDot[] = {0.5f, 3};
const float kDashDot[] = {6, 3, 0.5f, 3};
// The highlighter is drawn at this alpha whatever its colour says.
const float kHighlighterAlpha = 0x7f / 255.0f;
// Text: first baseline 1.08 em below the top, lines 1.36 em apart (as
// TextBounds() in Element.cpp).
const float kTextAscent = 1.08f;
const float kTextLineHeight = 1.36f;


void
ToRgb(uint32_t color, float rgb[3])
{
	rgb[0] = ((color >> 16) & 0xff) / 255.0f;
	rgb[1] = ((color >> 8) & 0xff) / 255.0f;
	rgb[2] = (color & 0xff) / 255.0f;
}


class Painter {
public:
								Painter(fz_context* ctx, fz_device* device)
									: fContext(ctx), fDevice(device) {}

			void				Page(const JournalPage& page,
									bool background);

private:
			void				_Polyline(const std::vector<PointF>& points,
									float width, CapStyle cap,
									LineStyle style, uint32_t color,
									float alpha);
			void				_Fill(const std::vector<PointF>& points,
									uint32_t color, float alpha);
			void				_Stroke(const Stroke& stroke);
			void				_Text(const TextElement& text);
			void				_Image(const std::string& png, RectF rect);
			fz_font*			_Font(const std::string& family);

			fz_context*			fContext;
			fz_device*			fDevice;
			FontRef				fFonts[3];
};


void
Painter::Page(const JournalPage& page, bool background)
{
	fz_context* ctx = fContext;
	if (background) {
		const Background& paper = page.background;
		std::vector<PointF> box = {{0, 0}, {page.size.width, 0},
			{page.size.width, page.size.height}, {0, page.size.height}};
		_Fill(box, paper.kind == kBackgroundPaper ? paper.color : 0xffffffff,
			1);
		if (paper.kind == kBackgroundImage)
			_Image(paper.png, {0, 0, page.size.width, page.size.height});

		// The ruling, lines of the same look in one path.
		// Dots become zero-length lines, which round caps draw as dots.
		PaperRuling ruling;
		ComputePaperRuling(paper, page.size, &ruling);
		std::vector<PaperLine> lines = ruling.lines;
		for (const PaperDot& dot : ruling.dots) {
			PaperLine line;
			line.a = line.b = dot.center;
			line.width = dot.diameter;
			line.color = dot.color;
			lines.push_back(line);
		}
		for (size_t i = 0; i < lines.size();) {
			size_t end = i + 1;
			while (end < lines.size() && lines[end].width == lines[i].width
				&& lines[end].color == lines[i].color)
				end++;
			PathRef path;
			StrokeStateRef state;
			float rgb[3];
			ToRgb(lines[i].color, rgb);
			bool dots = lines[i].a.x == lines[i].b.x
				&& lines[i].a.y == lines[i].b.y;
			Mu(ctx, [&] {
				*path.Out() = fz_new_path(ctx);
				for (size_t k = i; k < end; k++) {
					fz_moveto(ctx, path.Get(), lines[k].a.x, lines[k].a.y);
					fz_lineto(ctx, path.Get(), lines[k].b.x, lines[k].b.y);
				}
				*state.Out() = fz_new_stroke_state(ctx);
				state->linewidth = lines[i].width;
				fz_linecap cap = dots ? FZ_LINECAP_ROUND : FZ_LINECAP_BUTT;
				state->start_cap = state->end_cap = state->dash_cap = cap;
				fz_stroke_path(ctx, fDevice, path.Get(), state.Get(),
					fz_identity, fz_device_rgb(ctx), rgb, 1,
					fz_default_color_params);
			});
			i = end;
		}
	}

	for (const Layer& layer : page.layers) {
		if (!layer.visible)
			continue;
		for (const Element& element : layer.elements) {
			if (const Stroke* stroke = std::get_if<Stroke>(&element))
				_Stroke(*stroke);
			else if (const TextElement* text
					= std::get_if<TextElement>(&element))
				_Text(*text);
			else {
				const ImageElement& image = std::get<ImageElement>(element);
				_Image(image.png, image.rect);
			}
		}
	}
}


void
Painter::_Polyline(const std::vector<PointF>& points, float width,
	CapStyle cap, LineStyle style, uint32_t color, float alpha)
{
	fz_context* ctx = fContext;
	const float* dashes = nullptr;
	int dashCount = 0;
	switch (style) {
		case kLineSolid:
			break;
		case kLineDash:
			dashes = kDash;
			dashCount = 2;
			break;
		case kLineDot:
			dashes = kDot;
			dashCount = 2;
			break;
		case kLineDashDot:
			dashes = kDashDot;
			dashCount = 4;
			break;
	}
	static const fz_linecap kCaps[] = {FZ_LINECAP_ROUND, FZ_LINECAP_BUTT,
		FZ_LINECAP_SQUARE};
	float rgb[3];
	ToRgb(color, rgb);
	PathRef path;
	StrokeStateRef state;
	Mu(ctx, [&] {
		*path.Out() = fz_new_path(ctx);
		fz_moveto(ctx, path.Get(), points[0].x, points[0].y);
		for (size_t i = 1; i < points.size(); i++)
			fz_lineto(ctx, path.Get(), points[i].x, points[i].y);
		*state.Out() = fz_new_stroke_state_with_dash_len(ctx, dashCount);
		state->linewidth = width;
		state->start_cap = state->end_cap = state->dash_cap = kCaps[cap];
		state->linejoin = FZ_LINEJOIN_ROUND;
		state->dash_len = dashCount;
		for (int i = 0; i < dashCount; i++)
			state->dash_list[i] = dashes[i];
		fz_stroke_path(ctx, fDevice, path.Get(), state.Get(), fz_identity,
			fz_device_rgb(ctx), rgb, alpha, fz_default_color_params);
	});
}


void
Painter::_Fill(const std::vector<PointF>& points, uint32_t color, float alpha)
{
	fz_context* ctx = fContext;
	float rgb[3];
	ToRgb(color, rgb);
	PathRef path;
	Mu(ctx, [&] {
		*path.Out() = fz_new_path(ctx);
		fz_moveto(ctx, path.Get(), points[0].x, points[0].y);
		for (size_t i = 1; i < points.size(); i++)
			fz_lineto(ctx, path.Get(), points[i].x, points[i].y);
		fz_closepath(ctx, path.Get());
		fz_fill_path(ctx, fDevice, path.Get(), 0, fz_identity,
			fz_device_rgb(ctx), rgb, alpha, fz_default_color_params);
	});
}


void
Painter::_Stroke(const Stroke& stroke)
{
	if (stroke.points.size() < 2)
		return;
	bool highlighter = stroke.tool == kStrokeHighlighter;
	float alpha = highlighter ? kHighlighterAlpha
		: (stroke.color >> 24) / 255.0f;
	if (stroke.fillAlpha > 0)
		_Fill(stroke.points, stroke.color, stroke.fillAlpha / 255.0f);
	if (stroke.widths.empty()) {
		_Polyline(stroke.points, stroke.width, stroke.cap, stroke.style,
			stroke.color, alpha);
	} else {
		// Pressure: each segment at its own width.
		for (size_t i = 0; i + 1 < stroke.points.size(); i++) {
			_Polyline({stroke.points[i], stroke.points[i + 1]},
				stroke.SegmentWidth(i), stroke.cap, stroke.style,
				stroke.color, alpha);
		}
	}
}


fz_font*
Painter::_Font(const std::string& family)
{
	// shortcut: the PDF base fonts by family kind (sans, serif, mono), no
	// bold or italic; embed the canvas's real font if layouts must match.
	int index = 0;
	if (family.find("Mono") != std::string::npos
		|| family.find("Courier") != std::string::npos)
		index = 2;
	else if (family.find("Serif") != std::string::npos
		&& family.find("Sans") == std::string::npos)
		index = 1;
	static const char* const kNames[] = {"Helvetica", "Times-Roman",
		"Courier"};
	if (!fFonts[index]) {
		fz_context* ctx = fContext;
		const char* name = kNames[index];
		Mu(ctx, [&] {
			*fFonts[index].Out() = fz_new_base14_font(ctx, name);
		});
	}
	return fFonts[index].Get();
}


void
Painter::_Text(const TextElement& text)
{
	fz_context* ctx = fContext;
	fz_font* font = _Font(text.font);
	float rgb[3];
	ToRgb(text.color, rgb);
	float alpha = (text.color >> 24) / 255.0f;
	std::vector<int> codes = DecodeUtf8(text.text);
	float size = text.size;
	PointF origin = text.origin;
	TextRef fzText;
	Mu(ctx, [&] {
		*fzText.Out() = fz_new_text(ctx);
		float x = origin.x;
		float y = origin.y + kTextAscent * size;
		for (int c : codes) {
			if (c == '\n') {
				x = origin.x;
				y += kTextLineHeight * size;
				continue;
			}
			// Characters the base font lacks come from MuPDF's fallback
			// fonts (Noto), when it was built with them.
			fz_font* used = font;
			int glyph = fz_encode_character_with_fallback(ctx, font, c, 0,
				FZ_LANG_UNSET, &used);
			fz_matrix trm = fz_make_matrix(size, 0, 0, -size, x, y);
			fz_show_glyph(ctx, fzText.Get(), used, trm, glyph, c, 0, 0,
				FZ_BIDI_LTR, FZ_LANG_UNSET);
			x += fz_advance_glyph(ctx, used, glyph, 0) * size;
		}
		fz_fill_text(ctx, fDevice, fzText.Get(), fz_identity,
			fz_device_rgb(ctx), rgb, alpha, fz_default_color_params);
	});
}


void
Painter::_Image(const std::string& png, RectF rect)
{
	if (png.empty() || rect.Width() <= 0 || rect.Height() <= 0)
		return;
	fz_context* ctx = fContext;
	BufferRef buffer;
	ImageRef image;
	const unsigned char* bytes = (const unsigned char*)png.data();
	size_t size = png.size();
	fz_matrix ctm = fz_make_matrix(rect.Width(), 0, 0, rect.Height(),
		rect.left, rect.top);
	try {
		Mu(ctx, [&] {
			*buffer.Out() = fz_new_buffer_from_copied_data(ctx, bytes, size);
			*image.Out() = fz_new_image_from_buffer(ctx, buffer.Get());
		});
	} catch (const MuError&) {
		// A damaged image is left out rather than failing the export.
		return;
	}
	Mu(ctx, [&] {
		fz_fill_image(ctx, fDevice, image.Get(), ctm, 1,
			fz_default_color_params);
	});
}


// Draws a page through a PDF-writing device; the content stream and
// resources it made go to _resources and _contents.
void
DrawPage(fz_context* ctx, pdf_document* pdf, const JournalPage& page,
	SizeF size, bool background, ObjRef* _resources, BufferRef* _contents)
{
	DeviceRef device;
	fz_rect mediabox = fz_make_rect(0, 0, size.width, size.height);
	Mu(ctx, [&] {
		*device.Out() = pdf_page_write(ctx, pdf, mediabox,
			_resources->Out(), _contents->Out());
	});
	Painter(ctx, device.Get()).Page(page, background);
	Mu(ctx, [&] { fz_close_device(ctx, device.Get()); });

	// The highlighter multiplies, so text under it stays dark. MuPDF's
	// PDF device writes blend groups wrongly (1.25: the blend state lands
	// outside /ExtGState), so the highlighter's alpha state gets the blend
	// mode instead.
	// shortcut: a pen stroke with exactly the highlighter's alpha
	// multiplies too; mark highlighter states some other way if it shows.
	pdf_obj* resources = _resources->Get();
	Mu(ctx, [&] {
		pdf_obj* states = pdf_dict_get(ctx, resources, PDF_NAME(ExtGState));
		for (int i = 0; i < pdf_dict_len(ctx, states); i++) {
			pdf_obj* state = pdf_dict_get_val(ctx, states, i);
			float alpha = pdf_dict_get_real(ctx, state, PDF_NAME(CA));
			// The blend mode stays in the graphics state: every state
			// sets one.
			bool multiply = fabsf(alpha - kHighlighterAlpha) < 0.001f;
			pdf_dict_put(ctx, state, PDF_NAME(BM),
				multiply ? PDF_NAME(Multiply) : PDF_NAME(Normal));
		}
	});
}


bool
SameFile(const std::string& a, const std::string& b)
{
	if (a == b)
		return true;
	char realA[PATH_MAX];
	char realB[PATH_MAX];
	return realpath(a.c_str(), realA) != nullptr
		&& realpath(b.c_str(), realB) != nullptr
		&& strcmp(realA, realB) == 0;
}


bool
HasVisibleElements(const JournalPage& page)
{
	for (const Layer& layer : page.layers) {
		if (layer.visible && !layer.elements.empty())
			return true;
	}
	return false;
}


// Puts the annotations over a page copied from the background PDF: the
// page's own content wrapped in q/Q (so whatever state it leaves can't
// move ours), then a form XObject drawn in page space as displayed.
void
OverlayPage(fz_context* ctx, pdf_document* pdf, int index,
	const JournalPage& page)
{
	pdf_obj* object = nullptr;
	fz_rect mediabox;
	fz_matrix ctm;
	Mu(ctx, [&] {
		object = pdf_lookup_page_obj(ctx, pdf, index);
		pdf_page_obj_transform(ctx, object, &mediabox, &ctm);
	});
	fz_rect bounds = fz_transform_rect(mediabox, ctm);
	SizeF size = {bounds.x1 - bounds.x0, bounds.y1 - bounds.y0};

	ObjRef resources;
	BufferRef contents;
	DrawPage(ctx, pdf, page, size, false, &resources, &contents);

	// The device writes y up from the bottom of a size.width x
	// size.height page; the form's matrix takes that to the page's user
	// space through its own rotation.
	fz_matrix flip = fz_make_matrix(1, 0, 0, -1, 0, size.height);
	fz_matrix matrix = fz_concat(flip, fz_invert_matrix(ctm));
	fz_rect bbox = fz_make_rect(0, 0, size.width, size.height);
	pdf_obj* xobjects = OwnResourceDict(ctx, pdf, object, PDF_NAME(XObject));
	char name[32];
	Mu(ctx, [&] {
		strcpy(name, "PPJournal");
		for (int i = 1; pdf_dict_gets(ctx, xobjects, name) != nullptr; i++)
			snprintf(name, sizeof(name), "PPJournal%d", i);
		pdf_obj* form = pdf_new_xobject(ctx, pdf, bbox, matrix,
			resources.Get(), contents.Get());
		pdf_dict_puts_drop(ctx, xobjects, name, form);
	});
	AddContentStream(ctx, pdf, object, "q\n", true);
	AddContentStream(ctx, pdf, object, std::string("Q\n/") + name + " Do\n",
		false);
}


}	// namespace


Status
Journal::ExportPdf(const std::string& path, const std::vector<int>& pages)
	const
{
	if (path.empty())
		return Status(kStatusBadValue);
	std::vector<int> indexes = pages;
	if (indexes.empty()) {
		for (int i = 0; i < (int)fPages.size(); i++)
			indexes.push_back(i);
	}
	for (int index : indexes) {
		if (index < 0 || index >= (int)fPages.size())
			return Status(kStatusBadValue);
	}
	// Export never overwrites the PDF being annotated.
	if (fPdf != nullptr && SameFile(fPdf->Path(), path))
		return Status(kStatusBadValue, "The export would replace the "
			"background PDF; choose another name.");

	std::string temporary = path + ".powerpage-tmp";
	try {
		fz_context* ctx = ThreadContext();
		PdfRef out;
		GraftMapRef map;
		Mu(ctx, [&] { *out.Out() = pdf_create_document(ctx); });

		// The source's lock per page only, so the window can go on drawing
		// it. A save meanwhile replaces its pdf_document; a graft map takes
		// objects from one document only.
		Document::Impl* source = fPdf != nullptr ? fPdf->GetImpl() : nullptr;
		pdf_document* mapped = nullptr;
		for (int index : indexes) {
			const JournalPage& page = fPages[index];
			int pdfPage = page.background.pdfPage;
			int count = 0;
			Mu(ctx, [&] { count = pdf_count_pages(ctx, out.Get()); });
			if (page.background.kind == kBackgroundPdf && source != nullptr) {
				std::unique_lock<std::recursive_mutex> lock(source->lock);
				if (source->ValidPage(pdfPage)) {
					pdf_document* from = source->pdf;
					if (from != mapped) {
						Mu(ctx, [&] {
							*map.Out() = pdf_new_graft_map(ctx, out.Get());
						});
						mapped = from;
					}
					Mu(ctx, [&] {
						pdf_graft_mapped_page(ctx, map.Get(), count, from,
							pdfPage);
					});
					lock.unlock();
					if (HasVisibleElements(page))
						OverlayPage(ctx, out.Get(), count, page);
					continue;
				}
			}
			ObjRef resources;
			BufferRef contents;
			DrawPage(ctx, out.Get(), page, page.size, true, &resources,
				&contents);
			fz_rect mediabox = fz_make_rect(0, 0, page.size.width,
				page.size.height);
			ObjRef object;
			Mu(ctx, [&] {
				*object.Out() = pdf_add_page(ctx, out.Get(), mediabox, 0,
					resources.Get(), contents.Get());
				pdf_insert_page(ctx, out.Get(), count, object.Get());
			});
		}

		pdf_write_options options;
		memcpy(&options, &pdf_default_write_options, sizeof(options));
		options.do_garbage = 1;
		options.do_compress = 1;
		options.do_compress_images = 1;
		options.do_compress_fonts = 1;
		const char* ctemporary = temporary.c_str();
		Mu(ctx, [&] { pdf_save_document(ctx, out.Get(), ctemporary, &options); });
	} catch (const std::exception& error) {
		remove(temporary.c_str());
		return StatusFromException(error, kStatusIOError);
	}
	if (!ReplaceFile(temporary, path)) {
		return Status(kStatusIOError, "\"" + path + "\" could not be "
			"written.");
	}
	return Status();
}


}	// namespace pp
