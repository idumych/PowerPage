/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Journal files: reading and writing .xopp (and reading old .xoj), which
// are gzip-compressed XML. MuPDF parses the XML and does the deflating;
// the gzip wrapper is ours, so no zlib header is needed.
//
// Clean-room: from Xournal++'s documented file format, its sample files and
// black-box runs of xournalpp 1.3.8; no Xournal++ code was read.
//
// Read but not kept (dropped on the next save): <teximage> (LaTeX), audio
// (<audio>, a stroke's or text's ts/fn), legacy <timestamp>, <preview>,
// and a background's name. Layer visibility is not part of the format.

#include "EngineInternal.h"
#include "Journal.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sys/stat.h>
#include <unistd.h>


namespace pp {


namespace {


typedef MuRef<fz_stream, fz_drop_stream> StreamRef;
// MuPDF 1.21 made fz_parse_xml() return the root node; before, a document.
#if PP_MUPDF_VERSION >= 12100
typedef MuRef<fz_xml, fz_drop_xml> XmlRef;
#else
typedef MuRef<fz_xml_doc, fz_drop_xml> XmlRef;
#endif


// #pragma mark - Files


bool
ReadFile(const std::string& path, std::string* _data)
{
	std::ifstream in(path, std::ios::binary);
	if (!in)
		return false;
	_data->assign(std::istreambuf_iterator<char>(in),
		std::istreambuf_iterator<char>());
	return !in.bad();
}


// Writes next to the target and renames it over, so a failed write never
// leaves a half-written file in place of a good one.
Status
WriteFileSafely(const std::string& path, const std::string& data)
{
	std::string temporary = path + ".powerpage-tmp";
	{
		std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
		out.write(data.data(), data.size());
		out.flush();
		if (!out) {
			out.close();
			remove(temporary.c_str());
			return Status(kStatusIOError, "\"" + path + "\" could not be "
				"written.");
		}
	}
	if (rename(temporary.c_str(), path.c_str()) != 0) {
		remove(temporary.c_str());
		return Status(kStatusIOError, "\"" + path + "\" could not be "
			"written.");
	}
	return Status();
}


std::string
Directory(const std::string& path)
{
	size_t slash = path.rfind('/');
	return slash == std::string::npos ? "." : path.substr(0, slash);
}


std::string
BaseName(const std::string& path)
{
	size_t slash = path.rfind('/');
	return slash == std::string::npos ? path : path.substr(slash + 1);
}


std::string
Absolute(const std::string& path)
{
	if (path.empty() || path[0] == '/')
		return path;
	char buffer[4096];
	if (getcwd(buffer, sizeof(buffer)) == nullptr)
		return path;
	return std::string(buffer) + "/" + path;
}


// #pragma mark - gzip


uint32_t
Crc32(const std::string& data)
{
	static uint32_t sTable[256];
	static bool sMade = [] {
		for (uint32_t i = 0; i < 256; i++) {
			uint32_t c = i;
			for (int k = 0; k < 8; k++)
				c = (c & 1) ? 0xedb88320u ^ (c >> 1) : c >> 1;
			sTable[i] = c;
		}
		return true;
	}();
	(void)sMade;
	uint32_t crc = 0xffffffffu;
	for (unsigned char byte : data)
		crc = sTable[(crc ^ byte) & 0xff] ^ (crc >> 8);
	return crc ^ 0xffffffffu;
}


// A gzip file's (RFC 1952) data in place of it, unless it isn't one:
// Xournal++ reads plain XML too.
void
Gunzip(fz_context* ctx, std::string& data)
{
	// Far more than any journal; a small file can inflate to any size.
	const size_t kMaxSize = (size_t)512 << 20;
	const unsigned char* bytes = (const unsigned char*)data.data();
	if (data.size() < 18 || bytes[0] != 0x1f || bytes[1] != 0x8b
		|| bytes[2] != 8)
		return;
	int flags = bytes[3];
	size_t at = 10;
	if (flags & 4)		// FEXTRA
		at += 2 + (bytes[at] | bytes[at + 1] << 8);
	if (flags & 8)		// FNAME
		at = data.find('\0', at) + 1;
	if (flags & 16)		// FCOMMENT
		at = data.find('\0', at) + 1;
	if (flags & 2)		// FHCRC
		at += 2;
	if (at == 0 || at >= data.size())
		throw MuError(FZ_ERROR_GENERIC, "damaged gzip header");

	StreamRef memory;
	StreamRef inflate;
	const unsigned char* start = bytes + at;
	size_t size = data.size() - at;
	Mu(ctx, [&] { *memory.Out() = fz_open_memory(ctx, start, size); });
	// Raw deflate data (negative window bits: no zlib header).
	Mu(ctx, [&] { *inflate.Out() = fz_open_flated(ctx, memory.Get(), -15); });
	std::string xml;
	unsigned char chunk[65536];
	for (;;) {
		size_t length = 0;
		Mu(ctx, [&] {
			length = fz_read(ctx, inflate.Get(), chunk, sizeof(chunk));
		});
		if (length == 0)
			break;
		if (xml.size() + length > kMaxSize)
			throw MuError(FZ_ERROR_GENERIC, "too large");
		xml.append((const char*)chunk, length);
	}
	data.swap(xml);
}


std::string
Gzip(fz_context* ctx, const std::string& data)
{
	// fz_deflate writes a zlib stream: a 2-byte header, raw deflate data
	// and a 4-byte Adler-32, of which gzip wants the middle.
	size_t bound = 0;
	Mu(ctx, [&] { bound = fz_deflate_bound(ctx, data.size()); });
	std::string zlib(bound, '\0');
	size_t length = bound;
	const unsigned char* source = (const unsigned char*)data.data();
	size_t sourceLength = data.size();
	unsigned char* dest = (unsigned char*)&zlib[0];
	Mu(ctx, [&] {
		fz_deflate(ctx, dest, &length, source, sourceLength,
			FZ_DEFLATE_DEFAULT);
	});
	if (length < 6 || (zlib[0] & 0x0f) != 8)
		throw MuError(FZ_ERROR_GENERIC, "unexpected deflate output");

	std::string out("\x1f\x8b\x08\0\0\0\0\0\0\x03", 10);	// Unix, no flags
	out.append(zlib, 2, length - 6);
	uint32_t crc = Crc32(data);
	uint32_t size = (uint32_t)data.size();
	for (int i = 0; i < 4; i++)
		out += (char)((crc >> (8 * i)) & 0xff);
	for (int i = 0; i < 4; i++)
		out += (char)((size >> (8 * i)) & 0xff);
	return out;
}


// #pragma mark - Base64


std::string
EncodeBase64(const std::string& data)
{
	static const char kDigits[] =
		"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	std::string out;
	out.reserve((data.size() + 2) / 3 * 4);
	for (size_t i = 0; i < data.size(); i += 3) {
		uint32_t group = (unsigned char)data[i] << 16;
		if (i + 1 < data.size())
			group |= (unsigned char)data[i + 1] << 8;
		if (i + 2 < data.size())
			group |= (unsigned char)data[i + 2];
		out += kDigits[(group >> 18) & 63];
		out += kDigits[(group >> 12) & 63];
		out += i + 1 < data.size() ? kDigits[(group >> 6) & 63] : '=';
		out += i + 2 < data.size() ? kDigits[group & 63] : '=';
	}
	return out;
}


std::string
DecodeBase64(const char* text)
{
	std::string out;
	uint32_t group = 0;
	int bits = 0;
	for (; *text != '\0'; text++) {
		char c = *text;
		int value;
		if (c >= 'A' && c <= 'Z')
			value = c - 'A';
		else if (c >= 'a' && c <= 'z')
			value = c - 'a' + 26;
		else if (c >= '0' && c <= '9')
			value = c - '0' + 52;
		else if (c == '+')
			value = 62;
		else if (c == '/')
			value = 63;
		else
			continue;		// '=', whitespace
		group = (group << 6) | value;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out += (char)((group >> bits) & 0xff);
		}
	}
	return out;
}


bool
IsPng(const std::string& data)
{
	return data.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0;
}


// Any image MuPDF reads (JPEG backgrounds in old .xoj files), as PNG.
std::string
ToPng(fz_context* ctx, const std::string& data)
{
	if (IsPng(data))
		return data;
	BufferRef buffer;
	ImageRef image;
	PixmapRef pixmap;
	BufferRef png;
	const unsigned char* bytes = (const unsigned char*)data.data();
	size_t size = data.size();
	Mu(ctx, [&] {
		*buffer.Out() = fz_new_buffer_from_copied_data(ctx, bytes, size);
	});
	Mu(ctx, [&] { *image.Out() = fz_new_image_from_buffer(ctx, buffer.Get()); });
	Mu(ctx, [&] {
		*pixmap.Out() = fz_get_pixmap_from_image(ctx, image.Get(), nullptr,
			nullptr, nullptr, nullptr);
	});
	Mu(ctx, [&] {
		*png.Out() = fz_new_buffer_from_pixmap_as_png(ctx, pixmap.Get(),
			fz_default_color_params);
	});
	unsigned char* out = nullptr;
	size_t length = fz_buffer_storage(ctx, png.Get(), &out);
	return std::string((const char*)out, length);
}


// #pragma mark - Numbers and colours


// Locale-independent both ways: a German locale must not write "1,41".
std::string
Number(float value)
{
	char buffer[32];
	auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
	return std::string(buffer, result.ptr);
}


std::vector<float>
ParseNumbers(const char* text)
{
	std::vector<float> numbers;
	if (text == nullptr)
		return numbers;
	const char* end = text + strlen(text);
	while (text < end) {
		while (text < end && (*text == ' ' || *text == '\n' || *text == '\t'
				|| *text == '\r' || *text == '+'))
			text++;
		if (text >= end)
			break;
		float value = 0;
		auto result = std::from_chars(text, end, value);
		// "nan" and "inf" parse, but no coordinate or size is either.
		if (result.ec != std::errc() || !std::isfinite(value))
			break;
		numbers.push_back(value);
		text = result.ptr;
	}
	return numbers;
}


float
ParseNumber(const char* text, float fallback)
{
	std::vector<float> numbers = ParseNumbers(text);
	return numbers.empty() ? fallback : numbers[0];
}


// A number as an int within min..max: casting a float out of int's range
// is undefined.
int
ParseInt(const char* text, int fallback, int min, int max)
{
	float value = ParseNumber(text, (float)fallback);
	return (int)std::max((float)min, std::min(value, (float)max));
}


struct NamedColor {
	const char* name;
	uint32_t color;
};

// Xournal's colour names: pens and paper differ ("blue" paper is pale).
const NamedColor kStrokeColors[] = {
	{"black", 0xff000000}, {"blue", 0xff3333cc}, {"red", 0xffff0000},
	{"green", 0xff008000}, {"gray", 0xff808080}, {"lightblue", 0xff00c0ff},
	{"lightgreen", 0xff00ff00}, {"magenta", 0xffff00ff},
	{"orange", 0xffff8000}, {"yellow", 0xffffff00}, {"white", 0xffffffff}
};
const NamedColor kPaperColors[] = {
	{"white", 0xffffffff}, {"yellow", 0xffffff80}, {"pink", 0xffffc0d4},
	{"orange", 0xffffc080}, {"blue", 0xffa0e8ff}, {"green", 0xff80ffc0}
};


// "#rrggbbaa" or a name -> 0xAARRGGBB.
template<size_t N>
uint32_t
ParseColor(const char* text, const NamedColor (&names)[N], uint32_t fallback)
{
	if (text == nullptr)
		return fallback;
	if (text[0] == '#') {
		uint32_t rgba = (uint32_t)strtoul(text + 1, nullptr, 16);
		if (strlen(text + 1) == 6)
			return 0xff000000 | rgba;
		return (rgba >> 8) | (rgba << 24);
	}
	for (const NamedColor& named : names) {
		if (strcmp(text, named.name) == 0)
			return named.color;
	}
	return fallback;
}


std::string
ColorString(uint32_t color)
{
	char buffer[16];
	snprintf(buffer, sizeof(buffer), "#%08x",
		(unsigned)((color << 8) | (color >> 24)));
	return buffer;
}


const char* const kPaperStyles[] = {"plain", "ruled", "lined", "staves",
	"graph", "dotted", "isodotted", "isograph"};


std::string
Escape(const std::string& text)
{
	std::string out;
	out.reserve(text.size());
	for (char c : text) {
		switch (c) {
			case '&': out += "&amp;"; break;
			case '<': out += "&lt;"; break;
			case '>': out += "&gt;"; break;
			case '"': out += "&quot;"; break;
			default: out += c;
		}
	}
	return out;
}


// #pragma mark - Reading


const char*
Attribute(fz_xml* node, const char* name)
{
	return fz_xml_att(node, name);
}


std::string
AttributeString(fz_xml* node, const char* name)
{
	const char* value = fz_xml_att(node, name);
	return value != nullptr ? value : "";
}


// The text inside an element ("" if none).
std::string
Body(fz_xml* node)
{
	std::string text;
	for (fz_xml* child = fz_xml_down(node); child != nullptr;
			child = fz_xml_next(child)) {
		const char* part = fz_xml_text(child);
		if (part != nullptr)
			text += part;
	}
	return text;
}


bool
ReadStroke(fz_xml* node, Stroke* _stroke)
{
	Stroke stroke;
	std::string tool = AttributeString(node, "tool");
	if (tool == "highlighter")
		stroke.tool = kStrokeHighlighter;
	else if (tool == "eraser")
		stroke.tool = kStrokeWhiteout;
	stroke.color = ParseColor(Attribute(node, "color"), kStrokeColors,
		0xff000000);

	std::vector<float> coordinates = ParseNumbers(Body(node).c_str());
	for (size_t i = 0; i + 1 < coordinates.size(); i += 2)
		stroke.points.push_back({coordinates[i], coordinates[i + 1]});
	if (stroke.points.empty())
		return false;
	if (stroke.points.size() == 1)
		stroke.points.push_back(stroke.points[0]);

	// One width, or the nominal one and one per segment.
	std::vector<float> widths = ParseNumbers(Attribute(node, "width"));
	if (!widths.empty() && widths[0] > 0)
		stroke.width = widths[0];
	if (widths.size() == stroke.points.size()) {
		bool valid = true;
		for (size_t i = 1; i < widths.size(); i++)
			valid = valid && widths[i] > 0;
		if (valid)
			stroke.widths.assign(widths.begin() + 1, widths.end());
	}

	int fill = ParseInt(Attribute(node, "fill"), -1, -1, 255);
	if (fill > 0)
		stroke.fillAlpha = (uint8_t)fill;
	std::string cap = AttributeString(node, "capStyle");
	if (cap == "butt")
		stroke.cap = kCapButt;
	else if (cap == "square")
		stroke.cap = kCapSquare;
	std::string style = AttributeString(node, "style");
	if (style == "dash")
		stroke.style = kLineDash;
	else if (style == "dot")
		stroke.style = kLineDot;
	else if (style == "dashdot")
		stroke.style = kLineDashDot;
	else if (style.compare(0, 5, "cust:") == 0) {
		// shortcut: custom dash patterns become plain dashes; add a
		// pattern to Stroke if files with them turn up.
		stroke.style = kLineDash;
	}
	*_stroke = std::move(stroke);
	return true;
}


struct PdfReference {
	std::string domain;
	std::string filename;
};


// One <page>. PDF backgrounds name their file on the first such page only;
// that goes to _pdf.
Status
ReadPage(fz_context* ctx, fz_xml* node, const std::string& journalPath,
	const std::vector<JournalPage>& earlier, JournalPage* _page,
	PdfReference* _pdf)
{
	JournalPage page;
	page.layers.clear();
	page.size.width = ParseNumber(Attribute(node, "width"), 0);
	page.size.height = ParseNumber(Attribute(node, "height"), 0);
	// 200 inches, PDF's own limit; paper ruling a vast page never ends.
	if (!(page.size.width > 0) || !(page.size.height > 0)
		|| page.size.width > 14400 || page.size.height > 14400)
		return Status(kStatusFormatError, "A page has no size or is too "
			"large.");

	for (fz_xml* child = fz_xml_down(node); child != nullptr;
			child = fz_xml_next(child)) {
		if (fz_xml_is_tag(child, "background")) {
			Background& background = page.background;
			std::string type = AttributeString(child, "type");
			if (type == "pdf") {
				background.kind = kBackgroundPdf;
				background.pdfPage = ParseInt(Attribute(child, "pageno"), 1,
					0, 1 << 24) - 1;
				std::string filename = AttributeString(child, "filename");
				if (!filename.empty() && _pdf->filename.empty()) {
					_pdf->filename = filename;
					_pdf->domain = AttributeString(child, "domain");
				}
			} else if (type == "pixmap") {
				std::string domain = AttributeString(child, "domain");
				std::string filename = AttributeString(child, "filename");
				std::string data;
				if (domain == "clone") {
					int index = ParseInt(filename.c_str(), -1, -1, 1 << 24);
					if (index >= 0 && index < (int)earlier.size())
						data = earlier[index].background.png;
				} else {
					std::string path = domain == "attach"
						? journalPath + "." + filename
						: filename[0] == '/' ? filename
						: Directory(journalPath) + "/" + filename;
					if (FileExists(path))
						ReadFile(path, &data);
				}
				// shortcut: a missing or unreadable image leaves plain
				// paper (and is dropped on save); ask for it like the PDF
				// if image backgrounds get used.
				if (!data.empty()) {
					try {
						background.png = ToPng(ctx, data);
						background.kind = kBackgroundImage;
					} catch (const MuError&) {
					}
				}
			} else {
				background.kind = kBackgroundPaper;
				background.color = ParseColor(Attribute(child, "color"),
					kPaperColors, 0xffffffff);
				std::string style = AttributeString(child, "style");
				for (size_t i = 0; i < std::size(kPaperStyles); i++) {
					if (style == kPaperStyles[i])
						background.style = (PaperStyle)i;
				}
				background.config = AttributeString(child, "config");
			}
		} else if (fz_xml_is_tag(child, "layer")) {
			Layer layer;
			layer.name = AttributeString(child, "name");
			for (fz_xml* item = fz_xml_down(child); item != nullptr;
					item = fz_xml_next(item)) {
				if (fz_xml_is_tag(item, "stroke")) {
					Stroke stroke;
					if (ReadStroke(item, &stroke))
						layer.elements.push_back(std::move(stroke));
				} else if (fz_xml_is_tag(item, "text")) {
					TextElement text;
					text.text = Body(item);
					if (text.text.empty())
						continue;
					std::string font = AttributeString(item, "font");
					if (!font.empty())
						text.font = font;
					text.size = ParseNumber(Attribute(item, "size"), 12);
					text.origin.x = ParseNumber(Attribute(item, "x"), 0);
					text.origin.y = ParseNumber(Attribute(item, "y"), 0);
					text.color = ParseColor(Attribute(item, "color"),
						kStrokeColors, 0xff000000);
					layer.elements.push_back(std::move(text));
				} else if (fz_xml_is_tag(item, "image")) {
					ImageElement image;
					image.rect.left = ParseNumber(Attribute(item, "left"), 0);
					image.rect.top = ParseNumber(Attribute(item, "top"), 0);
					image.rect.right = ParseNumber(Attribute(item, "right"),
						0);
					image.rect.bottom = ParseNumber(Attribute(item, "bottom"),
						0);
					std::string data = DecodeBase64(Body(item).c_str());
					if (data.empty())
						continue;
					try {
						image.png = ToPng(ctx, data);
					} catch (const MuError&) {
						continue;
					}
					layer.elements.push_back(std::move(image));
				}
			}
			page.layers.push_back(std::move(layer));
		}
	}
	if (page.layers.empty())
		page.layers.push_back(Layer());
	*_page = std::move(page);
	return Status();
}


// Where the background PDF is: as named (relative to the journal), as an
// attachment next to it, or by its name next to it.
std::string
FindPdf(const std::string& journalPath, const PdfReference& reference)
{
	const std::string& name = reference.filename;
	std::string directory = Directory(journalPath);
	std::vector<std::string> candidates;
	if (reference.domain == "attach")
		candidates.push_back(journalPath + "." + name);
	candidates.push_back(name[0] == '/' ? name : directory + "/" + name);
	candidates.push_back(directory + "/" + BaseName(name));
	for (const std::string& candidate : candidates) {
		if (FileExists(candidate))
			return candidate;
	}
	return "";
}


}	// namespace


