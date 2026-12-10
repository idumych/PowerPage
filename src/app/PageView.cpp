/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "PageView.h"

#include <AffineTransform.h>
#include <Bitmap.h>
#include <Clipboard.h>
#include <Cursor.h>
#include <Message.h>
#include <ScrollBar.h>
#include <Window.h>

#include <algorithm>
#include <cmath>

#include "Constants.h"
#include "Renderer.h"


static const float kGap = 12;
// Pages larger than this many pixels are rendered only where visible.
static const float kMaxWholePagePixels = 6000000;
static const float kTile = 256;
static const float kZoomSteps[] = {0.1f, 0.25f, 0.333f, 0.5f, 0.667f, 0.75f,
	1.0f, 1.25f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f};
static const int32 kZoomStepCount = sizeof(kZoomSteps) / sizeof(kZoomSteps[0]);


PageView::PageView(std::shared_ptr<pp::Document> document, Renderer* renderer)
	:
	BView("page view", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE),
	fDocument(document),
	fRenderer(renderer),
	fDocumentWidth(0),
	fDocumentHeight(0),
	fScale(1),
	fZoom(1),
	fZoomMode(kZoomFitWidth),
	fRotation(0),
	fGeneration(1),
	fCurrentPage(0),
	fTool(kToolHand),
	fTracking(false),
	fCurrentHit(-1),
	fPreviewPage(-1),
	fPreviewAngle(0)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
}


PageView::~PageView()
{
	for (auto& entry : fCache)
		delete entry.second.bitmap;
}


void
PageView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_Layout(false);
}


void
PageView::FrameResized(float width, float height)
{
	_Layout(true);
	Invalidate();
}


float
PageView::_ScreenScale() const
{
	// 100 % shows a page at about its printed size on a 96 dpi screen
	return 96.0f / 72.0f;
}


float
PageView::_FitScale(int32 mode) const
{
	float viewWidth = Bounds().Width() + 1 - 2 * kGap;
	float viewHeight = Bounds().Height() + 1 - 2 * kGap;
	float maxWidth = 1;
	for (const Slot& slot : fSlots) {
		float width = (fRotation % 180) ? slot.size.height : slot.size.width;
		maxWidth = std::max(maxWidth, width);
	}
	float scale = viewWidth / maxWidth;
	if (mode == kZoomFitPage && !fSlots.empty()) {
		const Slot& slot = fSlots[std::min((size_t)fCurrentPage,
			fSlots.size() - 1)];
		float width = (fRotation % 180) ? slot.size.height : slot.size.width;
		float height = (fRotation % 180) ? slot.size.width : slot.size.height;
		scale = std::min(viewWidth / std::max(width, 1.0f),
			viewHeight / std::max(height, 1.0f));
	}
	return std::max(0.02f, scale);
}


void
PageView::_Layout(bool keepPosition)
{
	int32 anchor = fCurrentPage;
	float fraction = 0;
	if (keepPosition && anchor < (int32)fSlots.size()) {
		BRect frame = fSlots[anchor].frame;
		fraction = (Bounds().top - frame.top) / std::max(1.0f, frame.Height());
	}

	int32 count = fDocument->PageCount();
	fSlots.resize(count);
	for (int32 i = 0; i < count; i++)
		fDocument->PageSize(i, &fSlots[i].size);

	if (fZoomMode != kZoomCustom) {
		float scale = fZoomMode == kZoomActualSize
			? _ScreenScale() : _FitScale(fZoomMode);
		if (scale != fScale) {
			fScale = scale;
			fGeneration++;
			fRenderer->SetGeneration(kRenderPage, fGeneration);
		}
		fZoom = fScale / _ScreenScale();
	}

	float maxWidth = 0;
	for (Slot& slot : fSlots) {
		float width = (fRotation % 180) ? slot.size.height : slot.size.width;
		maxWidth = std::max(maxWidth, ceilf(width * fScale));
	}
	fDocumentWidth = std::max(maxWidth + 2 * kGap, Bounds().Width() + 1);
	float y = kGap;
	for (Slot& slot : fSlots) {
		float width = (fRotation % 180) ? slot.size.height : slot.size.width;
		float height = (fRotation % 180) ? slot.size.width : slot.size.height;
		width = ceilf(width * fScale);
		height = ceilf(height * fScale);
		float x = floorf((fDocumentWidth - width) / 2);
		slot.frame.Set(x, y, x + width - 1, y + height - 1);
		y += height + kGap;
	}
	fDocumentHeight = y;

	_UpdateScrollBars();
	if (keepPosition && anchor < (int32)fSlots.size()) {
		BRect frame = fSlots[anchor].frame;
		float left = Bounds().left;
		if (fDocumentWidth <= Bounds().Width() + 1)
			left = 0;
		ScrollTo(BPoint(left, frame.top + fraction * frame.Height()));
	} else
		_RequestVisible();
}


