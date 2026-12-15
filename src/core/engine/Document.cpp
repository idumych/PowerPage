/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Document: opening, saving, pages, rendering, text and search, on MuPDF.

#include "EngineInternal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sys/stat.h>


namespace pp {


namespace {


bool
FileExists(const std::string& path)
{
	struct stat st;
	return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}


bool
CopyFile(const std::string& from, const std::string& to)
{
	std::ifstream in(from, std::ios::binary);
	std::ofstream out(to, std::ios::binary | std::ios::trunc);
	if (!in || !out)
		return false;
	out << in.rdbuf();
	return (bool)out;
}


int
NormaliseRotation(int degrees)
{
	degrees %= 360;
	if (degrees < 0)
		degrees += 360;
	return degrees;
}


// Opens a PDF file; throws MuError. Returns a status for password trouble.
Status
OpenPdf(fz_context* ctx, const std::string& path, const std::string& password,
	pdf_document** _pdf)
{
	pdf_document* pdf = nullptr;
	const char* cpath = path.c_str();
	Mu(ctx, [&] { pdf = pdf_open_document(ctx, cpath); });

	int needs = 0;
	int authenticated = 0;
	const char* cpassword = password.c_str();
	try {
		Mu(ctx, [&] {
			needs = fz_needs_password(ctx, &pdf->super);
			if (needs)
				authenticated = fz_authenticate_password(ctx, &pdf->super,
					cpassword);
		});
	} catch (...) {
		pdf_drop_document(ctx, pdf);
		throw;
	}
	if (needs && !authenticated) {
		pdf_drop_document(ctx, pdf);
		return Status(password.empty() ? kStatusNeedsPassword
			: kStatusWrongPassword);
	}
	*_pdf = pdf;
	return Status();
}


fz_rect
ImagePageRect(fz_image* image)
{
	int xres = 0;
	int yres = 0;
	fz_image_resolution(image, &xres, &yres);
	if (xres <= 0)
		xres = 72;
	if (yres <= 0)
		yres = 72;
	return fz_make_rect(0, 0, image->w * 72.0f / xres,
		image->h * 72.0f / yres);
}


// Adds a page showing one image file before index "at" (count = append).
void
InsertImagePageAt(fz_context* ctx, pdf_document* pdf, int at,
	const std::string& path)
{
	ImageRef image;
	const char* cpath = path.c_str();
	Mu(ctx, [&] { *image.Out() = fz_new_image_from_file(ctx, cpath); });
	fz_rect rect = ImagePageRect(image.Get());

	char content[160];
	snprintf(content, sizeof(content), "q %g 0 0 %g 0 0 cm /Im0 Do Q\n",
		rect.x1, rect.y1);
	BufferRef contents;
	ObjRef resources;
	ObjRef page;
	Mu(ctx, [&] {
		pdf_obj* ref = pdf_add_image(ctx, pdf, image.Get());
		*resources.Out() = pdf_new_dict(ctx, pdf, 1);
		pdf_obj* xobjects = pdf_dict_put_dict(ctx, resources.Get(),
			PDF_NAME(XObject), 1);
		pdf_dict_puts_drop(ctx, xobjects, "Im0", ref);
		*contents.Out() = fz_new_buffer_from_copied_data(ctx,
			(const unsigned char*)content, strlen(content));
		*page.Out() = pdf_add_page(ctx, pdf, rect, 0, resources.Get(),
			contents.Get());
		pdf_insert_page(ctx, pdf, at, page.Get());
	});
}


// #pragma mark - Search helpers


int
FoldCase(int c)
{
	if (c >= 'A' && c <= 'Z')
		return c + 32;
	if (c < 0x80)
		return c;
	if ((c >= 0xc0 && c <= 0xde && c != 0xd7)
		|| (c >= 0x391 && c <= 0x3ab && c != 0x3a2)
		|| (c >= 0x410 && c <= 0x42f))
		return c + 32;
	if (c >= 0x400 && c <= 0x40f)
		return c + 80;
	if ((c >= 0x100 && c <= 0x137) || (c >= 0x14a && c <= 0x177)
		|| (c >= 0x460 && c <= 0x4ff))
		return c | 1;
	if ((c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17e))
		return (c & 1) ? c + 1 : c;
	return c;
}


bool
IsSpace(int c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == 0xa0
		|| c == 0x2002 || c == 0x2003 || c == 0x2009 || c == 0x3000;
}


bool
IsWordChar(int c)
{
	return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
		|| (c >= 'A' && c <= 'Z') || c == '_' || (c >= 0xc0 && !IsSpace(c));
}


struct Glyph {
	int c;
	fz_rect box;
	int line;
};


// The page's characters in reading order, whitespace collapsed to single
// spaces (also between lines).
std::vector<Glyph>
PageGlyphs(fz_stext_page* text)
{
	std::vector<Glyph> glyphs;
	int lineIndex = 0;
	for (fz_stext_block* block = text->first_block; block != nullptr;
			block = block->next) {
		if (block->type != FZ_STEXT_BLOCK_TEXT)
			continue;
		for (fz_stext_line* line = block->u.t.first_line; line != nullptr;
				line = line->next, lineIndex++) {
			if (!glyphs.empty() && glyphs.back().c != ' ')
				glyphs.push_back({' ', fz_empty_rect, lineIndex});
			for (fz_stext_char* ch = line->first_char; ch != nullptr;
					ch = ch->next) {
				if (IsSpace(ch->c)) {
					if (!glyphs.empty() && glyphs.back().c != ' ')
						glyphs.push_back({' ', fz_rect_from_quad(ch->quad),
							lineIndex});
					continue;
				}
				glyphs.push_back({ch->c, fz_rect_from_quad(ch->quad),
					lineIndex});
			}
		}
	}
	return glyphs;
}


}	// namespace


// #pragma mark - Document::Impl


Document::Impl::Impl()
{
}


Document::Impl::~Impl()
{
	if (pdf != nullptr)
		pdf_drop_document(ThreadContext(), pdf);
}


bool
Document::Impl::ValidPage(int page) const
{
	return page >= 0 && page < (int)pageRevisions.size();
}


void
Document::Impl::Touch(int page)
{
	revision++;
	modified = true;
	if (ValidPage(page))
		pageRevisions[page] = revision;
}


void
Document::Impl::TouchAll()
{
	revision++;
	modified = true;
	for (uint64_t& pageRevision : pageRevisions)
		pageRevision = revision;
}


void
Document::Impl::ResetPageRevisions()
{
	fz_context* ctx = ThreadContext();
	int count = 0;
	Mu(ctx, [&] { count = pdf_count_pages(ctx, pdf); });
	revision++;
	pageRevisions.assign(count, revision);
}


fz_page*
Document::Impl::LoadPage(fz_context* ctx, int page) const
{
	fz_page* result = nullptr;
	Mu(ctx, [&] { result = fz_load_page(ctx, &pdf->super, page); });
	return result;
}


pdf_obj*
Document::Impl::PageObject(fz_context* ctx, int page) const
{
	pdf_obj* result = nullptr;
	Mu(ctx, [&] { result = pdf_lookup_page_obj(ctx, pdf, page); });
	return result;
}


fz_stext_page*
Document::Impl::LoadText(fz_context* ctx, int page, bool images) const
{
	PageRef pageRef(LoadPage(ctx, page));
	fz_stext_options options;
	memset(&options, 0, sizeof(options));
	options.flags = images ? FZ_STEXT_PRESERVE_IMAGES : 0;
	fz_stext_page* text = nullptr;
	Mu(ctx, [&] {
		text = fz_new_stext_page_from_page(ctx, pageRef.Get(), &options);
	});
	return text;
}


fz_matrix
Document::Impl::PageToUser(fz_context* ctx, int page) const
{
	pdf_obj* object = PageObject(ctx, page);
	fz_rect mediabox;
	fz_matrix ctm;
	Mu(ctx, [&] { pdf_page_obj_transform(ctx, object, &mediabox, &ctm); });
	return fz_invert_matrix(ctm);
}


fz_rect
Document::Impl::PageBounds(fz_context* ctx, int page) const
{
	PageRef pageRef(LoadPage(ctx, page));
	fz_rect bounds;
	Mu(ctx, [&] { bounds = fz_bound_page(ctx, pageRef.Get()); });
	return bounds;
}


// #pragma mark - Document


Document::Document()
	:
	fImpl(new Impl)
{
}


Document::~Document()
{
}


Status
Document::Open(const std::string& path, std::unique_ptr<Document>* _document,
	const std::string& password)
{
	if (_document == nullptr)
		return Status(kStatusBadValue);
	_document->reset();
	if (!FileExists(path))
		return Status(kStatusNotFound, "The file \"" + path
			+ "\" could not be found.");
	try {
		fz_context* ctx = ThreadContext();
		std::unique_ptr<Document> document(new Document);
		Status status = OpenPdf(ctx, path, password, &document->fImpl->pdf);
		if (!status.Ok())
			return status;
		document->fImpl->path = path;
		document->fImpl->password = password;
		document->fImpl->fromFile = true;
		document->fImpl->ResetPageRevisions();
		if (document->fImpl->pageRevisions.empty())
			return Status(kStatusFormatError, "The document has no pages.");
		*_document = std::move(document);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error, kStatusFormatError);
	}
}


