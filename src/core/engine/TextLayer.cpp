/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The invisible OCR text layer.
//
// Recognised words are written as text in render mode 3 (invisible) over
// the page image, so that viewers can select and search them while the
// page looks exactly as before. The font is our own minimal Type 3 font:
// every code draws nothing and is 0.5 em wide, with a font box from -0.2 to
// 0.8 em, and a ToUnicode map tells viewers which character each code is.
// Each word gets its own text matrix that stretches it over the word's
// width (and a following space up to the next word, so phrases search
// across words) and its line's height. A font has 255 codes; a page that
// needs more characters gets more fonts. A word recognised on a crooked page
// that was left crooked (OcrWord::angle) is set along its line, turned like
// it, so selection and search boxes lie over the printed word.
//
// The page's own content streams are not touched: the layer is one stream
// appended to /Contents, with a stream holding "q" put before the original
// ones (and "Q" starting ours) so that whatever graphics state the page
// leaves behind can't move the text. The page dictionary records both
// streams under /PowerPageOCR so that a later run can replace the layer.
// The visible outputs (OcrOutput.cpp) take the same shape, so
// RemoveOcrLayer() takes any of them off.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>


namespace pp {


const char* const kOcrFontName = "PowerPageOCR";
const char* const kOcrFontPrefix = "PPOcr";


namespace {


const char* const kLayerKey = "PowerPageOCR";
const float kGlyphWidth = 0.5f;		// em
const float kDescent = 0.2f;		// em below the baseline


}	// namespace


std::string
PdfNumber(float value)
{
	char buffer[32];
	snprintf(buffer, sizeof(buffer), "%.3f", value);
	// Trim trailing zeros: "12.500" -> "12.5", "3.000" -> "3".
	char* end = buffer + strlen(buffer) - 1;
	while (end > buffer && *end == '0')
		*end-- = '\0';
	if (*end == '.')
		*end = '\0';
	if (strcmp(buffer, "-0") == 0)
		return "0";
	return buffer;
}


std::map<int, OcrLineFrame>
OcrLineFrames(const std::vector<OcrWord>& words)
{
	std::map<int, OcrLineFrame> frames;
	for (const OcrWord& word : words) {
		auto found = frames.find(word.line);
		if (found == frames.end()) {
			OcrLineFrame frame;
			// Clockwise on the page, whose y axis points down.
			float radians = word.angle * (float)M_PI / 180;
			frame.u = fz_make_point(cosf(radians), sinf(radians));
			frame.v = fz_make_point(-frame.u.y, frame.u.x);
			frame.top = 1e30f;
			frame.bottom = -1e30f;
			found = frames.emplace(word.line, frame).first;
		}
		OcrSpan span = OcrWordSpan(word, found->second);
		found->second.top = std::min(found->second.top, span.top);
		found->second.bottom = std::max(found->second.bottom, span.bottom);
	}
	return frames;
}


OcrSpan
OcrWordSpan(const OcrWord& word, const OcrLineFrame& frame)
{
	// The upright box is turned about its centre, so the centre is where it
	// is on the page and the sides keep their lengths along u and v.
	fz_point centre = fz_make_point((word.box.left + word.box.right) / 2,
		(word.box.top + word.box.bottom) / 2);
	float along = centre.x * frame.u.x + centre.y * frame.u.y;
	float across = centre.x * frame.v.x + centre.y * frame.v.y;
	OcrSpan span;
	span.left = along - word.box.Width() / 2;
	span.right = along + word.box.Width() / 2;
	span.top = across - word.box.Height() / 2;
	span.bottom = across + word.box.Height() / 2;
	return span;
}


fz_point
OcrFramePoint(const OcrLineFrame& frame, float along, float across)
{
	return fz_make_point(along * frame.u.x + across * frame.v.x,
		along * frame.u.y + across * frame.v.y);
}


namespace {


void
AppendUtf16Hex(std::string& out, int c)
{
	char buffer[16];
	if (c >= 0x10000) {
		c -= 0x10000;
		snprintf(buffer, sizeof(buffer), "%04X%04X", 0xd800 + (c >> 10),
			0xdc00 + (c & 0x3ff));
	} else
		snprintf(buffer, sizeof(buffer), "%04X", c);
	out += buffer;
}


std::string
ToUnicodeCMap(const std::vector<int>& codePoints)
{
	std::string cmap =
		"/CIDInit /ProcSet findresource begin\n"
		"12 dict begin\n"
		"begincmap\n"
		"/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 "
			">> def\n"
		"/CMapName /PowerPageOCR-UCS def\n"
		"/CMapType 2 def\n"
		"1 begincodespacerange\n<00> <FF>\nendcodespacerange\n";
	// At most 100 entries per block.
	for (size_t start = 0; start < codePoints.size(); start += 100) {
		size_t end = std::min(codePoints.size(), start + 100);
		cmap += std::to_string(end - start) + " beginbfchar\n";
		for (size_t i = start; i < end; i++) {
			char code[8];
			snprintf(code, sizeof(code), "<%02X> <", (unsigned)(i + 1));
			cmap += code;
			AppendUtf16Hex(cmap, codePoints[i]);
			cmap += ">\n";
		}
		cmap += "endbfchar\n";
	}
	cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\n"
		"end\n";
	return cmap;
}


// Makes one glyphless font for these code points (codes 1..n).
pdf_obj*
AddFont(fz_context* ctx, pdf_document* pdf, const std::vector<int>& codePoints)
{
	static const char kGlyph[] = "500 0 0 -200 500 800 d1\n";
	std::string cmap = ToUnicodeCMap(codePoints);
	int count = (int)codePoints.size();
	pdf_obj* result = nullptr;
	BufferRef glyphData;
	BufferRef cmapData;
	ObjRef font;
	Mu(ctx, [&] {
		*glyphData.Out() = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char*)kGlyph, sizeof(kGlyph) - 1);
		*cmapData.Out() = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char*)cmap.data(), cmap.size());