void
PageView::_UpdateScrollBars()
{
	BRect bounds = Bounds();
	BScrollBar* vertical = ScrollBar(B_VERTICAL);
	if (vertical != NULL) {
		float range = std::max(0.0f, fDocumentHeight - bounds.Height() - 1);
		vertical->SetRange(0, range);
		vertical->SetProportion(std::min(1.0f,
			(bounds.Height() + 1) / std::max(1.0f, fDocumentHeight)));
		vertical->SetSteps(40, std::max(40.0f, bounds.Height() - 40));
	}
	BScrollBar* horizontal = ScrollBar(B_HORIZONTAL);
	if (horizontal != NULL) {
		float range = std::max(0.0f, fDocumentWidth - bounds.Width() - 1);
		horizontal->SetRange(0, range);
		horizontal->SetProportion(std::min(1.0f,
			(bounds.Width() + 1) / std::max(1.0f, fDocumentWidth)));
		horizontal->SetSteps(40, std::max(40.0f, bounds.Width() - 40));
	}
}


void
PageView::ScrollTo(BPoint where)
{
	BRect bounds = Bounds();
	where.x = std::max(0.0f, std::min(where.x,
		fDocumentWidth - bounds.Width() - 1));
	where.y = std::max(0.0f, std::min(where.y,
		fDocumentHeight - bounds.Height() - 1));
	BView::ScrollTo(where);
	_UpdateCurrentPage();
	_RequestVisible();
}


void
PageView::_UpdateCurrentPage()
{
	if (fSlots.empty())
		return;
	BRect bounds = Bounds();
	float probe = bounds.top + (bounds.Height() + 1) / 3;
	int32 page = fCurrentPage;
	for (int32 i = 0; i < (int32)fSlots.size(); i++) {
		if (fSlots[i].frame.bottom + kGap >= probe) {
			page = i;
			break;
		}
	}
	// at the very end, the last page is current even if short
	if (bounds.bottom >= fDocumentHeight - 2)
		page = fSlots.size() - 1;
	if (page != fCurrentPage) {
		fCurrentPage = page;
		_Notify(kMsgPageChanged);
	}
}


void
PageView::_Notify(uint32 what)
{
	BMessage message(what);
	message.AddPointer("source", this);
	message.AddInt32("page", fCurrentPage);
	message.AddInt32("count", (int32)fSlots.size());
	message.AddFloat("zoom", fZoom);
	message.AddInt32("mode", fZoomMode);
	message.AddBool("selection", HasSelection());
	fTarget.SendMessage(&message);
}


BRect
PageView::_VisiblePart(int32 page) const
{
	return fSlots[page].frame & Bounds();
}