Status
Document::CreateFromImages(const std::vector<std::string>& paths,
	std::unique_ptr<Document>* _document)
{
	if (_document == nullptr || paths.empty())
		return Status(kStatusBadValue);
	_document->reset();
	for (const std::string& path : paths) {
		if (!FileExists(path))
			return Status(kStatusNotFound, "The file \"" + path
				+ "\" could not be found.");
	}
	try {
		fz_context* ctx = ThreadContext();
		std::unique_ptr<Document> document(new Document);
		Impl* impl = document->fImpl.get();
		Mu(ctx, [&] { impl->pdf = pdf_create_document(ctx); });
		for (size_t i = 0; i < paths.size(); i++)
			InsertImagePageAt(ctx, impl->pdf, (int)i, paths[i]);
		impl->ResetPageRevisions();
		impl->modified = true;
		*_document = std::move(document);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error, kStatusFormatError);
	}
}


Status
Document::CreateFromPages(const Document& source,
	const std::vector<int>& pages, std::unique_ptr<Document>* _document)
{
	if (_document == nullptr || pages.empty())
		return Status(kStatusBadValue);
	_document->reset();
	Impl* from = source.fImpl.get();
	std::lock_guard<std::recursive_mutex> _(from->lock);
	for (int page : pages) {
		if (!from->ValidPage(page))
			return Status(kStatusBadValue);
	}
	try {
		fz_context* ctx = ThreadContext();
		std::unique_ptr<Document> document(new Document);
		Impl* impl = document->fImpl.get();
		Mu(ctx, [&] { impl->pdf = pdf_create_document(ctx); });
		// One map for all pages, so that what they share (fonts, images)
		// is copied once.
		MuRef<pdf_graft_map, pdf_drop_graft_map> map;
		Mu(ctx, [&] { *map.Out() = pdf_new_graft_map(ctx, impl->pdf); });
		pdf_document* pdf = impl->pdf;
		for (size_t i = 0; i < pages.size(); i++) {
			int to = (int)i;
			int page = pages[i];
			pdf_obj* object = from->PageObject(ctx, page);
			Mu(ctx, [&] {
				// Contents, Resources, the boxes and /Rotate.
				pdf_graft_mapped_page(ctx, map.Get(), to, from->pdf, page);
				// And the OCR layer's record (TextLayer.cpp), through the
				// same map, so that it names the copied streams and a
				// later OCR run replaces the layer instead of adding one.
				pdf_obj* layer = pdf_dict_gets(ctx, object, "PowerPageOCR");
				if (layer != nullptr)
					pdf_dict_puts_drop(ctx, pdf_lookup_page_obj(ctx, pdf, to),
						"PowerPageOCR", pdf_graft_mapped_object(ctx,
							map.Get(), layer));
			});
		}
		// shortcut: annotations, links and form fields are not copied;
		// graft /Annots (minus /P and /Parent) when the dialog needs them.
		impl->ResetPageRevisions();
		impl->modified = true;
		*_document = std::move(document);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


std::string
Document::Path() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->path;
}


std::string
Document::Title() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	try {
		fz_context* ctx = ThreadContext();
		char buffer[512];
		int length = -1;
		Mu(ctx, [&] {
			length = fz_lookup_metadata(ctx, &fImpl->pdf->super,
				FZ_META_INFO_TITLE, buffer, sizeof(buffer));
		});
		if (length > 0)
			return buffer;
	} catch (const std::exception&) {
	}
	return "";
}