		*font.Out() = pdf_new_dict(ctx, pdf, 12);
		pdf_obj* f = font.Get();
		pdf_dict_put(ctx, f, PDF_NAME(Type), PDF_NAME(Font));
		pdf_dict_put(ctx, f, PDF_NAME(Subtype), PDF_NAME(Type3));
		pdf_dict_put_name(ctx, f, PDF_NAME(Name), kOcrFontName);
		pdf_dict_put_rect(ctx, f, PDF_NAME(FontBBox),
			fz_make_rect(0, -200, 500, 800));
		pdf_dict_put_matrix(ctx, f, PDF_NAME(FontMatrix),
			fz_make_matrix(0.001f, 0, 0, 0.001f, 0, 0));
		pdf_obj* procs = pdf_dict_put_dict(ctx, f, PDF_NAME(CharProcs), 1);
		pdf_dict_puts_drop(ctx, procs, "g",
			pdf_add_stream(ctx, pdf, glyphData.Get(), nullptr, 0));
		pdf_obj* encoding = pdf_dict_put_dict(ctx, f, PDF_NAME(Encoding), 2);
		pdf_dict_put(ctx, encoding, PDF_NAME(Type), PDF_NAME(Encoding));
		pdf_obj* differences = pdf_dict_put_array(ctx, encoding,
			PDF_NAME(Differences), count + 1);
		pdf_array_push_int(ctx, differences, 1);
		for (int i = 0; i < count; i++)
			pdf_array_push_name(ctx, differences, "g");
		pdf_dict_put_int(ctx, f, PDF_NAME(FirstChar), 1);
		pdf_dict_put_int(ctx, f, PDF_NAME(LastChar), count);
		pdf_obj* widths = pdf_dict_put_array(ctx, f, PDF_NAME(Widths), count);
		for (int i = 0; i < count; i++)
			pdf_array_push_int(ctx, widths, 500);
		pdf_dict_put_dict(ctx, f, PDF_NAME(Resources), 1);
		pdf_dict_put_drop(ctx, f, PDF_NAME(ToUnicode),
			pdf_add_stream(ctx, pdf, cmapData.Get(), nullptr, 0));
		result = pdf_add_object(ctx, pdf, f);
	});
	return result;
}


bool
SameObject(fz_context* ctx, pdf_obj* a, pdf_obj* b)
{
	return pdf_is_indirect(ctx, a) && pdf_is_indirect(ctx, b)
		&& pdf_to_num(ctx, a) == pdf_to_num(ctx, b);
}


}	// namespace