void
PageView::_RequestVisible()
{
	if (fSlots.empty() || Window() == NULL)
		return;
	BRect bounds = Bounds();
	BRect wanted = bounds.InsetByCopy(0, -bounds.Height() * 0.5f);
	for (int32 page = 0; page < (int32)fSlots.size(); page++) {
		const BRect& frame = fSlots[page].frame;
		if (!frame.Intersects(wanted))
			continue;

		RenderRequest request;
		request.page = page;
		request.kind = kRenderPage;
		request.scale = fScale;
		request.rotation = fRotation;
		request.revision = fDocument->PageRevision(page);
		request.generation = fGeneration;
		request.target = BMessenger(this);

		BRect needClip;	// in view pixels relative to the page
		if ((frame.Width() + 1) * (frame.Height() + 1) > kMaxWholePagePixels) {
			BRect visible = frame & bounds.InsetByCopy(-bounds.Width() * 0.25f,
				-bounds.Height() * 0.25f);
			if (!visible.IsValid())
				continue;
			visible.OffsetBy(-frame.left, -frame.top);
			// snap to tiles, so small scrolls ask for the same render
			needClip.Set(floorf(visible.left / kTile) * kTile,
				floorf(visible.top / kTile) * kTile,
				std::min(frame.Width() + 1, ceilf((visible.right + 1) / kTile)
					* kTile),
				std::min(frame.Height() + 1, ceilf((visible.bottom + 1) / kTile)
					* kTile));
			request.clip = pp::RectF{needClip.left / fScale,
				needClip.top / fScale, needClip.right / fScale,
				needClip.bottom / fScale};
		}

		auto it = fCache.find(page);
		if (it != fCache.end()) {
			const CacheEntry& entry = it->second;
			bool same = entry.scale == fScale && entry.rotation == fRotation
				&& entry.revision == request.revision;
			if (same && !entry.clip.IsValid() && !needClip.IsValid())
				continue;
			if (same && entry.clip.IsValid() && needClip.IsValid()) {
				BRect have(entry.clip.left * fScale, entry.clip.top * fScale,
					entry.clip.right * fScale, entry.clip.bottom * fScale);
				BRect visible = (frame & bounds).OffsetByCopy(-frame.left,
					-frame.top);
				if (have.Contains(visible))
					continue;
			}
		}
		fRenderer->Request(request);
	}
	_Evict();
}


void
PageView::_Evict()
{
	if (fSlots.empty())
		return;
	BRect bounds = Bounds();
	int32 first = (int32)fSlots.size();
	int32 last = -1;
	for (int32 i = 0; i < (int32)fSlots.size(); i++) {
		if (fSlots[i].frame.Intersects(bounds)) {
			first = std::min(first, i);
			last = std::max(last, i);
		}
	}
	for (auto it = fCache.begin(); it != fCache.end();) {
		if (it->first < first - 4 || it->first > last + 4
			|| it->first >= (int32)fSlots.size()) {
			delete it->second.bitmap;
			it = fCache.erase(it);
		} else
			it++;
	}
}


void
PageView::Draw(BRect updateRect)
{
	SetHighColor(LowColor());
	FillRect(updateRect);
	for (int32 page = 0; page < (int32)fSlots.size(); page++) {
		BRect frame = fSlots[page].frame.InsetByCopy(-2, -2);
		frame.right += 3;
		frame.bottom += 3;
		if (frame.Intersects(updateRect))
			_DrawPage(page, updateRect);
	}

	if (fTracking && fTool == kToolSelectText) {
		BRect rect(std::min(fTrackStart.x, fTrackNow.x),
			std::min(fTrackStart.y, fTrackNow.y),
			std::max(fTrackStart.x, fTrackNow.x),
			std::max(fTrackStart.y, fTrackNow.y));
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(ui_color(B_NAVIGATION_BASE_COLOR));
		StrokeRect(rect);
		rgb_color fill = ui_color(B_NAVIGATION_BASE_COLOR);
		fill.alpha = 40;
		SetHighColor(fill);
		FillRect(rect.InsetByCopy(1, 1));
		SetDrawingMode(B_OP_COPY);
	} else if (fTracking && fTool == kToolStraighten) {
		SetPenSize(2);
		SetHighColor(220, 60, 40);
		StrokeLine(fTrackStart, fTrackNow);
		SetPenSize(1);
	}
}