bool
Document::IsModified() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->modified;
}


Status
Document::Save(const SaveOptions& options)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (fImpl->path.empty())
		return Status(kStatusBadValue, "The document has no file yet; use "
			"Save As.");
	return SaveAs(fImpl->path, options);
}


Status
Document::SaveAs(const std::string& path, const SaveOptions& options)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (path.empty())
		return Status(kStatusBadValue);
	Impl* impl = fImpl.get();
	try {
		fz_context* ctx = ThreadContext();
		bool samePath = path == impl->path;
		int canIncremental = 0;
		if (options.incremental && impl->fromFile && impl->incrementalOk) {
			Mu(ctx, [&] {
				canIncremental = pdf_can_be_saved_incrementally(ctx,
					impl->pdf);
			});
		}

		pdf_write_options writeOptions;
		memcpy(&writeOptions, &pdf_default_write_options,
			sizeof(writeOptions));
		std::string target = path;
		if (canIncremental) {
			// An incremental save appends to the target, so a Save As
			// starts from a copy of the original bytes.
			if (!samePath && !CopyFile(impl->path, path))
				return Status(kStatusIOError, "\"" + path + "\" could not "
					"be written.");
			writeOptions.do_incremental = 1;
		} else {
			writeOptions.do_garbage = options.garbageCollect ? 1 : 0;
			writeOptions.do_compress = 1;
			writeOptions.do_compress_images = 1;
			writeOptions.do_compress_fonts = 1;
			// Written next to the target and renamed over it, so a failed
			// save never leaves a half-written file (and saving over the
			// file being read works).
			target = path + ".powerpage-tmp";
		}
		const char* ctarget = target.c_str();
		try {
			Mu(ctx, [&] {
				pdf_save_document(ctx, impl->pdf, ctarget, &writeOptions);
			});
		} catch (...) {
			if (target != path)
				remove(target.c_str());
			throw;
		}
		if (target != path && rename(target.c_str(), path.c_str()) != 0) {
			remove(target.c_str());
			return Status(kStatusIOError, "\"" + path + "\" could not be "
				"written.");
		}

		// Read the document back from what was written, so that later
		// (incremental) saves build on this file.
		pdf_document* reopened = nullptr;
		try {
			Status status = OpenPdf(ctx, path, impl->password, &reopened);
			if (!status.Ok())
				reopened = nullptr;
		} catch (const std::exception&) {
			reopened = nullptr;
		}
		if (reopened != nullptr) {
			pdf_drop_document(ctx, impl->pdf);
			impl->pdf = reopened;
			impl->incrementalOk = true;
		} else {
			// The file is saved, but the old one is still what we read;
			// further incremental saves would not fit it.
			impl->incrementalOk = false;
		}
		impl->path = path;
		impl->fromFile = true;
		impl->modified = false;
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error, kStatusIOError);
	}
}


