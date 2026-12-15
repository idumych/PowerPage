/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "ThumbnailView.h"

#include <Bitmap.h>
#include <ControlLook.h>
#include <ScrollBar.h>
#include <String.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"
#include "JournalView.h"
#include "Renderer.h"


static const float kMargin = 10;


ThumbnailView::ThumbnailView(pp::Journal* journal, Renderer* renderer)
	:
	BView("thumbnails", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fJournal(journal),
	fRenderer(renderer),
	fThumbWidth(100),
	fHeight(0),
	fCurrentPage(0),
	fGeneration(1),
	fPressed(-1),
	fDragging(false),
	fDropIndex(-1)
{
	SetViewUIColor(B_LIST_BACKGROUND_COLOR);
}


ThumbnailView::~ThumbnailView()
{
	for (auto& entry : fCache)
		delete entry.second.bitmap;
}


void
ThumbnailView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_Layout();
}


void
ThumbnailView::FrameResized(float width, float height)
{
	_Layout();
}


void
ThumbnailView::_Layout()
{
	const std::vector<pp::JournalPage>& pages = fJournal->Pages();
	int32 count = pages.size();
	fSizes.resize(count);
	for (int32 i = 0; i < count; i++)
		fSizes[i] = pages[i].size;

	font_height fh;
	GetFontHeight(&fh);
	float labelHeight = ceilf(fh.ascent + fh.descent) + 4;
	float width = std::max(40.0f, Bounds().Width() + 1 - 2 * kMargin);
	float thumbWidth = std::min(width, 160.0f);
	if (thumbWidth != fThumbWidth) {
		fThumbWidth = thumbWidth;
		fGeneration++;
		fRenderer->SetGeneration(kRenderThumbnail, fGeneration);
	}

	fCells.resize(count);
	float y = kMargin;
	for (int32 i = 0; i < count; i++) {
		float aspect = fSizes[i].height / std::max(1.0f, fSizes[i].width);
		float thumbHeight = ceilf(std::min(fThumbWidth * aspect,
			fThumbWidth * 1.6f));
		fCells[i].Set(0, y - 4, Bounds().Width(), y + thumbHeight + labelHeight
			+ 2);
		y += thumbHeight + labelHeight + 10;
	}
	fHeight = y;

	BScrollBar* bar = ScrollBar(B_VERTICAL);
	if (bar != NULL) {
		float visible = Bounds().Height() + 1;
		bar->SetRange(0, std::max(0.0f, fHeight - visible));
		bar->SetProportion(std::min(1.0f, visible / std::max(1.0f, fHeight)));
		bar->SetSteps(40, std::max(40.0f, visible - 40));
	}
	Invalidate();
	_RequestVisible();
}


// The pages laid out that the journal still has: an undo can take pages
// away before JournalChanged() lays them out again
int32
ThumbnailView::_Count() const
{
	return std::min(std::min(fCells.size(), fSizes.size()),
		fJournal->Pages().size());
}


BRect
ThumbnailView::_ThumbRect(int32 page) const
{
	const BRect& cell = fCells[page];
	float aspect = fSizes[page].height / std::max(1.0f, fSizes[page].width);
	float height = ceilf(std::min(fThumbWidth * aspect, fThumbWidth * 1.6f));
	float width = std::min(fThumbWidth, ceilf(height / std::max(0.01f, aspect)));
	float x = floorf((Bounds().Width() + 1 - width) / 2);
	return BRect(x, cell.top + 4, x + width - 1, cell.top + 4 + height - 1);
}


void
ThumbnailView::ScrollTo(BPoint where)
{
	where.x = 0;
	where.y = std::max(0.0f, std::min(where.y,
		fHeight - Bounds().Height() - 1));
	BView::ScrollTo(where);
	_RequestVisible();
}


void
ThumbnailView::_RequestVisible()
{
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (Window() == NULL || pdf == NULL)
		return;
	BRect bounds = Bounds().InsetByCopy(0, -Bounds().Height());
	for (int32 page = 0; page < _Count(); page++) {
		const pp::Background& background
			= fJournal->Pages()[page].background;
		if (!fCells[page].Intersects(bounds)
			|| background.kind != pp::kBackgroundPdf
			|| background.pdfPage < 0
			|| background.pdfPage >= pdf->PageCount())
			continue;
		BRect thumb = _ThumbRect(page);
		float scale = (thumb.Width() + 1)
			/ std::max(1.0f, fSizes[page].width);
		int32 pdfPage = background.pdfPage;
		uint64 revision = pdf->PageRevision(pdfPage);
		auto it = fCache.find(pdfPage);
		if (it != fCache.end() && it->second.revision == revision
			&& fabsf(it->second.scale - scale) < 0.001f)
			continue;
		RenderRequest request;
		request.page = pdfPage;
		request.kind = kRenderThumbnail;
		request.scale = scale;
		request.revision = revision;
		request.generation = fGeneration;
		request.target = BMessenger(this);
		fRenderer->Request(request);
	}
}