// #pragma mark - Journal


Status
Journal::Load(const std::string& path, std::unique_ptr<Journal>* _journal,
	const std::string& pdfPath)
{
	if (_journal == nullptr)
		return Status(kStatusBadValue);
	std::string data;
	if (!FileExists(path) || !ReadFile(path, &data))
		return Status(kStatusNotFound, "The file \"" + path
			+ "\" could not be found.");

	std::unique_ptr<Journal> journal(new Journal);
	journal->fPages.clear();
	PdfReference pdfReference;
	try {
		fz_context* ctx = ThreadContext();
		Gunzip(ctx, data);
		BufferRef buffer;
		XmlRef document;
		const unsigned char* bytes = (const unsigned char*)data.data();
		size_t size = data.size();
		// Copied: the parser needs a buffer it can grow.
		Mu(ctx, [&] {
			*buffer.Out() = fz_new_buffer_from_copied_data(ctx, bytes, size);
		});
		// Whitespace kept: it is part of <text>.
		Mu(ctx, [&] { *document.Out() = fz_parse_xml(ctx, buffer.Get(), 1); });
		fz_xml* root = fz_xml_root(document.Get());
		if (root == nullptr || !fz_xml_is_tag(root, "xournal"))
			return Status(kStatusFormatError, "The file is not a Xournal++ "
				"or Xournal document.");
		for (fz_xml* node = fz_xml_down(root); node != nullptr;
				node = fz_xml_next(node)) {
			if (!fz_xml_is_tag(node, "page"))
				continue;
			JournalPage page;
			Status status = ReadPage(ctx, node, path, journal->fPages, &page,
				&pdfReference);
			if (!status.Ok())
				return status;
			journal->fPages.push_back(std::move(page));
		}
	} catch (const std::exception& error) {
		return StatusFromException(error, kStatusFormatError);
	}
	if (journal->fPages.empty())
		return Status(kStatusFormatError, "The document has no pages.");

	if (!pdfReference.filename.empty() || !pdfPath.empty()) {
		std::string found = pdfPath.empty()
			? FindPdf(path, pdfReference) : pdfPath;
		if (!FileExists(found)) {
			std::string missing = pdfPath.empty()
				? pdfReference.filename : pdfPath;
			return Status(kStatusNotFound, "The background PDF \"" + missing
				+ "\" could not be found.");
		}
		std::unique_ptr<Document> pdf;
		Status status = Document::Open(found, &pdf);
		if (!status.Ok())
			return status;
		journal->fPdf = std::move(pdf);
		for (int i = 0; i < journal->fPdf->PageCount(); i++)
			journal->fPdfRotations.push_back(journal->fPdf->PageRotation(i));
	}

	journal->fPath = path;
	*_journal = std::move(journal);
	return Status();
}