uint64_t
Document::Revision() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->revision;
}


uint64_t
Document::PageRevision(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return fImpl->ValidPage(page) ? fImpl->pageRevisions[page] : 0;
}


int
Document::PageCount() const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	return (int)fImpl->pageRevisions.size();
}


Status
Document::PageSize(int page, SizeF* _size) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(page) || _size == nullptr)
		return Status(kStatusBadValue);
	try {
		fz_rect bounds = fImpl->PageBounds(ThreadContext(), page);
		_size->width = bounds.x1 - bounds.x0;
		_size->height = bounds.y1 - bounds.y0;
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


int
Document::PageRotation(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(page))
		return 0;
	try {
		fz_context* ctx = ThreadContext();
		pdf_obj* object = fImpl->PageObject(ctx, page);
		int rotate = 0;
		Mu(ctx, [&] {
			rotate = pdf_to_int(ctx, pdf_dict_get_inheritable(ctx, object,
				PDF_NAME(Rotate)));
		});
		// MuPDF treats anything not a multiple of 90 as 0, so do we.
		rotate = NormaliseRotation(rotate);
		return rotate % 90 == 0 ? rotate : 0;
	} catch (const std::exception&) {
		return 0;
	}
}


Status
Document::SetPageRotation(int page, int degrees)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(page) || degrees % 90 != 0)
		return Status(kStatusBadValue);
	try {
		fz_context* ctx = ThreadContext();
		pdf_obj* object = fImpl->PageObject(ctx, page);
		int rotate = NormaliseRotation(degrees);
		Mu(ctx, [&] {
			pdf_dict_put_int(ctx, object, PDF_NAME(Rotate), rotate);
		});
		fImpl->Touch(page);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
Document::RotatePages(const std::vector<int>& pages, int delta)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (delta % 90 != 0)
		return Status(kStatusBadValue);
	for (int page : pages) {
		if (!fImpl->ValidPage(page))
			return Status(kStatusBadValue);
	}
	for (int page : pages) {
		Status status = SetPageRotation(page, PageRotation(page) + delta);
		if (!status.Ok())
			return status;
	}
	return Status();
}


