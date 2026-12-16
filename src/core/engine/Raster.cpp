/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Rasters: rendering pages for OCR and analysis, pixmap conversion, and the
// affine resampler used to straighten scans.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>


namespace pp {


Raster
RasterFromPixmap(fz_context* ctx, fz_pixmap* pixmap, bool grey)
{
	PixmapRef converted;
	fz_colorspace* target = grey ? fz_device_gray(ctx) : fz_device_rgb(ctx);
	fz_pixmap* source = pixmap;
	if (fz_pixmap_colorspace(ctx, pixmap) != target) {
		Mu(ctx, [&] {
			*converted.Out() = fz_convert_pixmap(ctx, pixmap, target, nullptr,
				nullptr, fz_default_color_params, 1);
		});
		source = converted.Get();
	}

	Raster raster;
	raster.width = fz_pixmap_width(ctx, source);
	raster.height = fz_pixmap_height(ctx, source);
	raster.channels = grey ? 1 : 3;
	raster.data.resize((size_t)raster.width * raster.height * raster.channels);
	int n = fz_pixmap_components(ctx, source);
	int alpha = fz_pixmap_alpha(ctx, source);
	ptrdiff_t stride = fz_pixmap_stride(ctx, source);
	const unsigned char* samples = fz_pixmap_samples(ctx, source);
	for (int y = 0; y < raster.height; y++) {
		const unsigned char* in = samples + y * stride;
		uint8_t* out = raster.Row(y);
		for (int x = 0; x < raster.width; x++, in += n) {
			for (int c = 0; c < raster.channels; c++) {
				int value = in[c];
				if (alpha) {
					// Samples are premultiplied; composite on white.
					value = value + (255 - in[n - 1]);
					if (value > 255)
						value = 255;
				}
				*out++ = (uint8_t)value;
			}
		}
	}
	return raster;
}


Raster
RenderRaster(fz_context* ctx, const Document::Impl& impl, int page, float dpi,
	bool grey)
{
	return RenderRaster(ctx, impl, page, dpi, grey, 0);
}


Raster
RenderRaster(fz_context* ctx, const Document::Impl& impl, int page, float dpi,
	bool grey, int omit)
{
	PageRef pageRef(impl.LoadPage(ctx, page));
	PixmapRef pixmap;
	DeviceRef device;
	fz_matrix ctm = fz_scale(dpi / 72.0f, dpi / 72.0f);
	fz_colorspace* colorspace = grey ? fz_device_gray(ctx)
		: fz_device_rgb(ctx);
	fz_page* p = pageRef.Get();
	fz_rect bounds;
	Mu(ctx, [&] { bounds = fz_bound_page(ctx, p); });
	// Like RenderPage(): at most 1 << 28 pixels, at a whole dpi so that
	// callers can hand it on.
	double pixels = (double)(bounds.x1 - bounds.x0) * (bounds.y1 - bounds.y0)
		* dpi * dpi / (72 * 72);
	if (pixels > (double)(1 << 28)) {
		dpi = std::max(1.0, std::floor(dpi * std::sqrt((1 << 28) / pixels)));
		ctm = fz_scale(dpi / 72.0f, dpi / 72.0f);
	}
	// What fz_new_pixmap_from_page() does, with the page's parts run one
	// by one.
	Mu(ctx, [&] {
		fz_irect box = fz_round_rect(fz_transform_rect(bounds, ctm));
		*pixmap.Out() = fz_new_pixmap_with_bbox(ctx, colorspace, box,
			nullptr, 0);
		fz_clear_pixmap_with_value(ctx, pixmap.Get(), 0xff);
		*device.Out() = fz_new_draw_device(ctx, ctm, pixmap.Get());
		if ((omit & kRenderNoText) != 0) {
			// The fz_fill_text() family skips a device without the call,
			// so the draw device drops visible text and keeps everything
			// else. Text used as a clip stays, its pop_clip has to match.
			device->fill_text = nullptr;
			device->stroke_text = nullptr;
		}
		fz_run_page_contents(ctx, p, device.Get(), fz_identity, nullptr);
		if ((omit & kRenderNoComments) == 0)
			fz_run_page_annots(ctx, p, device.Get(), fz_identity, nullptr);
		if ((omit & kRenderNoFormFields) == 0)
			fz_run_page_widgets(ctx, p, device.Get(), fz_identity, nullptr);
		fz_close_device(ctx, device.Get());
	});
	Raster raster = RasterFromPixmap(ctx, pixmap.Get(), grey);
	raster.dpi = dpi;
	return raster;
}


Raster
ResampleAffine(const Raster& source, int width, int height, fz_matrix inverse)
{
	Raster out;
	out.width = width;
	out.height = height;
	out.channels = source.channels;
	out.data.assign((size_t)width * height * out.channels, 255);
	const int channels = source.channels;
	const int sw = source.width;
	const int sh = source.height;

	for (int y = 0; y < height; y++) {
		uint8_t* row = out.Row(y);
		// Source position of this row's first pixel centre, and the step.
		fz_point p = fz_transform_point_xy(0.5f, y + 0.5f, inverse);
		double sx = p.x - 0.5;
		double sy = p.y - 0.5;
		double dx = inverse.a;
		double dy = inverse.b;
		for (int x = 0; x < width; x++, sx += dx, sy += dy,
				row += channels) {
			double fx = std::floor(sx);
			double fy = std::floor(sy);
			int x0 = (int)fx;
			int y0 = (int)fy;
			if (x0 < -1 || y0 < -1 || x0 >= sw || y0 >= sh)
				continue;
			double wx = sx - fx;
			double wy = sy - fy;
			for (int c = 0; c < channels; c++) {
				// Pixels outside the source count as white.
				auto at = [&](int xx, int yy) -> double {
					if (xx < 0 || yy < 0 || xx >= sw || yy >= sh)
						return 255.0;
					return source.Row(yy)[xx * channels + c];
				};
				double top = at(x0, y0) * (1 - wx) + at(x0 + 1, y0) * wx;
				double bottom = at(x0, y0 + 1) * (1 - wx)
					+ at(x0 + 1, y0 + 1) * wx;
				double value = top * (1 - wy) + bottom * wy;
				row[c] = (uint8_t)(value + 0.5);
			}
		}
	}
	return out;
}


}	// namespace pp
