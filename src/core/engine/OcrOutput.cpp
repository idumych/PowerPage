/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// What text recognition writes onto a page, for each OcrOutput.
//
// Every output takes the invisible layer's shape (TextLayer.cpp): a stream
// starting with "q" before the page's own content, one starting with "Q"
// after it, both listed under /PowerPageOCR, and fonts named PPOcr*. The
// page's own content is never changed, only hidden, so RemoveOcrLayer()
// takes any output off and gives back the page as it was; that is how a
// second run (of any output type), and straightening, replace the first.
//
// - kOcrSearchableImage: the invisible layer, AddOcrLayer().
// - kOcrEditableText: after the page's content, white over each line of
//   text (a box along the line, turned with it), then the words as visible
//   text: Helvetica, sized to the line's capitals, set from the line's
//   start to its end with even gaps, in the colour of the word's ink.
//   What isn't a text line stays as it was, pictures included.
// - kOcrFinePageContent: before the page's content, white over the whole
//   page and a clip to the picture regions, so that of the page's own
//   content only the pictures show, at their own quality (the scan's image
//   is drawn as it is, not re-encoded); then the text as above.
//
// Text: characters Windows-1252 (WinAnsi) has use the standard Helvetica,
// not embedded; others the same font embedded as a CID font (MuPDF's
// pdf_add_cid_font, which writes the ToUnicode map), or a fallback font
// MuPDF has for the character's script.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>


namespace pp {


namespace {


typedef MuRef<fz_font, fz_drop_font> FontRef;

// Helvetica, em: the height of capitals and ascenders above the baseline,
// and how far descenders go below it.
const float kAscent = 0.72f;
const float kDescent = 0.21f;
// Rendering resolution for the ink colours.
const float kColourDpi = 100;


// The fonts of the visible text. Slots 0 and 1 are the standard Helvetica
// and Helvetica-Bold with WinAnsiEncoding (one-byte codes), slots 2..
// embedded CID fonts (two-byte glyph ids).
class TextFonts {
public:
								TextFonts(fz_context* ctx);

			void				Encode(int c, bool bold, int* _slot,
									int* _code, float* _advance);
			bool				IsSimple(int slot) const { return slot <= 1; }
	// The slot's font object, a new reference.
			pdf_obj*			AddFont(pdf_document* pdf, int slot);