Status
Document::MovePage(int from, int to)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(from) || !fImpl->ValidPage(to))
		return Status(kStatusBadValue);
	if (from == to)
		return Status();
	try {
		fz_context* ctx = ThreadContext();
		pdf_document* pdf = fImpl->pdf;
		ObjRef page;
		Mu(ctx, [&] {
			*page.Out() = pdf_keep_obj(ctx, pdf_lookup_page_obj(ctx, pdf,
				from));
			pdf_delete_page(ctx, pdf, from);
			pdf_insert_page(ctx, pdf, to, page.Get());
		});
		uint64_t moved = fImpl->pageRevisions[from];
		fImpl->pageRevisions.erase(fImpl->pageRevisions.begin() + from);
		fImpl->pageRevisions.insert(fImpl->pageRevisions.begin() + to, moved);
		// Pages between the two positions now show other content.
		fImpl->revision++;
		fImpl->modified = true;
		for (int i = std::min(from, to); i <= std::max(from, to); i++)
			fImpl->pageRevisions[i] = fImpl->revision;
		return Status();
	} catch (const std::exception& error) {
		fImpl->ResetPageRevisions();
		return StatusFromException(error);
	}
}


Status
Document::DeletePages(const std::vector<int>& pages)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	std::vector<int> sorted = pages;
	std::sort(sorted.begin(), sorted.end());
	sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
	for (int page : sorted) {
		if (!fImpl->ValidPage(page))
			return Status(kStatusBadValue);
	}
	if (sorted.size() >= fImpl->pageRevisions.size())
		return Status(kStatusBadValue, "A document needs at least one page.");
	try {
		fz_context* ctx = ThreadContext();
		for (auto i = sorted.rbegin(); i != sorted.rend(); ++i) {
			int page = *i;
			Mu(ctx, [&] { pdf_delete_page(ctx, fImpl->pdf, page); });
		}
		fImpl->ResetPageRevisions();
		fImpl->modified = true;
		return Status();
	} catch (const std::exception& error) {
		fImpl->ResetPageRevisions();
		return StatusFromException(error);
	}
}