void
PageView::_DrawPage(int32 page, BRect updateRect)
{
	BRect frame = fSlots[page].frame;
	// shadow and border
	SetHighColor(tint_color(LowColor(), B_DARKEN_2_TINT));
	FillRect(frame.OffsetByCopy(3, 3));
	SetHighColor(tint_color(LowColor(), B_DARKEN_4_TINT));
	StrokeRect(frame.InsetByCopy(-1, -1));
	SetHighColor(255, 255, 255);
	FillRect(frame & updateRect);

	bool preview = page == fPreviewPage && fPreviewAngle != 0
		&& !std::isnan(fPreviewAngle);
	auto it = fCache.find(page);
	if (it != fCache.end() && it->second.bitmap != NULL) {
		const CacheEntry& entry = it->second;
		BRect bitmapBounds = entry.bitmap->Bounds();
		BRect target;
		if (entry.clip.IsValid()) {
			target.Set(entry.clip.left * fScale, entry.clip.top * fScale,
				entry.clip.right * fScale - 1, entry.clip.bottom * fScale - 1);
			target.OffsetBy(frame.left, frame.top);
		} else
			target = frame;
		// a stale render of another shape (rotated page) isn't drawn
		float aspectNow = (frame.Width() + 1) / (frame.Height() + 1);
		float aspectThen = entry.clip.IsValid() ? aspectNow
			: (bitmapBounds.Width() + 1) / (bitmapBounds.Height() + 1);
		if (fabsf(aspectNow - aspectThen) < 0.03f * aspectNow) {
			PushState();
			ClipToRect(frame);
			if (preview) {
				BPoint center((frame.left + frame.right) / 2,
					(frame.top + frame.bottom) / 2);
				BAffineTransform transform;
				transform.RotateBy(center, fPreviewAngle * M_PI / 180);
				SetTransform(transform);
			}
			DrawBitmapAsync(entry.bitmap, bitmapBounds, target,
				B_FILTER_BITMAP_BILINEAR);
			PopState();
		}
	}

	if (preview) {
		// level guides to judge the preview against
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(40, 120, 220, 110);
		float step = std::max(24.0f, (frame.Height() + 1) / 24);
		for (float y = frame.top + step; y < frame.bottom; y += step)
			StrokeLine(BPoint(frame.left, y), BPoint(frame.right, y));
		SetDrawingMode(B_OP_COPY);
	}

	// search hits, then the selection
	SetDrawingMode(B_OP_ALPHA);
	for (int32 i = 0; i < (int32)fHits.size(); i++) {
		if (fHits[i].page != page)
			continue;
		if (i == fCurrentHit)
			SetHighColor(255, 120, 0, 120);
		else
			SetHighColor(255, 220, 0, 100);
		for (const pp::RectF& box : fHits[i].boxes)
			FillRect(_ToView(page, box).InsetByCopy(-1, -1));
	}
	rgb_color selection = ui_color(B_NAVIGATION_BASE_COLOR);
	selection.alpha = 80;
	SetHighColor(selection);
	for (const SelectedWord& word : fSelection) {
		if (word.page == page)
			FillRect(_ToView(page, word.box).InsetByCopy(-1, -1));
	}
	SetDrawingMode(B_OP_COPY);
}


BPoint
PageView::_ToView(int32 page, float x, float y) const
{
	const Slot& slot = fSlots[page];
	float w = slot.size.width;
	float h = slot.size.height;
	float vx = x;
	float vy = y;
	switch (fRotation) {
		case 90: vx = h - y; vy = x; break;
		case 180: vx = w - x; vy = h - y; break;
		case 270: vx = y; vy = w - x; break;
	}
	return BPoint(slot.frame.left + vx * fScale, slot.frame.top + vy * fScale);
}


BRect
PageView::_ToView(int32 page, const pp::RectF& r) const
{
	BPoint a = _ToView(page, r.left, r.top);
	BPoint b = _ToView(page, r.right, r.bottom);
	return BRect(std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x),
		std::max(a.y, b.y));
}


pp::RectF
PageView::_ToPage(int32 page, BRect viewRect) const
{
	const Slot& slot = fSlots[page];
	float w = slot.size.width;
	float h = slot.size.height;
	auto convert = [&](BPoint p, float* _x, float* _y) {
		float vx = (p.x - slot.frame.left) / fScale;
		float vy = (p.y - slot.frame.top) / fScale;
		switch (fRotation) {
			case 90: *_x = vy; *_y = h - vx; break;
			case 180: *_x = w - vx; *_y = h - vy; break;
			case 270: *_x = w - vy; *_y = vx; break;
			default: *_x = vx; *_y = vy; break;
		}
	};
	float x1, y1, x2, y2;
	convert(viewRect.LeftTop(), &x1, &y1);
	convert(viewRect.RightBottom(), &x2, &y2);
	return pp::RectF{std::min(x1, x2), std::min(y1, y2), std::max(x1, x2),
		std::max(y1, y2)};
}


int32
PageView::_PageAt(BPoint where) const
{
	for (int32 i = 0; i < (int32)fSlots.size(); i++) {
		if (fSlots[i].frame.Contains(where))
			return i;
	}
	return -1;
}