void
ThumbnailView::Draw(BRect updateRect)
{
	rgb_color base = ui_color(B_LIST_BACKGROUND_COLOR);
	SetHighColor(base);
	FillRect(updateRect);
	for (int32 page = 0; page < _Count(); page++) {
		BRect cell = fCells[page];
		if (!cell.Intersects(updateRect))
			continue;
		if (page == fCurrentPage) {
			SetHighColor(ui_color(B_LIST_SELECTED_BACKGROUND_COLOR));
			FillRect(cell.InsetByCopy(4, 0));
		}
		BRect thumb = _ThumbRect(page);
		SetHighColor(tint_color(base, B_DARKEN_2_TINT));
		FillRect(thumb.OffsetByCopy(2, 2));
		// shortcut: strokes are drawn again on every update; cache a bitmap
		// per page if long journals scroll slowly
		const pp::JournalPage& journalPage = fJournal->Pages()[page];
		const BBitmap* pdfRender = NULL;
		if (journalPage.background.kind == pp::kBackgroundPdf) {
			auto it = fCache.find(journalPage.background.pdfPage);
			if (it != fCache.end())
				pdfRender = it->second.bitmap;
		}
		PushState();
		ClipToRect(thumb);
		DrawJournalPage(this, journalPage,
			(thumb.Width() + 1) / std::max(1.0f, fSizes[page].width),
			thumb.LeftTop(), pdfRender);
		PopState();
		SetHighColor(page == fCurrentPage
			? ui_color(B_NAVIGATION_BASE_COLOR)
			: tint_color(base, B_DARKEN_4_TINT));
		StrokeRect(thumb.InsetByCopy(-1, -1));
		if (page == fCurrentPage)
			StrokeRect(thumb.InsetByCopy(-2, -2));

		BString label;
		label << page + 1;
		font_height fh;
		GetFontHeight(&fh);
		SetHighColor(ui_color(page == fCurrentPage
			? B_LIST_SELECTED_ITEM_TEXT_COLOR : B_LIST_ITEM_TEXT_COLOR));
		SetLowColor(page == fCurrentPage
			? ui_color(B_LIST_SELECTED_BACKGROUND_COLOR) : base);
		DrawString(label, BPoint(floorf((Bounds().Width() - StringWidth(label))
			/ 2), thumb.bottom + 4 + ceilf(fh.ascent)));
	}

	if (fDragging && fDropIndex >= 0) {
		float y = fDropIndex < (int32)fCells.size()
			? fCells[fDropIndex].top - 3 : fHeight - 6;
		SetHighColor(ui_color(B_NAVIGATION_BASE_COLOR));
		FillRect(BRect(kMargin, y - 1, Bounds().Width() - kMargin, y + 1));
	}
}


int32
ThumbnailView::_CellAt(BPoint where) const
{
	for (int32 i = 0; i < (int32)fCells.size(); i++) {
		if (fCells[i].Contains(where))
			return i;
	}
	return -1;
}


int32
ThumbnailView::_DropIndex(BPoint where) const
{
	for (int32 i = 0; i < (int32)fCells.size(); i++) {
		if (where.y < (fCells[i].top + fCells[i].bottom) / 2)
			return i;
	}
	return fCells.size();
}


void
ThumbnailView::MouseDown(BPoint where)
{
	fPressed = _CellAt(where);
	fPressPoint = where;
	fDragging = false;
	if (fPressed >= 0)
		SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
ThumbnailView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	if (fPressed < 0)
		return;
	if (!fDragging && fabsf(where.y - fPressPoint.y) > 6)
		fDragging = true;
	if (fDragging) {
		int32 index = _DropIndex(where);
		if (index != fDropIndex) {
			fDropIndex = index;
			Invalidate();
		}
		// scroll at the edges
		BRect bounds = Bounds();
		if (where.y < bounds.top + 10)
			ScrollBy(0, -10);
		else if (where.y > bounds.bottom - 10)
			ScrollBy(0, 10);
	}
}


void
ThumbnailView::MouseUp(BPoint where)
{
	if (fPressed < 0)
		return;
	if (fDragging) {
		int32 to = fDropIndex;
		// MovePage's "to" is the final index after removal
		if (to > fPressed)
			to--;
		if (to != fPressed && to >= 0) {
			BMessage message(kMsgMovePage);
			message.AddInt32("from", fPressed);
			message.AddInt32("to", to);
			fTarget.SendMessage(&message);
		}
	} else {
		BMessage message(kMsgGoToPage);
		message.AddInt32("page", fPressed);
		fTarget.SendMessage(&message);
	}
	fPressed = -1;
	fDragging = false;
	fDropIndex = -1;
	Invalidate();
}


void
ThumbnailView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPageRendered:
		{
			BBitmap* bitmap = NULL;
			if (message->FindPointer("bitmap", (void**)&bitmap) != B_OK)
				break;
			int32 pdfPage = message->GetInt32("page", -1);
			if (pdfPage < 0) {
				delete bitmap;
				break;
			}
			Entry& entry = fCache[pdfPage];
			delete entry.bitmap;
			entry.bitmap = bitmap;
			entry.scale = message->GetFloat("scale", 0);
			entry.revision = (uint64)message->GetInt64("revision", 0);
			// every journal page showing that PDF page
			for (int32 page = 0; page < _Count(); page++) {
				const pp::Background& background
					= fJournal->Pages()[page].background;
				if (background.kind == pp::kBackgroundPdf
					&& background.pdfPage == pdfPage)
					Invalidate(fCells[page]);
			}
			break;
		}
		default:
			BView::MessageReceived(message);
	}
}


void
ThumbnailView::SetCurrentPage(int32 page)
{
	if (page == fCurrentPage)
		return;
	if (fCurrentPage < (int32)fCells.size())
		Invalidate(fCells[fCurrentPage]);
	fCurrentPage = page;
	if (page < 0 || page >= (int32)fCells.size())
		return;
	Invalidate(fCells[page]);
	BRect bounds = Bounds();
	if (!bounds.Contains(fCells[page])) {
		if (fCells[page].top < bounds.top)
			ScrollTo(BPoint(0, fCells[page].top));
		else
			ScrollTo(BPoint(0, fCells[page].bottom - bounds.Height()));
	}
}


void
ThumbnailView::JournalChanged()
{
	// PDF renders are cached by PDF page and checked against its revision,
	// so they stay valid when journal pages move
	_Layout();
}