pdf_obj*
OwnResourceDict(fz_context* ctx, pdf_document* pdf, pdf_obj* page,
	pdf_obj* key)
{
	pdf_obj* result = nullptr;
	Mu(ctx, [&] {
		pdf_obj* resources = pdf_dict_get(ctx, page, PDF_NAME(Resources));
		if (resources == nullptr || pdf_is_indirect(ctx, resources)) {
			pdf_obj* source = pdf_dict_get_inheritable(ctx, page,
				PDF_NAME(Resources));
			pdf_obj* copy = pdf_is_dict(ctx, source)
				? pdf_copy_dict(ctx, source) : pdf_new_dict(ctx, pdf, 4);
			pdf_dict_put_drop(ctx, page, PDF_NAME(Resources), copy);
			resources = copy;
		}
		pdf_obj* sub = pdf_dict_get(ctx, resources, key);
		if (sub == nullptr || pdf_is_indirect(ctx, sub)) {
			pdf_obj* copy = pdf_is_dict(ctx, sub) ? pdf_copy_dict(ctx, sub)
				: pdf_new_dict(ctx, pdf, 4);
			pdf_dict_put_drop(ctx, resources, key, copy);
			sub = copy;
		}
		result = sub;
	});
	return result;
}


pdf_obj*
AddContentStream(fz_context* ctx, pdf_document* pdf, pdf_obj* page,
	const std::string& data, bool prepend)
{
	BufferRef buffer;
	pdf_obj* result = nullptr;
	Mu(ctx, [&] {
		*buffer.Out() = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char*)data.data(), data.size());
		pdf_obj* stream = pdf_add_stream(ctx, pdf, buffer.Get(), nullptr, 0);
		pdf_obj* contents = pdf_dict_get(ctx, page, PDF_NAME(Contents));
		// A new array of our own: the old one may be shared.
		pdf_obj* array = pdf_new_array(ctx, pdf, 4);
		if (prepend)
			pdf_array_push(ctx, array, stream);
		if (pdf_is_array(ctx, contents)) {
			int n = pdf_array_len(ctx, contents);
			for (int i = 0; i < n; i++)
				pdf_array_push(ctx, array, pdf_array_get(ctx, contents, i));
		} else if (contents != nullptr)
			pdf_array_push(ctx, array, contents);
		if (!prepend)
			pdf_array_push(ctx, array, stream);
		pdf_dict_put_drop(ctx, page, PDF_NAME(Contents), array);
		result = stream;
		pdf_drop_obj(ctx, stream);
	});
	return result;
}


bool
RemoveOcrLayer(fz_context* ctx, Document::Impl& impl, int page)
{
	pdf_obj* object = impl.PageObject(ctx, page);
	pdf_document* pdf = impl.pdf;
	bool removed = false;
	Mu(ctx, [&] {
		pdf_obj* layer = pdf_dict_gets(ctx, object, kLayerKey);
		if (!pdf_is_array(ctx, layer))
			return;
		pdf_obj* contents = pdf_dict_get(ctx, object, PDF_NAME(Contents));
		if (pdf_is_array(ctx, contents)) {
			pdf_obj* array = pdf_new_array(ctx, pdf, 4);
			int n = pdf_array_len(ctx, contents);
			for (int i = 0; i < n; i++) {
				pdf_obj* item = pdf_array_get(ctx, contents, i);
				bool ours = false;
				for (int k = 0; k < pdf_array_len(ctx, layer); k++) {
					if (SameObject(ctx, item, pdf_array_get(ctx, layer, k)))
						ours = true;
				}
				if (!ours)
					pdf_array_push(ctx, array, item);
			}
			pdf_dict_put_drop(ctx, object, PDF_NAME(Contents), array);
		}
		pdf_dict_dels(ctx, object, kLayerKey);
		removed = true;
	});
	if (!removed)
		return false;

	pdf_obj* fonts = OwnResourceDict(ctx, pdf, object, PDF_NAME(Font));
	Mu(ctx, [&] {
		for (int i = pdf_dict_len(ctx, fonts) - 1; i >= 0; i--) {
			const char* name = pdf_to_name(ctx, pdf_dict_get_key(ctx, fonts,
				i));
			if (strncmp(name, kOcrFontPrefix, strlen(kOcrFontPrefix)) == 0)
				pdf_dict_dels(ctx, fonts, name);
		}
	});
	return true;
}