void
PageView::MouseDown(BPoint where)
{
	MakeFocus(true);
	uint32 buttons = 0;
	if (Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", (int32*)&buttons);
	if ((buttons & B_PRIMARY_MOUSE_BUTTON) == 0)
		return;

	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
	fTracking = true;
	if (fTool == kToolHand) {
		fTrackStart = ConvertToScreen(where);
		fScrollStart = Bounds().LeftTop();
	} else {
		if (fTool == kToolStraighten && _PageAt(where) < 0) {
			fTracking = false;
			return;
		}
		fTrackStart = fTrackNow = where;
		if (fTool == kToolSelectText)
			ClearSelection();
	}
}


void
PageView::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	if (!fTracking)
		return;
	if (fTool == kToolHand) {
		BPoint delta = ConvertToScreen(where) - fTrackStart;
		ScrollTo(fScrollStart - delta);
		return;
	}
	BRect old(std::min(fTrackStart.x, fTrackNow.x),
		std::min(fTrackStart.y, fTrackNow.y),
		std::max(fTrackStart.x, fTrackNow.x),
		std::max(fTrackStart.y, fTrackNow.y));
	fTrackNow = where;
	BRect now(std::min(fTrackStart.x, fTrackNow.x),
		std::min(fTrackStart.y, fTrackNow.y),
		std::max(fTrackStart.x, fTrackNow.x),
		std::max(fTrackStart.y, fTrackNow.y));
	Invalidate((old | now).InsetByCopy(-3, -3));
	if (fTool == kToolStraighten) {
		float dx = fTrackNow.x - fTrackStart.x;
		float dy = fTrackNow.y - fTrackStart.y;
		if (fabsf(dx) > 3) {
			BMessage message(kMsgStatusText);
			BString text;
			text.SetToFormat("%.1f°", atan2f(dy, dx) * 180 / M_PI);
			message.AddString("text", text);
			fTarget.SendMessage(&message);
		}
	}
}


void
PageView::MouseUp(BPoint where)
{
	if (!fTracking)
		return;
	fTracking = false;
	if (fTool == kToolSelectText) {
		BRect rect(std::min(fTrackStart.x, where.x),
			std::min(fTrackStart.y, where.y), std::max(fTrackStart.x, where.x),
			std::max(fTrackStart.y, where.y));
		_SelectInRect(rect);
		Invalidate();
	} else if (fTool == kToolStraighten) {
		Invalidate();
		int32 page = _PageAt(fTrackStart);
		float dx = where.x - fTrackStart.x;
		float dy = where.y - fTrackStart.y;
		if (page < 0 || fabsf(dx) < 10)
			return;
		// the line the user drew should become level: turn it back
		float angle = -atan2f(dy, dx) * 180 / M_PI;
		if (fabsf(angle) > 45)
			return;
		BMessage message(kMsgStraightenAngle);
		message.AddInt32("page", page);
		message.AddFloat("angle", angle);
		fTarget.SendMessage(&message);
	}
}


void
PageView::KeyDown(const char* bytes, int32 numBytes)
{
	BRect bounds = Bounds();
	BPoint where = bounds.LeftTop();
	switch (bytes[0]) {
		case B_UP_ARROW:
			where.y -= 40;
			break;
		case B_DOWN_ARROW:
			where.y += 40;
			break;
		case B_LEFT_ARROW:
			where.x -= 40;
			break;
		case B_RIGHT_ARROW:
			where.x += 40;
			break;
		case B_PAGE_UP:
			where.y -= bounds.Height() - 40;
			break;
		case B_PAGE_DOWN:
		case B_SPACE:
			where.y += bounds.Height() - 40;
			break;
		case B_HOME:
			where.y = 0;
			break;
		case B_END:
			where.y = fDocumentHeight;
			break;
		case B_ESCAPE:
			ClearSelection();
			return;
		default:
			BView::KeyDown(bytes, numBytes);
			return;
	}
	ScrollTo(where);
}