Status
Journal::Save(const std::string& path)
{
	if (path.empty())
		return Status(kStatusBadValue);

	// The background PDF first: the journal refers to its file.
	if (fPdf != nullptr && (fPdf->IsModified() || fPdf->Path().empty())) {
		Status status;
		if (fPdf->Path().empty()) {
			std::string base = path;
			size_t dot = base.rfind('.');
			if (dot != std::string::npos && base.find('/', dot) == std::string::npos)
				base.erase(dot);
			status = fPdf->SaveAs(base + ".bg.pdf");
		} else
			status = fPdf->Save();
		if (!status.Ok())
			return status;
	}

	std::string xml = "<?xml version=\"1.0\" standalone=\"no\"?>\n"
		"<xournal creator=\"PowerPage\" fileversion=\"4\">\n"
		"<title>PowerPage journal</title>\n";
	bool pdfNamed = false;
	int attachments = 0;
	for (size_t i = 0; i < fPages.size(); i++) {
		const JournalPage& page = fPages[i];
		const Background& background = page.background;
		xml += "<page width=\"" + Number(page.size.width) + "\" height=\""
			+ Number(page.size.height) + "\">\n";

		if (background.kind == kBackgroundPdf && fPdf != nullptr) {
			xml += "<background type=\"pdf\"";
			if (!pdfNamed) {
				xml += " domain=\"absolute\" filename=\""
					+ Escape(Absolute(fPdf->Path())) + "\"";
				pdfNamed = true;
			}
			xml += " pageno=\"" + std::to_string(background.pdfPage + 1)
				+ "\"/>\n";
		} else if (background.kind == kBackgroundImage
			&& !background.png.empty()) {
			// Xournal++ keeps images out of the file: attached ones next to
			// it, the same image again as a clone of the earlier page.
			int clone = -1;
			for (size_t k = 0; k < i && clone < 0; k++) {
				if (fPages[k].background.kind == kBackgroundImage
					&& fPages[k].background.png == background.png)
					clone = (int)k;
			}
			if (clone >= 0) {
				xml += "<background type=\"pixmap\" domain=\"clone\" "
					"filename=\"" + std::to_string(clone) + "\"/>\n";
			} else {
				std::string name = "bg_" + std::to_string(++attachments)
					+ ".png";
				Status status = WriteFileSafely(path + "." + name,
					background.png);
				if (!status.Ok())
					return status;
				xml += "<background type=\"pixmap\" domain=\"attach\" "
					"filename=\"" + name + "\"/>\n";
			}
		} else {
			// Paper (and a PDF page without its PDF: white paper).
			bool paper = background.kind == kBackgroundPaper;
			xml += "<background type=\"solid\" color=\""
				+ ColorString(paper ? background.color : 0xffffffff)
				+ "\" style=\"" + kPaperStyles[paper ? background.style : 0]
				+ "\"";
			if (paper && !background.config.empty())
				xml += " config=\"" + Escape(background.config) + "\"";
			xml += "/>\n";
		}

		for (const Layer& layer : page.layers) {
			xml += layer.name.empty() ? "<layer>\n"
				: "<layer name=\"" + Escape(layer.name) + "\">\n";
			for (const Element& element : layer.elements) {
				if (const Stroke* stroke = std::get_if<Stroke>(&element)) {
					if (stroke->points.size() < 2)
						continue;
					static const char* const kTools[] = {"pen",
						"highlighter", "eraser"};
					static const char* const kCaps[] = {"round", "butt",
						"square"};
					static const char* const kStyles[] = {"", "dash", "dot",
						"dashdot"};
					xml += std::string("<stroke tool=\"")
						+ kTools[stroke->tool] + "\" color=\""
						+ ColorString(stroke->color) + "\" width=\""
						+ Number(stroke->width);
					if (stroke->widths.size() + 1 == stroke->points.size()) {
						for (float width : stroke->widths)
							xml += " " + Number(width);
					}
					xml += "\"";
					if (stroke->fillAlpha > 0)
						xml += " fill=\"" + std::to_string(stroke->fillAlpha)
							+ "\"";
					xml += std::string(" capStyle=\"") + kCaps[stroke->cap]
						+ "\"";
					if (stroke->style != kLineSolid)
						xml += std::string(" style=\"")
							+ kStyles[stroke->style] + "\"";
					xml += ">";
					for (size_t k = 0; k < stroke->points.size(); k++) {
						if (k > 0)
							xml += " ";
						xml += Number(stroke->points[k].x) + " "
							+ Number(stroke->points[k].y);
					}
					xml += "</stroke>\n";
				} else if (const TextElement* text
						= std::get_if<TextElement>(&element)) {
					xml += "<text font=\"" + Escape(text->font)
						+ "\" size=\"" + Number(text->size) + "\" x=\""
						+ Number(text->origin.x) + "\" y=\""
						+ Number(text->origin.y) + "\" color=\""
						+ ColorString(text->color) + "\">"
						+ Escape(text->text) + "</text>\n";
				} else {
					const ImageElement& image = std::get<ImageElement>(
						element);
					xml += "<image left=\"" + Number(image.rect.left)
						+ "\" top=\"" + Number(image.rect.top)
						+ "\" right=\"" + Number(image.rect.right)
						+ "\" bottom=\"" + Number(image.rect.bottom) + "\">"
						+ EncodeBase64(image.png) + "</image>\n";
				}
			}
			xml += "</layer>\n";
		}
		xml += "</page>\n";
	}
	xml += "</xournal>\n";

	try {
		Status status = WriteFileSafely(path, Gzip(ThreadContext(), xml));
		if (!status.Ok())
			return status;
	} catch (const std::exception& error) {
		return StatusFromException(error, kStatusIOError);
	}
	fPath = path;
	fModified = false;
	return Status();
}


}	// namespace pp