	static	std::string			Name(int slot)
									{ return kOcrFontPrefix + std::string("T")
										+ std::to_string(slot); }

private:
			fz_context*			fContext;
			FontRef				fHelvetica;
			FontRef				fBold;
	// Borrowed: fHelvetica or MuPDF's fallback fonts, kept by the context.
			std::vector<fz_font*> fCidFonts;
};


TextFonts::TextFonts(fz_context* ctx)
	:
	fContext(ctx)
{
	Mu(ctx, [&] {
		*fHelvetica.Out() = fz_new_base14_font(ctx, "Helvetica");
		*fBold.Out() = fz_new_base14_font(ctx, "Helvetica-Bold");
	});
}


void
TextFonts::Encode(int c, bool bold, int* _slot, int* _code, float* _advance)
{
	fz_context* ctx = fContext;
	fz_font* helvetica = fHelvetica.Get();
	int code = c >= 32 ? fz_windows_1252_from_unicode(c) : -1;
	if (code >= 32) {
		fz_font* simple = bold ? fBold.Get() : helvetica;
		Mu(ctx, [&] {
			int glyph = fz_encode_character(ctx, simple, c);
			*_advance = fz_advance_glyph(ctx, simple, glyph, 0);
		});
		*_slot = bold ? 1 : 0;
		*_code = code;
		return;
	}

	fz_font* font = helvetica;
	int glyph = 0;
	Mu(ctx, [&] {
		glyph = fz_encode_character_with_fallback(ctx, helvetica, c, 0, 0,
			&font);
		*_advance = fz_advance_glyph(ctx, font, glyph, 0);
	});
	// shortcut: a character no font has is drawn as .notdef and drops out
	// of the text; upgrade if a script turns up that MuPDF's fonts lack.
	auto found = std::find(fCidFonts.begin(), fCidFonts.end(), font);
	// shortcut: no bold here; add MuPDF's bold fallbacks if it matters.
	*_slot = 2 + (int)(found - fCidFonts.begin());
	if (found == fCidFonts.end())
		fCidFonts.push_back(font);
	*_code = glyph;
}


pdf_obj*
TextFonts::AddFont(pdf_document* pdf, int slot)
{
	fz_context* ctx = fContext;
	pdf_obj* result = nullptr;
	if (IsSimple(slot)) {
		Mu(ctx, [&] {
			result = pdf_add_new_dict(ctx, pdf, 4);
			pdf_dict_put(ctx, result, PDF_NAME(Type), PDF_NAME(Font));
			pdf_dict_put(ctx, result, PDF_NAME(Subtype), PDF_NAME(Type1));
			pdf_dict_put_name(ctx, result, PDF_NAME(BaseFont),
				slot == 0 ? "Helvetica" : "Helvetica-Bold");
			pdf_dict_put(ctx, result, PDF_NAME(Encoding),
				PDF_NAME(WinAnsiEncoding));
		});
	} else {
		fz_font* font = fCidFonts[slot - 2];
		Mu(ctx, [&] { result = pdf_add_cid_font(ctx, pdf, font); });
	}
	return result;
}


std::string
Point(fz_point point, fz_matrix toUser)
{
	point = fz_transform_point(point, toUser);
	return PdfNumber(point.x) + " " + PdfNumber(point.y);
}


// A closed path around these coordinates of a line frame.
std::string
FramePath(const OcrLineFrame& frame, float left, float top, float right,
	float bottom, fz_matrix toUser)
{
	return Point(OcrFramePoint(frame, left, top), toUser) + " m "
		+ Point(OcrFramePoint(frame, right, top), toUser) + " l "
		+ Point(OcrFramePoint(frame, right, bottom), toUser) + " l "
		+ Point(OcrFramePoint(frame, left, bottom), toUser) + " l h\n";
}


OcrLineFrame
FrameAt(float angle)
{
	OcrWord word;
	word.angle = angle;
	return OcrLineFrames({word})[0];
}


// A picture region's outline (an upright box turned by angle about its
// centre).
std::string
PicturePath(const RectF& box, float angle, fz_matrix toUser)
{
	OcrLineFrame frame = FrameAt(angle);
	OcrWord word;
	word.box = box;
	OcrSpan span = OcrWordSpan(word, frame);
	return FramePath(frame, span.left, span.top, span.right, span.bottom,
		toUser);
}


// The colour of a word's ink: the mean of the darker half of the pixels in
// its box. Black when that is grey (most text), so that a scan's grey,
// blurred ink doesn't make the text washed out.
void
InkColour(const Raster& raster, float scale, fz_rect box, float rgb[3])
{
	rgb[0] = rgb[1] = rgb[2] = 0;
	int x0 = std::max(0, (int)floorf(box.x0 * scale));
	int y0 = std::max(0, (int)floorf(box.y0 * scale));
	int x1 = std::min(raster.width, (int)ceilf(box.x1 * scale));
	int y1 = std::min(raster.height, (int)ceilf(box.y1 * scale));
	if (x1 <= x0 || y1 <= y0 || raster.channels != 3)
		return;
	int darkest = 255 * 3;
	int lightest = 0;
	for (int y = y0; y < y1; y++) {
		const uint8_t* pixel = raster.Row(y) + x0 * 3;
		for (int x = x0; x < x1; x++, pixel += 3) {
			int sum = pixel[0] + pixel[1] + pixel[2];
			darkest = std::min(darkest, sum);
			lightest = std::max(lightest, sum);
		}
	}
	if (lightest - darkest < 3 * 64)
		return;
	int threshold = (darkest + lightest) / 2;
	double total[3] = {0, 0, 0};
	int count = 0;
	for (int y = y0; y < y1; y++) {
		const uint8_t* pixel = raster.Row(y) + x0 * 3;
		for (int x = x0; x < x1; x++, pixel += 3) {
			if (pixel[0] + pixel[1] + pixel[2] >= threshold)
				continue;
			for (int i = 0; i < 3; i++)
				total[i] += pixel[i];
			count++;
		}
	}
	if (count == 0)
		return;
	float mean[3];
	for (int i = 0; i < 3; i++)
		mean[i] = total[i] / count / 255;
	float spread = std::max({mean[0], mean[1], mean[2]})
		- std::min({mean[0], mean[1], mean[2]});
	if (spread < 0.15f)
		return;
	for (int i = 0; i < 3; i++)
		rgb[i] = mean[i];
}


struct LineText {
	OcrLineFrame frame;
	float baseline = 0;
	float size = 0;					// font size, points
	float left = 1e30f;
	float right = -1e30f;
};


// Where each line's text goes: on Tesseract's baseline, sized so that
// Helvetica's capitals are as tall as the line's (OcrWord::capHeight).
// Without those, the baseline is the highest bottom of its words (a word
// without descenders sits on it; tiny ones, punctuation, don't count), the
// size from the height above it, or from the whole line if that is more.
std::map<int, LineText>
LayOutLines(const std::vector<OcrWord>& words)
{
	std::map<int, OcrLineFrame> frames = OcrLineFrames(words);
	std::map<int, LineText> lines;
	std::map<int, std::vector<float>> baselines;
	for (const OcrWord& word : words) {
		LineText& line = lines[word.line];
		line.frame = frames[word.line];
		line.baseline = line.frame.bottom;
		OcrSpan span = OcrWordSpan(word, line.frame);
		line.left = std::min(line.left, span.left);
		line.right = std::max(line.right, span.right);
		if (word.capHeight > 0) {
			line.size = word.capHeight / kAscent;
			baselines[word.line].push_back(span.bottom - word.descent);
		}
	}
	for (auto& entry : baselines) {
		// The median: a word's own box can be off by a pixel or two.
		std::vector<float>& found = entry.second;
		std::nth_element(found.begin(), found.begin() + found.size() / 2,
			found.end());
		lines[entry.first].baseline = found[found.size() / 2];
	}
	for (const OcrWord& word : words) {
		LineText& line = lines[word.line];
		OcrSpan span = OcrWordSpan(word, line.frame);
		if (line.size == 0 && span.bottom - span.top
				> 0.4f * (line.frame.bottom - line.frame.top))
			line.baseline = std::min(line.baseline, span.bottom);
	}
	for (auto& entry : lines) {
		LineText& line = entry.second;
		float top = line.frame.top;
		if (line.size == 0)
			line.size = std::max({(line.baseline - top) / kAscent,
				(line.frame.bottom - top) / (kAscent + kDescent), 1.0f});
	}
	return lines;
}


// White boxes over the lines of text.
std::string
WhiteOut(const std::map<int, LineText>& lines, fz_matrix toUser)
{
	if (lines.empty())
		return "";
	std::string out = "q\n1 g\n";
	for (const auto& entry : lines) {
		const LineText& line = entry.second;
		// A little more than the words' boxes, for the blur around ink.
		float pad = 0.5f + 0.08f * (line.frame.bottom - line.frame.top);
		out += FramePath(line.frame, line.left - pad, line.frame.top - pad,
			line.right + pad, line.frame.bottom + pad, toUser);
	}
	return out + "f\nQ\n";
}


// The words as visible text; the fonts it uses are set in _usedSlots.
std::string
VisibleText(TextFonts& fonts, const std::vector<OcrWord>& words,
	const std::map<int, LineText>& lines, const Raster& raster, float scale,
	fz_matrix toUser, std::vector<bool>* _usedSlots)
{
	// Each line is set like a line of type, from its scanned start to its
	// end: one stretch (Tz) for its letters, one gap between its words.
	// Put at each word's scanned place, Helvetica's widths, which aren't
	// the scan's, left gaps uneven ("oftena  little"); stretched to each
	// word's box, short words came out squeezed.
	struct Setting {
		int count = 0;
		float boxes = 0;			// the words' widths on the scan
		float natural = 0;			// and in Helvetica, unstretched
		float stretch = 1;
		float gap = 0;
		float along = 0;			// where the next word goes
	};
	std::vector<float> advances(words.size(), 0);
	std::map<int, Setting> settings;
	for (size_t i = 0; i < words.size(); i++) {
		for (int c : DecodeUtf8(words[i].text)) {
			int slot, code;
			float width;
			fonts.Encode(c, words[i].bold, &slot, &code, &width);
			advances[i] += width;
		}
		const LineText& line = lines.at(words[i].line);
		OcrSpan span = OcrWordSpan(words[i], line.frame);
		Setting& setting = settings[words[i].line];
		setting.count++;
		setting.boxes += span.right - span.left;
		setting.natural += advances[i] * line.size;
	}
	for (auto& entry : settings) {
		Setting& setting = entry.second;
		const LineText& line = lines.at(entry.first);
		setting.along = line.left;
		if (setting.natural <= 0)
			continue;
		float width = line.right - line.left;
		setting.stretch = setting.boxes / setting.natural;
		if (setting.count > 1) {
			setting.gap = (width - setting.stretch * setting.natural)
				/ (setting.count - 1);
			// too narrow a gap reads as one word: narrower letters instead
			float least = 0.2f * line.size;
			if (setting.gap < least) {
				setting.gap = least;
				setting.stretch = std::max(width - least
					* (setting.count - 1), 0.0f) / setting.natural;
			}
		}
	}

	std::string text = "BT\n";
	int currentSlot = -1;
	float currentSize = -1;
	float currentColour[3] = {-1, -1, -1};
	for (size_t i = 0; i < words.size(); i++) {
		const OcrWord& word = words[i];
		std::vector<int> chars = DecodeUtf8(word.text);
		if (chars.empty())
			continue;
		const LineText& line = lines.at(word.line);
		OcrSpan span = OcrWordSpan(word, line.frame);
		// A space after the word, so text extraction and search see one,
		// when the next word is on the same line.
		if (i + 1 < words.size() && words[i + 1].line == word.line)
			chars.push_back(' ');

		struct Code {
			int slot;
			int code;
		};
		std::vector<Code> codes;
		for (int c : chars) {
			Code code;
			float width;
			fonts.Encode(c, word.bold, &code.slot, &code.code, &width);
			codes.push_back(code);
		}

		float rgb[3];
		fz_rect box = fz_empty_rect;
		for (float along : {span.left, span.right}) {
			for (float across : {span.top, span.bottom}) {
				fz_point corner = OcrFramePoint(line.frame, along, across);
				box = fz_include_point_in_rect(box, corner);
			}
		}
		InkColour(raster, scale, box, rgb);
		if (rgb[0] != currentColour[0] || rgb[1] != currentColour[1]
			|| rgb[2] != currentColour[2]) {
			text += PdfNumber(rgb[0]) + " " + PdfNumber(rgb[1]) + " "
				+ PdfNumber(rgb[2]) + " rg\n";
			std::copy(rgb, rgb + 3, currentColour);
		}

		Setting& setting = settings[word.line];
		text += PdfNumber(setting.stretch * 100) + " Tz\n";
		fz_point origin = OcrFramePoint(line.frame, setting.along,
			line.baseline);
		setting.along += setting.stretch * advances[i] * line.size
			+ setting.gap;
		fz_matrix matrix = fz_concat(fz_make_matrix(line.frame.u.x,
			line.frame.u.y, -line.frame.v.x, -line.frame.v.y, origin.x,
			origin.y), toUser);
		text += PdfNumber(matrix.a) + " " + PdfNumber(matrix.b) + " "
			+ PdfNumber(matrix.c) + " " + PdfNumber(matrix.d) + " "
			+ PdfNumber(matrix.e) + " " + PdfNumber(matrix.f) + " Tm\n";

		bool open = false;
		for (const Code& code : codes) {
			if (code.slot != currentSlot || line.size != currentSize) {
				if (open)
					text += "> Tj\n";
				open = false;
				text += "/" + TextFonts::Name(code.slot) + " "
					+ PdfNumber(line.size) + " Tf\n";
				currentSlot = code.slot;
				currentSize = line.size;
				if ((int)_usedSlots->size() <= code.slot)
					_usedSlots->resize(code.slot + 1);
				(*_usedSlots)[code.slot] = true;
			}
			if (!open)
				text += "<";
			open = true;
			char hex[8];
			snprintf(hex, sizeof(hex), fonts.IsSimple(code.slot) ? "%02X"
				: "%04X", code.code);
			text += hex;
		}
		if (open)
			text += "> Tj\n";
	}
	return text + "ET\n";
}


}	// namespace


Status
WriteOcrOutput(fz_context* ctx, Document::Impl& impl, int page,
	const OcrPageContent& content, OcrOutput output)
{
	if (!impl.ValidPage(page))
		return Status(kStatusBadValue);
	if (output != kOcrSearchableImage && output != kOcrEditableText
		&& output != kOcrFinePageContent)
		return Status(kStatusBadValue, "Unknown kind of OCR output.");
	try {
		if (output == kOcrSearchableImage) {
			AddOcrLayer(ctx, impl, page, content.words);
			return Status();
		}

		// The colours come from the page as it is without the old output.
		RemoveOcrLayer(ctx, impl, page);
		Raster raster;
		if (!content.words.empty())
			raster = RenderRaster(ctx, impl, page, kColourDpi, false);
		fz_matrix toUser = impl.PageToUser(ctx, page);

		std::map<int, LineText> lines = LayOutLines(content.words);
		TextFonts fonts(ctx);
		std::vector<bool> usedSlots;
		std::string text = VisibleText(fonts, content.words, lines, raster,
			kColourDpi / 72, toUser, &usedSlots);

		std::string before = "q\n";
		std::string after = "Q\n";
		if (output == kOcrEditableText)
			after += WhiteOut(lines, toUser);
		else {
			fz_rect bounds = impl.PageBounds(ctx, page);
			before += "1 g\n" + FramePath(FrameAt(0), bounds.x0, bounds.y0,
				bounds.x1, bounds.y1, toUser) + "f\n";
			for (const RectF& picture : content.pictures)
				before += PicturePath(picture, content.angle, toUser);
			if (content.pictures.empty())
				before += "0 0 0 0 re\n";
			before += "W n\n";
			// shortcut: the hidden rest of the scan stays in the file, and
			// text the page had stays extractable under the white; upgrade
			// by cropping the image XObject if smaller files are wanted.
		}
		after += text;

		pdf_document* pdf = impl.pdf;
		pdf_obj* fontDict = OwnResourceDict(ctx, pdf, impl.PageObject(ctx,
			page), PDF_NAME(Font));
		for (int slot = 0; slot < (int)usedSlots.size(); slot++) {
			if (!usedSlots[slot])
				continue;
			pdf_obj* font = fonts.AddFont(pdf, slot);
			std::string name = TextFonts::Name(slot);
			const char* cname = name.c_str();
			Mu(ctx, [&] { pdf_dict_puts_drop(ctx, fontDict, cname, font); });
		}
		AddOcrStreams(ctx, impl, page, before, after);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


}	// namespace pp