void
AddOcrStreams(fz_context* ctx, Document::Impl& impl, int page,
	const std::string& before, const std::string& after)
{
	pdf_document* pdf = impl.pdf;
	pdf_obj* object = impl.PageObject(ctx, page);
	pdf_obj* pre = AddContentStream(ctx, pdf, object, before, true);
	pdf_obj* post = AddContentStream(ctx, pdf, object, after, false);
	Mu(ctx, [&] {
		pdf_dict_puts_drop(ctx, object, kLayerKey, pdf_new_array(ctx, pdf, 2));
		pdf_obj* array = pdf_dict_gets(ctx, object, kLayerKey);
		pdf_array_push(ctx, array, pre);
		pdf_array_push(ctx, array, post);
	});
}


void
AddOcrLayer(fz_context* ctx, Document::Impl& impl, int page,
	const std::vector<OcrWord>& words)
{
	RemoveOcrLayer(ctx, impl, page);
	if (words.empty())
		return;

	pdf_document* pdf = impl.pdf;
	pdf_obj* object = impl.PageObject(ctx, page);
	fz_matrix toUser = impl.PageToUser(ctx, page);

	// Code points -> (font, code), in order of first use.
	std::map<int, std::pair<int, int>> codes;
	std::vector<std::vector<int>> fonts;
	auto codeFor = [&](int c) {
		auto found = codes.find(c);
		if (found != codes.end())
			return found->second;
		if (fonts.empty() || fonts.back().size() == 255)
			fonts.emplace_back();
		fonts.back().push_back(c);
		std::pair<int, int> code((int)fonts.size() - 1,
			(int)fonts.back().size());
		codes[c] = code;
		return code;
	};

	// Words of a line share its height and baseline, so that viewers
	// which group text by size and baseline (Poppler) read the line as one.
	std::map<int, OcrLineFrame> frames = OcrLineFrames(words);

	std::string text = "Q\nBT\n3 Tr\n";
	for (size_t i = 0; i < words.size(); i++) {
		const OcrWord& word = words[i];
		std::vector<int> chars = DecodeUtf8(word.text);
		if (chars.empty())
			continue;
		const OcrLineFrame& frame = frames[word.line];
		OcrSpan span = OcrWordSpan(word, frame);
		float left = span.left;
		float width = std::max(span.right - span.left, 0.1f);
		float height = std::max(frame.bottom - frame.top, 1.0f);
		// A space after the word, reaching to the next word on its line.
		if (i + 1 < words.size() && words[i + 1].line == word.line) {
			float next = OcrWordSpan(words[i + 1], frame).left;
			if (next > span.right) {
				chars.push_back(' ');
				width = next - left;
			}
		}
		float horizontal = width / (chars.size() * kGlyphWidth);
		float baseline = frame.bottom - kDescent * height;
		fz_point origin = OcrFramePoint(frame, left, baseline);
		fz_matrix matrix = fz_concat(
			fz_make_matrix(horizontal * frame.u.x, horizontal * frame.u.y,
				-height * frame.v.x, -height * frame.v.y, origin.x, origin.y),
			toUser);

		int currentFont = -1;
		bool open = false;
		bool positioned = false;
		for (int c : chars) {
			std::pair<int, int> code = codeFor(c);
			if (code.first != currentFont) {
				if (open)
					text += "> Tj\n";
				text += "/" + std::string(kOcrFontPrefix)
					+ std::to_string(code.first + 1) + " 1 Tf\n";
				if (!positioned) {
					text += PdfNumber(matrix.a) + " " + PdfNumber(matrix.b)
						+ " " + PdfNumber(matrix.c) + " "
						+ PdfNumber(matrix.d) + " " + PdfNumber(matrix.e) + " "
						+ PdfNumber(matrix.f) + " Tm\n";
					positioned = true;
				}
				text += "<";
				open = true;
				currentFont = code.first;
			}
			char hex[4];
			snprintf(hex, sizeof(hex), "%02X", code.second);
			text += hex;
		}
		if (open)
			text += "> Tj\n";
	}
	text += "ET\n";

	pdf_obj* fontDict = OwnResourceDict(ctx, pdf, object, PDF_NAME(Font));
	for (size_t i = 0; i < fonts.size(); i++) {
		pdf_obj* font = AddFont(ctx, pdf, fonts[i]);
		std::string name = kOcrFontPrefix + std::to_string(i + 1);
		const char* cname = name.c_str();
		Mu(ctx, [&] { pdf_dict_puts_drop(ctx, fontDict, cname, font); });
	}

	AddOcrStreams(ctx, impl, page, "q\n", text);
}


}	// namespace pp
