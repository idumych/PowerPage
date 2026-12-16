/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Orientation, skew detection and straightening of scanned pages.
//
// A scanned page is one image covering (nearly) the whole page. Turning it
// by 90-degree steps only changes the page's /Rotate (lossless). Levelling
// a small skew resamples the image itself: every pixel of the new image is
// taken (bilinear) from where it was before the turn, the corners the
// content leaves become white, and the image keeps its size and resolution
// and goes back in the same kind of compression (JPEG stays JPEG, bilevel
// stays bilevel as CCITT G4, anything else is Flate). Pages that are not a
// single image are turned with a transformation matrix around their
// content instead, which keeps vector content and text as they are.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

#include <leptonica/allheaders.h>


namespace pp {


namespace {


struct PageImage {
	bool found = false;			// a single image covers most of the page
	bool replaceable = false;	// and we know which XObject it is
	bool nativeText = false;	// the page has text besides our OCR layer
	pdf_obj* xobject = nullptr;	// borrowed
	std::string name;			// its name in /Resources/XObject
	fz_matrix transform;		// unit square -> page space
	int width = 0;
	int height = 0;
};


PageImage
FindPageImage(fz_context* ctx, const Document::Impl& impl, int page)
{
	PageImage info;
	STextRef text(impl.LoadText(ctx, page, true));
	fz_rect bounds = impl.PageBounds(ctx, page);
	float pageArea = (bounds.x1 - bounds.x0) * (bounds.y1 - bounds.y0);

	fz_stext_block* largest = nullptr;
	float largestArea = 0;
	for (fz_stext_block* block = text->first_block; block != nullptr;
			block = block->next) {
		if (block->type == FZ_STEXT_BLOCK_IMAGE) {
			fz_rect r = fz_intersect_rect(block->bbox, bounds);
			float area = fz_is_empty_rect(r) ? 0
				: (r.x1 - r.x0) * (r.y1 - r.y0);
			if (area > largestArea) {
				largestArea = area;
				largest = block;
			}
		} else if (block->type == FZ_STEXT_BLOCK_TEXT && !info.nativeText) {
			for (fz_stext_line* line = block->u.t.first_line;
					line != nullptr && !info.nativeText; line = line->next) {
				for (fz_stext_char* ch = line->first_char; ch != nullptr;
						ch = ch->next) {
					const char* name = ch->font != nullptr
						? fz_font_name(ctx, ch->font) : "";
					if (name == nullptr
						|| strstr(name, kOcrFontName) == nullptr) {
						info.nativeText = true;
						break;
					}
				}
			}
		}
	}
	if (largest == nullptr || pageArea <= 0
		|| largestArea < 0.75f * pageArea)
		return info;
	info.found = true;
	info.transform = largest->u.i.transform;
	info.width = largest->u.i.image->w;
	info.height = largest->u.i.image->h;

	// Which XObject of the page is it? The one image of that size.
	pdf_obj* object = impl.PageObject(ctx, page);
	int matches = 0;
	Mu(ctx, [&] {
		pdf_obj* resources = pdf_dict_get_inheritable(ctx, object,
			PDF_NAME(Resources));
		pdf_obj* xobjects = pdf_dict_get(ctx, resources, PDF_NAME(XObject));
		int n = pdf_dict_len(ctx, xobjects);
		for (int i = 0; i < n; i++) {
			pdf_obj* x = pdf_dict_get_val(ctx, xobjects, i);
			if (!pdf_name_eq(ctx, pdf_dict_get(ctx, x, PDF_NAME(Subtype)),
					PDF_NAME(Image)))
				continue;
			if (pdf_dict_get_int(ctx, x, PDF_NAME(Width)) != info.width
				|| pdf_dict_get_int(ctx, x, PDF_NAME(Height)) != info.height)
				continue;
			matches++;
			info.xobject = x;
		}
	});
	if (matches != 1)
		return info;
	std::string name;
	bool plain = false;
	Mu(ctx, [&] {
		pdf_obj* x = info.xobject;
		plain = !pdf_dict_get_bool(ctx, x, PDF_NAME(ImageMask))
			&& pdf_dict_get(ctx, x, PDF_NAME(SMask)) == nullptr
			&& pdf_dict_get(ctx, x, PDF_NAME(Mask)) == nullptr;
	});
	if (!plain)
		return info;
	// Its key, for putting the new one in its place.
	Mu(ctx, [&] {
		pdf_obj* resources = pdf_dict_get_inheritable(ctx, object,
			PDF_NAME(Resources));
		pdf_obj* xobjects = pdf_dict_get(ctx, resources, PDF_NAME(XObject));
		int n = pdf_dict_len(ctx, xobjects);
		for (int i = 0; i < n; i++) {
			if (pdf_dict_get_val(ctx, xobjects, i) == info.xobject)
				info.name = pdf_to_name(ctx, pdf_dict_get_key(ctx, xobjects,
					i));
		}
	});
	info.replaceable = !info.name.empty();
	return info;
}


// Which compression the image had: "DCT" (JPEG or JPEG 2000), "bilevel"
// (1 bit, CCITT or JBIG2) or "" (anything else).
std::string
ImageKind(fz_context* ctx, pdf_obj* xobject)
{
	std::string kind;
	Mu(ctx, [&] {
		pdf_obj* filter = pdf_dict_get(ctx, xobject, PDF_NAME(Filter));
		if (pdf_is_array(ctx, filter))
			filter = pdf_array_get(ctx, filter, pdf_array_len(ctx, filter) - 1);
		int bpc = pdf_dict_get_int(ctx, xobject, PDF_NAME(BitsPerComponent));
		if (bpc == 1 || pdf_name_eq(ctx, filter, PDF_NAME(CCITTFaxDecode))
			|| pdf_name_eq(ctx, filter, PDF_NAME(JBIG2Decode)))
			kind = "bilevel";
		else if (pdf_name_eq(ctx, filter, PDF_NAME(DCTDecode))
			|| pdf_name_eq(ctx, filter, PDF_NAME(JPXDecode)))
			kind = "DCT";
	});
	return kind;
}


// A new image XObject holding the raster, compressed like "kind".
pdf_obj*
AddRasterImage(fz_context* ctx, pdf_document* pdf, const Raster& raster,
	const std::string& kind)
{
	BufferRef buffer;
	int bpc = 8;
	const char* filter = "FlateDecode";
	int w = raster.width;
	int h = raster.height;

	if (kind == "bilevel" && raster.channels == 1) {
		// Pack to 1 bit, 0 = black as PDF's DeviceGray has it.
		int rowBytes = (w + 7) / 8;
		std::vector<unsigned char> bits((size_t)rowBytes * h, 0xff);
		for (int y = 0; y < h; y++) {
			const uint8_t* in = raster.Row(y);
			unsigned char* out = bits.data() + (size_t)y * rowBytes;
			for (int x = 0; x < w; x++) {
				if (in[x] < 128)
					out[x >> 3] &= ~(0x80 >> (x & 7));
			}
		}
		const unsigned char* data = bits.data();
		Mu(ctx, [&] {
#if PP_MUPDF_VERSION >= 12400
			*buffer.Out() = fz_compress_ccitt_fax_g4(ctx, data, w, h,
				rowBytes);
#else
			*buffer.Out() = fz_compress_ccitt_fax_g4(ctx, data, w, h);
#endif
		});
		bpc = 1;
		filter = "CCITTFaxDecode";
	} else if (kind == "DCT") {
		std::unique_ptr<PIX, void (*)(PIX*)> pix(PixFromRaster(raster),
			[](PIX* p) { pixDestroy(&p); });
		l_uint8* jpeg = nullptr;
		size_t size = 0;
		if (!pix || pixWriteMemJpeg(&jpeg, &size, pix.get(), 85, 0) != 0
				|| jpeg == nullptr)
			throw std::runtime_error("The page image could not be "
				"compressed.");
		try {
			Mu(ctx, [&] {
				*buffer.Out() = fz_new_buffer_from_copied_data(ctx, jpeg,
					size);
			});
		} catch (...) {
			lept_free(jpeg);
			throw;
		}
		lept_free(jpeg);
		filter = "DCTDecode";
	} else {
		const unsigned char* data = raster.data.data();
		size_t length = raster.data.size();
		Mu(ctx, [&] {
			size_t compressedLength = 0;
			unsigned char* compressed = fz_new_deflated_data(ctx,
				&compressedLength, data, length, FZ_DEFLATE_DEFAULT);
			*buffer.Out() = fz_new_buffer_from_data(ctx, compressed,
				compressedLength);
		});
	}

	int channels = raster.channels;
	pdf_obj* result = nullptr;
	ObjRef dict;
	Mu(ctx, [&] {
		*dict.Out() = pdf_new_dict(ctx, pdf, 8);
		pdf_obj* d = dict.Get();
		pdf_dict_put(ctx, d, PDF_NAME(Type), PDF_NAME(XObject));
		pdf_dict_put(ctx, d, PDF_NAME(Subtype), PDF_NAME(Image));
		pdf_dict_put_int(ctx, d, PDF_NAME(Width), w);
		pdf_dict_put_int(ctx, d, PDF_NAME(Height), h);
		pdf_dict_put(ctx, d, PDF_NAME(ColorSpace), channels == 1
			? PDF_NAME(DeviceGray) : PDF_NAME(DeviceRGB));
		pdf_dict_put_int(ctx, d, PDF_NAME(BitsPerComponent), bpc);
		pdf_dict_put_name(ctx, d, PDF_NAME(Filter), filter);
		if (bpc == 1) {
			pdf_obj* parms = pdf_dict_put_dict(ctx, d, PDF_NAME(DecodeParms),
				3);
			pdf_dict_put_int(ctx, parms, PDF_NAME(K), -1);
			pdf_dict_put_int(ctx, parms, PDF_NAME(Columns), w);
			pdf_dict_put_int(ctx, parms, PDF_NAME(Rows), h);
		}
		result = pdf_add_stream(ctx, pdf, buffer.Get(), d, 1);
	});
	return result;
}


// Clockwise rotation by degrees about the centre of bounds (page space).
fz_matrix
RotationAbout(fz_rect bounds, float degrees)
{
	float cx = (bounds.x0 + bounds.x1) / 2;
	float cy = (bounds.y0 + bounds.y1) / 2;
	return fz_concat(fz_concat(fz_translate(-cx, -cy), fz_rotate(degrees)),
		fz_translate(cx, cy));
}


void
StraightenImage(fz_context* ctx, Document::Impl& impl, int page,
	const PageImage& info, float degrees)
{
	pdf_document* pdf = impl.pdf;
	ImageRef image;
	PixmapRef pixmap;
	Mu(ctx, [&] {
		*image.Out() = pdf_load_image(ctx, pdf, info.xobject);
		*pixmap.Out() = fz_get_pixmap_from_image(ctx, image.Get(), nullptr,
			nullptr, nullptr, nullptr);
	});
	bool grey = fz_colorspace_n(ctx, fz_pixmap_colorspace(ctx,
		pixmap.Get())) == 1 || fz_pixmap_colorspace(ctx, pixmap.Get())
			== nullptr;
	Raster source = RasterFromPixmap(ctx, pixmap.Get(), grey);
	pixmap.Reset();
	image.Reset();

	// Image pixels -> page space, and the turn in page space; a pixel of
	// the new image shows what was at R^-1 of its page position before.
	fz_matrix pixelToPage = fz_concat(fz_scale(1.0f / source.width,
		1.0f / source.height), info.transform);
	fz_matrix rotation = RotationAbout(impl.PageBounds(ctx, page), degrees);
	fz_matrix inverse = fz_concat(fz_concat(pixelToPage,
		fz_invert_matrix(rotation)), fz_invert_matrix(pixelToPage));
	Raster turned = ResampleAffine(source, source.width, source.height,
		inverse);
	source = Raster();

	std::string kind = ImageKind(ctx, info.xobject);
	pdf_obj* replacement = AddRasterImage(ctx, pdf, turned, kind);
	pdf_obj* object = impl.PageObject(ctx, page);
	pdf_obj* xobjects = OwnResourceDict(ctx, pdf, object, PDF_NAME(XObject));
	const char* name = info.name.c_str();
	Mu(ctx, [&] { pdf_dict_puts_drop(ctx, xobjects, name, replacement); });
	// The old OCR text no longer sits on its words.
	RemoveOcrLayer(ctx, impl, page);
}


void
StraightenContent(fz_context* ctx, Document::Impl& impl, int page,
	float degrees)
{
	// cm = user -> page space, turn, page space -> user.
	fz_matrix toUser = impl.PageToUser(ctx, page);
	fz_matrix rotation = RotationAbout(impl.PageBounds(ctx, page), degrees);
	fz_matrix m = fz_concat(fz_concat(fz_invert_matrix(toUser), rotation),
		toUser);
	char cm[200];
	snprintf(cm, sizeof(cm), "q %.6f %.6f %.6f %.6f %.4f %.4f cm\n", m.a, m.b,
		m.c, m.d, m.e, m.f);
	pdf_obj* object = impl.PageObject(ctx, page);
	AddContentStream(ctx, impl.pdf, object, cm, true);
	AddContentStream(ctx, impl.pdf, object, "Q\n", false);
}


}	// namespace


int
PageImageDpi(fz_context* ctx, const Document::Impl& impl, int page)
{
	PageImage info = FindPageImage(ctx, impl, page);
	if (!info.found)
		return 0;
	// The image's unit square spans these vectors on the page, in points.
	float across = std::hypot(info.transform.a, info.transform.b);
	float down = std::hypot(info.transform.c, info.transform.d);
	if (across <= 0 || down <= 0)
		return 0;
	// The finer of the two, should a scan have different ones.
	return (int)std::lround(std::max(info.width * 72.0f / across,
		info.height * 72.0f / down));
}


// #pragma mark - Skew


float
ProjectionProfileSkew(const Raster& grey, float range, float* _score)
{
	// Dark pixels of a half-size copy, as points about the centre.
	std::vector<std::pair<float, float>> points;
	int w = grey.width / 2;
	int h = grey.height / 2;
	for (int y = 0; y < h; y++) {
		const uint8_t* a = grey.Row(2 * y);
		const uint8_t* b = grey.Row(2 * y + 1);
		for (int x = 0; x < w; x++) {
			int sum = a[2 * x] + a[2 * x + 1] + b[2 * x] + b[2 * x + 1];
			if (sum < 4 * 128)
				points.emplace_back(x - w / 2.0f, y - h / 2.0f);
		}
	}
	if (points.size() < 100) {
		if (_score != nullptr)
			*_score = 0;
		return 0;
	}

	// The angle at which rows of text give the sharpest row histogram
	// (sum of squared differences of neighbouring rows).
	int bins = (int)std::ceil(std::sqrt((double)w * w + (double)h * h)) + 2;
	std::vector<int> histogram(bins);
	auto score = [&](double degrees) {
		std::fill(histogram.begin(), histogram.end(), 0);
		double s = std::sin(degrees * M_PI / 180);
		double c = std::cos(degrees * M_PI / 180);
		for (const auto& p : points) {
			int bin = (int)std::lround(p.first * s + p.second * c + bins / 2);
			if (bin >= 0 && bin < bins)
				histogram[bin]++;
		}
		double sum = 0;
		for (int i = 1; i < bins; i++) {
			double d = histogram[i] - histogram[i - 1];
			sum += d * d;
		}
		return sum;
	};

	double best = 0;
	double bestScore = -1;
	double worstScore = -1;
	for (double a = -range; a <= range + 1e-9; a += 0.5) {
		double s = score(a);
		if (s > bestScore) {
			bestScore = s;
			best = a;
		}
		if (worstScore < 0 || s < worstScore)
			worstScore = s;
	}
	for (double step : {0.1, 0.02}) {
		double center = best;
		for (double a = center - 5 * step; a <= center + 5 * step + 1e-9;
				a += step) {
			double s = score(a);
			if (s > bestScore) {
				bestScore = s;
				best = a;
			}
		}
	}
	if (_score != nullptr)
		*_score = worstScore > 0 ? (float)(bestScore / worstScore) : 0;
	return (float)best;
}


Status
DetectSkewOfRaster(const Raster& raster, SkewResult* _result)
{
	std::unique_ptr<PIX, void (*)(PIX*)> grey(PixFromRaster(raster),
		[](PIX* p) { pixDestroy(&p); });
	if (!grey)
		return Status(kStatusNoMemory);
	std::unique_ptr<PIX, void (*)(PIX*)> binary(pixConvertTo1(grey.get(), 128),
		[](PIX* p) { pixDestroy(&p); });
	if (!binary)
		return Status(kStatusNoMemory);
	l_float32 angle = 0;
	l_float32 confidence = 0;
	// Sweep +-15 degrees at 1/4 size in 1 degree steps, then a binary
	// search at 1/2 size down to 0.01 degrees.
	if (pixFindSkewSweepAndSearch(binary.get(), &angle, &confidence, 4, 2,
			15.0f, 1.0f, 0.01f) != 0) {
		_result->degrees = 0;
		_result->confidence = 0;
		return Status();
	}
	// Leptonica's angle is the one that levels the image, clockwise as
	// seen on screen being positive: ours.
	_result->degrees = angle;
	// Leptonica's confidence is the ratio of the best to the worst sweep
	// score; it reports 0 when it found nothing. Around 3 is believable,
	// 6 and more is clear.
	_result->confidence = confidence <= 0 ? 0.0f
		: std::max(0.0f, std::min(1.0f, (confidence - 1.5f) / 4.5f));
	return Status();
}


Status
DetectOrientation(const Document& document, int page,
	OrientationResult* _result)
{
	if (_result == nullptr)
		return Status(kStatusBadValue);
	const int kDpi = 200;
	try {
		Raster raster;
		{
			Document::Impl* impl = document.GetImpl();
			std::lock_guard<std::recursive_mutex> _(impl->lock);
			if (!impl->ValidPage(page))
				return Status(kStatusBadValue);
			raster = RenderRaster(ThreadContext(), *impl, page, kDpi, true);
		}
		return DetectOrientationOfRaster(raster, (int)raster.dpi, _result);
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
DetectSkew(const Document& document, int page, SkewResult* _result)
{
	if (_result == nullptr)
		return Status(kStatusBadValue);
	try {
		Raster raster;
		{
			Document::Impl* impl = document.GetImpl();
			std::lock_guard<std::recursive_mutex> _(impl->lock);
			if (!impl->ValidPage(page))
				return Status(kStatusBadValue);
			raster = RenderRaster(ThreadContext(), *impl, page, 300, true);
		}
		return DetectSkewOfRaster(raster, _result);
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
StraightenPage(Document& document, int page, float degrees)
{
	if (!std::isfinite(degrees) || std::fabs(degrees) > 45)
		return Status(kStatusBadValue, "Pages can be straightened by up to 45 "
			"degrees; turn them by quarter turns first.");
	Document::Impl* impl = document.GetImpl();
	std::lock_guard<std::recursive_mutex> _(impl->lock);
	if (!impl->ValidPage(page))
		return Status(kStatusBadValue);
	if (std::fabs(degrees) < 0.001f)
		return Status();
	try {
		fz_context* ctx = ThreadContext();
		PageImage info = FindPageImage(ctx, *impl, page);
		if (info.found && info.replaceable)
			StraightenImage(ctx, *impl, page, info, degrees);
		else
			StraightenContent(ctx, *impl, page, degrees);
		impl->Touch(page);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
AutoStraighten(Document& document, const std::vector<int>& pages,
	const AutoStraightenOptions& options, ProgressFunc progress,
	std::vector<StraightenResult>* _results)
{
	if (_results != nullptr)
		_results->clear();
	for (int page : pages) {
		if (page < 0 || page >= document.PageCount())
			return Status(kStatusBadValue);
	}
	Document::Impl* impl = document.GetImpl();
	int total = (int)pages.size();
	for (int i = 0; i < total; i++) {
		int page = pages[i];
		if (progress && !progress(i, total, "Straightening page "
				+ std::to_string(i + 1) + " of " + std::to_string(total)))
			return Status(kStatusCancelled);

		StraightenResult result;
		result.page = page;
		try {
			PageImage info;
			{
				std::lock_guard<std::recursive_mutex> _(impl->lock);
				info = FindPageImage(ThreadContext(), *impl, page);
			}
			if (options.onlyImagePages && (!info.found || info.nativeText)) {
				result.skipped = true;
				if (_results != nullptr)
					_results->push_back(result);
				continue;
			}
		} catch (const std::exception& error) {
			return StatusFromException(error);
		}

		bool lowConfidence = false;
		if (options.fixOrientation) {
			OrientationResult orientation;
			Status status = DetectOrientation(document, page, &orientation);
			if (status.Code() == kStatusOcrUnavailable) {
				// No Tesseract or no osd.traineddata: level the skew
				// anyway.
				orientation = OrientationResult();
				orientation.confidence = 1;
			} else if (!status.Ok())
				return status;
			if (orientation.confidence < options.minConfidence)
				lowConfidence = true;
			else if (orientation.degrees != 0) {
				status = document.SetPageRotation(page,
					document.PageRotation(page) + orientation.degrees);
				if (!status.Ok())
					return status;
				result.rotationApplied = orientation.degrees;
			}
		}
		if (options.fixSkew) {
			SkewResult skew;
			Status status = DetectSkew(document, page, &skew);
			if (!status.Ok())
				return status;
			float magnitude = std::fabs(skew.degrees);
			if (skew.confidence < options.minConfidence)
				lowConfidence = true;
			else if (magnitude >= options.minSkew
				&& magnitude <= options.maxSkew) {
				status = StraightenPage(document, page, skew.degrees);
				if (!status.Ok())
					return status;
				result.skewApplied = skew.degrees;
			}
		}
		result.skipped = lowConfidence && result.rotationApplied == 0
			&& result.skewApplied == 0;
		if (_results != nullptr)
			_results->push_back(result);
	}
	if (progress)
		progress(total, total, "Done");
	return Status();
}


}	// namespace pp