void
PageView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgPageRendered:
		{
			BBitmap* bitmap = NULL;
			if (message->FindPointer("bitmap", (void**)&bitmap) != B_OK)
				break;
			int32 page = message->GetInt32("page", -1);
			float scale = message->GetFloat("scale", 0);
			int32 rotation = message->GetInt32("rotation", 0);
			if (page < 0 || page >= (int32)fSlots.size()
				|| rotation != fRotation || scale != fScale) {
				// an older render is still better than nothing while the
				// new one comes
				auto it = fCache.find(page);
				if (page < 0 || page >= (int32)fSlots.size()
					|| rotation != fRotation
					|| (it != fCache.end() && it->second.bitmap != NULL)) {
					delete bitmap;
					break;
				}
			}
			CacheEntry& entry = fCache[page];
			delete entry.bitmap;
			entry.bitmap = bitmap;
			entry.scale = scale;
			entry.rotation = rotation;
			entry.revision = (uint64)message->GetInt64("revision", 0);
			entry.clip = message->GetRect("clip", BRect());
			Invalidate(fSlots[page].frame);
			break;
		}
		case B_MOUSE_WHEEL_CHANGED:
		{
			if ((modifiers() & B_COMMAND_KEY) != 0) {
				float delta = message->GetFloat("be:wheel_delta_y", 0);
				if (delta < 0)
					ZoomIn();
				else if (delta > 0)
					ZoomOut();
				break;
			}
			BView::MessageReceived(message);
			break;
		}
		case B_COPY:
			if (HasSelection()) {
				BString text = SelectedText();
				if (be_clipboard->Lock()) {
					be_clipboard->Clear();
					BMessage* clip = be_clipboard->Data();
					clip->AddData("text/plain", B_MIME_TYPE, text.String(),
						text.Length());
					be_clipboard->Commit();
					be_clipboard->Unlock();
				}
			}
			break;
		case B_SELECT_ALL:
			SelectAllOnPage();
			break;
		default:
			BView::MessageReceived(message);
	}
}


void
PageView::_SetScale(float scale, int32 mode)
{
	fZoomMode = mode;
	scale = std::max(0.02f, std::min(scale, 16 * _ScreenScale()));
	if (scale != fScale) {
		fScale = scale;
		fGeneration++;
		fRenderer->SetGeneration(kRenderPage, fGeneration);
	}
	fZoom = fScale / _ScreenScale();
	_Layout(true);
	Invalidate();
	_Notify(kMsgZoomChanged);
}


void
PageView::SetZoom(int32 mode, float zoom)
{
	if (mode == kZoomCustom)
		_SetScale(zoom * _ScreenScale(), kZoomCustom);
	else {
		fZoomMode = mode;
		_SetScale(mode == kZoomActualSize ? _ScreenScale() : _FitScale(mode),
			mode);
	}
}


void
PageView::ZoomIn()
{
	for (int32 i = 0; i < kZoomStepCount; i++) {
		if (kZoomSteps[i] > fZoom * 1.01f) {
			SetZoom(kZoomCustom, kZoomSteps[i]);
			return;
		}
	}
}


void
PageView::ZoomOut()
{
	for (int32 i = kZoomStepCount - 1; i >= 0; i--) {
		if (kZoomSteps[i] < fZoom * 0.99f) {
			SetZoom(kZoomCustom, kZoomSteps[i]);
			return;
		}
	}
}


void
PageView::RotateView(int32 delta)
{
	fRotation = ((fRotation + delta) % 360 + 360) % 360;
	fGeneration++;
	fRenderer->SetGeneration(kRenderPage, fGeneration);
	_Layout(true);
	Invalidate();
	_Notify(kMsgZoomChanged);
}


void
PageView::GoToPage(int32 page)
{
	if (fSlots.empty())
		return;
	page = std::max((int32)0, std::min(page, (int32)fSlots.size() - 1));
	ScrollTo(BPoint(Bounds().left, fSlots[page].frame.top - kGap));
	if (fCurrentPage != page) {
		// a short last page can't scroll to the top; it is current anyway
		fCurrentPage = page;
		_Notify(kMsgPageChanged);
	}
}


void
PageView::SetTool(int32 tool)
{
	fTool = tool;
	if (tool == kToolSelectText || tool == kToolStraighten) {
		BCursor cursor(tool == kToolSelectText ? B_CURSOR_ID_I_BEAM
			: B_CURSOR_ID_CROSS_HAIR);
		SetViewCursor(&cursor);
	} else {
		BCursor cursor(B_CURSOR_ID_GRAB);
		SetViewCursor(&cursor);
	}
}