Status
Document::InsertImagePage(int index, const std::string& imagePath)
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (index < 0 || index > (int)fImpl->pageRevisions.size())
		return Status(kStatusBadValue);
	if (!FileExists(imagePath))
		return Status(kStatusNotFound, "The file \"" + imagePath
			+ "\" could not be found.");
	try {
		InsertImagePageAt(ThreadContext(), fImpl->pdf, index, imagePath);
		fImpl->ResetPageRevisions();
		fImpl->modified = true;
		return Status();
	} catch (const std::exception& error) {
		fImpl->ResetPageRevisions();
		return StatusFromException(error, kStatusFormatError);
	}
}


// #pragma mark - Rendering


Status
Document::RenderPage(int page, float scale, Bitmap* _bitmap,
	const RenderOptions& options) const
{
	if (_bitmap == nullptr || !(scale > 0) || scale > 64
		|| options.extraRotation % 90 != 0)
		return Status(kStatusBadValue);
	try {
		fz_context* ctx = ThreadContext();
		DisplayListRef list;
		fz_rect bounds;
		{
			// Only building the display list needs the document; drawing
			// it runs without the lock.
			std::lock_guard<std::recursive_mutex> _(fImpl->lock);
			if (!fImpl->ValidPage(page))
				return Status(kStatusBadValue);
			PageRef pageRef(fImpl->LoadPage(ctx, page));
			bool annotations = options.annotations;
			Mu(ctx, [&] {
				bounds = fz_bound_page(ctx, pageRef.Get());
				if (annotations)
					*list.Out() = fz_new_display_list_from_page(ctx,
						pageRef.Get());
				else
					*list.Out() = fz_new_display_list_from_page_contents(ctx,
						pageRef.Get());
			});
		}

		// Displayed space at this scale and extra rotation, moved so that
		// the whole page starts at (0, 0); the clip is in that space, in
		// points.
		fz_matrix ctm = fz_concat(fz_scale(scale, scale),
			fz_rotate((float)NormaliseRotation(options.extraRotation)));
		fz_rect full = fz_transform_rect(bounds, ctm);
		ctm = fz_concat(ctm, fz_translate(-full.x0, -full.y0));
		fz_irect box = fz_round_rect(fz_transform_rect(bounds, ctm));
		if (options.clip.Width() > 0 && options.clip.Height() > 0) {
			fz_rect clip = fz_transform_rect(ToFzRect(options.clip),
				fz_scale(scale, scale));
			box = fz_intersect_irect(box, fz_round_rect(clip));
		}
		int width = box.x1 - box.x0;
		int height = box.y1 - box.y0;
		if (width <= 0 || height <= 0)
			return Status(kStatusBadValue);
		if ((int64_t)width * height > (int64_t)1 << 28)
			return Status(kStatusNoMemory, "The page is too large to show "
				"at this zoom.");

		PixmapRef pixmap;
		Mu(ctx, [&] {
			*pixmap.Out() = fz_new_pixmap_with_bbox(ctx,
				fz_device_rgb(ctx), box, nullptr, 0);
			fz_clear_pixmap_with_value(ctx, pixmap.Get(), 0xff);
		});

		// In bands when it can be cancelled, so a stale render stops soon.
		int bandHeight = options.cancel != nullptr ? 256 : height;
		for (int y = box.y0; y < box.y1; y += bandHeight) {
			if (options.cancel != nullptr && *options.cancel)
				return Status(kStatusCancelled);
			fz_irect band = fz_make_irect(box.x0, y, box.x1,
				std::min(y + bandHeight, box.y1));
			DeviceRef device;
			Mu(ctx, [&] {
				*device.Out() = fz_new_draw_device_with_bbox(ctx, ctm,
					pixmap.Get(), &band);
				fz_run_display_list(ctx, list.Get(), device.Get(),
					fz_identity, fz_transform_rect(fz_rect_from_irect(band),
						fz_invert_matrix(ctm)), nullptr);
				fz_close_device(ctx, device.Get());
			});
		}

		_bitmap->width = width;
		_bitmap->height = height;
		_bitmap->pixels.resize((size_t)width * height);
		const unsigned char* samples = fz_pixmap_samples(ctx, pixmap.Get());
		ptrdiff_t stride = fz_pixmap_stride(ctx, pixmap.Get());
		for (int y = 0; y < height; y++) {
			const unsigned char* row = samples + y * stride;
			uint32_t* out = _bitmap->pixels.data() + (size_t)y * width;
			for (int x = 0; x < width; x++, row += 3)
				out[x] = 0xff000000u | (row[0] << 16) | (row[1] << 8) | row[2];
		}
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
Document::RenderThumbnail(int page, int maxSize, Bitmap* _bitmap) const
{
	if (maxSize <= 0)
		return Status(kStatusBadValue);
	SizeF size;
	Status status = PageSize(page, &size);
	if (!status.Ok())
		return status;
	float longest = std::max(size.width, size.height);
	if (longest <= 0)
		return Status(kStatusFormatError);
	// A hair under, so rounding up never gives maxSize + 1.
	float scale = (maxSize - 0.01f) / longest;
	return RenderPage(page, scale, _bitmap);
}


// #pragma mark - Structure and text


namespace {


void
ConvertOutline(fz_context* ctx, fz_document* document, fz_outline* outline,
	std::vector<OutlineItem>* _items)
{
	for (; outline != nullptr; outline = outline->next) {
		OutlineItem item;
		item.title = outline->title != nullptr ? outline->title : "";
		int page = -1;
		fz_location location = outline->page;
		try {
			Mu(ctx, [&] {
				page = fz_page_number_from_location(ctx, document, location);
			});
		} catch (const std::exception&) {
			page = -1;
		}
		item.page = page;
		ConvertOutline(ctx, document, outline->down, &item.children);
		_items->push_back(std::move(item));
	}
}


}	// namespace


Status
Document::GetOutline(std::vector<OutlineItem>* _items) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (_items == nullptr)
		return Status(kStatusBadValue);
	_items->clear();
	try {
		fz_context* ctx = ThreadContext();
		fz_outline* outline = nullptr;
		Mu(ctx, [&] { outline = fz_load_outline(ctx, &fImpl->pdf->super); });
		try {
			ConvertOutline(ctx, &fImpl->pdf->super, outline, _items);
		} catch (...) {
			fz_drop_outline(ctx, outline);
			throw;
		}
		fz_drop_outline(ctx, outline);
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


Status
Document::GetPageText(int page, PageText* _text) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(page) || _text == nullptr)
		return Status(kStatusBadValue);
	_text->lines.clear();
	try {
		fz_context* ctx = ThreadContext();
		STextRef text(fImpl->LoadText(ctx, page));
		for (fz_stext_block* block = text->first_block; block != nullptr;
				block = block->next) {
			if (block->type != FZ_STEXT_BLOCK_TEXT)
				continue;
			for (fz_stext_line* line = block->u.t.first_line;
					line != nullptr; line = line->next) {
				TextLine textLine;
				TextWord word;
				fz_rect wordBox = fz_empty_rect;
				auto flush = [&] {
					if (word.text.empty())
						return;
					word.box = ToRectF(wordBox);
					textLine.words.push_back(word);
					word = TextWord();
					wordBox = fz_empty_rect;
				};
				for (fz_stext_char* ch = line->first_char; ch != nullptr;
						ch = ch->next) {
					if (IsSpace(ch->c)) {
						flush();
						continue;
					}
					if (word.text.empty()) {
						const char* name = ch->font != nullptr
							? fz_font_name(ctx, ch->font) : "";
						word.fromOcr = name != nullptr
							&& strstr(name, kOcrFontName) != nullptr;
					}
					AppendUtf8(word.text, ch->c);
					wordBox = fz_union_rect(wordBox,
						fz_rect_from_quad(ch->quad));
				}
				flush();
				if (textLine.words.empty())
					continue;
				fz_rect lineBox = fz_empty_rect;
				for (const TextWord& w : textLine.words)
					lineBox = fz_union_rect(lineBox, ToFzRect(w.box));
				textLine.box = ToRectF(lineBox);
				_text->lines.push_back(std::move(textLine));
			}
		}
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


bool
Document::PageHasText(int page) const
{
	std::lock_guard<std::recursive_mutex> _(fImpl->lock);
	if (!fImpl->ValidPage(page))
		return false;
	try {
		STextRef text(fImpl->LoadText(ThreadContext(), page));
		for (fz_stext_block* block = text->first_block; block != nullptr;
				block = block->next) {
			if (block->type != FZ_STEXT_BLOCK_TEXT)
				continue;
			for (fz_stext_line* line = block->u.t.first_line;
					line != nullptr; line = line->next) {
				for (fz_stext_char* ch = line->first_char; ch != nullptr;
						ch = ch->next) {
					if (!IsSpace(ch->c))
						return true;
				}
			}
		}
	} catch (const std::exception&) {
	}
	return false;
}


Status
Document::Search(const std::string& query, const SearchOptions& options,
	std::vector<SearchHit>* _hits, int firstPage, ProgressFunc progress) const
{
	if (_hits == nullptr)
		return Status(kStatusBadValue);
	_hits->clear();

	// The needle: whitespace collapsed and trimmed, case folded if asked.
	std::vector<int> needle;
	for (int c : DecodeUtf8(query)) {
		if (IsSpace(c)) {
			if (!needle.empty() && needle.back() != ' ')
				needle.push_back(' ');
			continue;
		}
		needle.push_back(options.caseSensitive ? c : FoldCase(c));
	}
	while (!needle.empty() && needle.back() == ' ')
		needle.pop_back();
	if (needle.empty())
		return Status(kStatusBadValue, "There is nothing to search for.");

	int count = PageCount();
	if (count == 0)
		return Status();
	if (firstPage < 0 || firstPage >= count)
		firstPage = 0;

	try {
		fz_context* ctx = ThreadContext();
		for (int i = 0; i < count; i++) {
			int page = (firstPage + i) % count;
			if (progress && !progress(i, count, "Searching"))
				return Status(kStatusCancelled);

			std::vector<Glyph> glyphs;
			{
				// The lock per page, so rendering goes on meanwhile.
				std::lock_guard<std::recursive_mutex> _(fImpl->lock);
				if (page >= (int)fImpl->pageRevisions.size())
					break;
				STextRef text(fImpl->LoadText(ctx, page));
				glyphs = PageGlyphs(text.Get());
			}
			if (!options.caseSensitive) {
				for (Glyph& glyph : glyphs)
					glyph.c = FoldCase(glyph.c);
			}

			size_t n = needle.size();
			for (size_t start = 0; start + n <= glyphs.size(); start++) {
				size_t k = 0;
				while (k < n && glyphs[start + k].c == needle[k])
					k++;
				if (k < n)
					continue;
				if (options.wholeWords) {
					if (start > 0 && IsWordChar(glyphs[start - 1].c)
						&& IsWordChar(needle.front()))
						continue;
					if (start + n < glyphs.size()
						&& IsWordChar(glyphs[start + n].c)
						&& IsWordChar(needle.back()))
						continue;
				}
				SearchHit hit;
				hit.page = page;
				int line = -1;
				fz_rect box = fz_empty_rect;
				for (size_t j = start; j < start + n; j++) {
					const Glyph& glyph = glyphs[j];
					if (fz_is_empty_rect(glyph.box))
						continue;
					if (glyph.line != line && !fz_is_empty_rect(box)) {
						hit.boxes.push_back(ToRectF(box));
						box = fz_empty_rect;
					}
					line = glyph.line;
					box = fz_union_rect(box, glyph.box);
				}
				if (!fz_is_empty_rect(box))
					hit.boxes.push_back(ToRectF(box));
				_hits->push_back(std::move(hit));
				if (options.maxHits > 0
					&& (int)_hits->size() >= options.maxHits)
					return Status();
				start += n - 1;
			}
		}
		if (progress)
			progress(count, count, "Searching");
		return Status();
	} catch (const std::exception& error) {
		return StatusFromException(error);
	}
}


}	// namespace pp