void
PageView::DocumentChanged(bool pagesMoved)
{
	fTexts.clear();
	fSelection.clear();
	if (pagesMoved) {
		for (auto& entry : fCache)
			delete entry.second.bitmap;
		fCache.clear();
	}
	if (fCurrentPage >= fDocument->PageCount())
		fCurrentPage = std::max(0, fDocument->PageCount() - 1);
	_Layout(true);
	Invalidate();
	_Notify(kMsgPageChanged);
}


void
PageView::SetHighlights(const std::vector<pp::SearchHit>& hits, int32 current)
{
	fHits = hits;
	fCurrentHit = current;
	Invalidate();
}


void
PageView::ScrollToHit(int32 index)
{
	if (index < 0 || index >= (int32)fHits.size())
		return;
	fCurrentHit = index;
	const pp::SearchHit& hit = fHits[index];
	if (hit.page < 0 || hit.page >= (int32)fSlots.size()) {
		Invalidate();
		return;
	}
	BRect box = hit.boxes.empty() ? fSlots[hit.page].frame
		: _ToView(hit.page, hit.boxes[0]);
	BRect bounds = Bounds();
	if (!bounds.InsetByCopy(20, 20).Contains(box)) {
		ScrollTo(BPoint(std::max(0.0f, box.left - bounds.Width() / 2),
			box.top - bounds.Height() / 3));
	}
	Invalidate();
}


const pp::PageText*
PageView::_Text(int32 page)
{
	uint64 revision = fDocument->PageRevision(page);
	auto it = fTexts.find(page);
	if (it != fTexts.end() && it->second.first == revision)
		return &it->second.second;
	pp::PageText text;
	fDocument->GetPageText(page, &text);
	fTexts[page] = std::make_pair(revision, text);
	return &fTexts[page].second;
}


static bool
Intersects(const pp::RectF& a, const pp::RectF& b)
{
	return a.left <= b.right && b.left <= a.right && a.top <= b.bottom
		&& b.top <= a.bottom;
}


void
PageView::_SelectInRect(BRect rect)
{
	fSelection.clear();
	for (int32 page = 0; page < (int32)fSlots.size(); page++) {
		BRect part = rect & fSlots[page].frame;
		if (!part.IsValid())
			continue;
		pp::RectF area = _ToPage(page, part);
		const pp::PageText* text = _Text(page);
		for (const pp::TextLine& line : text->lines) {
			size_t before = fSelection.size();
			for (const pp::TextWord& word : line.words) {
				if (Intersects(word.box, area)) {
					fSelection.push_back(SelectedWord{page, word.box,
						word.text.c_str(), false});
				}
			}
			if (fSelection.size() > before)
				fSelection.back().lineEnd = true;
		}
	}
	_Notify(kMsgSelectionChanged);
}


void
PageView::SelectAllOnPage()
{
	if (fSlots.empty())
		return;
	_SelectInRect(fSlots[fCurrentPage].frame);
	Invalidate();
}


void
PageView::ClearSelection()
{
	if (fSelection.empty())
		return;
	fSelection.clear();
	Invalidate();
	_Notify(kMsgSelectionChanged);
}


BString
PageView::SelectedText() const
{
	BString text;
	for (size_t i = 0; i < fSelection.size(); i++) {
		text << fSelection[i].text;
		if (i + 1 == fSelection.size())
			break;
		if (fSelection[i].lineEnd || fSelection[i + 1].page
				!= fSelection[i].page)
			text << "\n";
		else
			text << " ";
	}
	return text;
}


void
PageView::SetStraightenPreview(int32 page, float angle)
{
	int32 old = fPreviewPage;
	fPreviewPage = std::isnan(angle) ? -1 : page;
	fPreviewAngle = std::isnan(angle) ? 0 : angle;
	if (old >= 0 && old < (int32)fSlots.size())
		Invalidate(fSlots[old].frame.InsetByCopy(-4, -4));
	if (fPreviewPage >= 0 && fPreviewPage < (int32)fSlots.size())
		Invalidate(fSlots[fPreviewPage].frame.InsetByCopy(-4, -4));
}
