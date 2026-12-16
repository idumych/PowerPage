/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The editing canvas. Scrolling, zoom, the PDF render cache, find
// highlights, text selection and the straighten tool come from PageView;
// the journal tools are new.
//
// Clean-room: the tools behave as Xournal++'s user guide describes and as
// Xournal++ 1.3.8 does when run as a black box; no Xournal++ code was read.

#include "JournalView.h"

#include <AffineTransform.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Clipboard.h>
#include <Cursor.h>
#include <Message.h>
#include <ScrollBar.h>
#include <TextView.h>
#include <Window.h>

#include <algorithm>
#include <cmath>
#include <string.h>

#include "CanvasClipboard.h"
#include "CanvasGeometry.h"
#include "JournalDrawing.h"
#include "Renderer.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "JournalView"


// The Renderer's reply (Constants.h's kMsgPageRendered; Constants.h itself
// can't be included next to this contract's tool and zoom enums).
static const uint32 kMsgRendered = 'PgRn';
static const uint32 kMsgEndTextEdit = 'JnTE';	// "editor" pointer
static const uint32 kMsgTextEdited = 'JnTX';

static const char* kElementsMimeType
	= "application/x-vnd.idumych-PowerPage-elements";

static const float kGap = 12;
// Pages larger than this many pixels are rendered only where visible.
static const float kMaxWholePagePixels = 6000000;
static const float kTile = 256;
static const float kZoomSteps[] = {0.1f, 0.25f, 0.333f, 0.5f, 0.667f, 0.75f,
	1.0f, 1.25f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f, 16.0f};
static const int32 kZoomStepCount = sizeof(kZoomSteps) / sizeof(kZoomSteps[0]);
// 100 % shows a page at about its printed size on a 96 dpi screen
static const float kScreenScale = 96.0f / 72.0f;

static const float kHandleSize = 7;			// pixels
static const float kPickRadius = 5;			// pixels
static const float kArrowStep = 2.835f;		// 1 mm; Shift: 1 cm
static const float kEraserRadius = 5;		// the right button's, points


static pp::RectF
PointsBounds(const std::vector<pp::PointF>& points)
{
	pp::RectF bounds;
	if (points.empty())
		return bounds;
	bounds.left = bounds.right = points[0].x;
	bounds.top = bounds.bottom = points[0].y;
	for (const pp::PointF& point : points) {
		bounds.left = std::min(bounds.left, point.x);
		bounds.right = std::max(bounds.right, point.x);
		bounds.top = std::min(bounds.top, point.y);
		bounds.bottom = std::max(bounds.bottom, point.y);
	}
	return bounds;
}


static pp::RectF
Union(const pp::RectF& a, const pp::RectF& b)
{
	return pp::RectF{std::min(a.left, b.left), std::min(a.top, b.top),
		std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
}


static bool
Contains(const pp::RectF& rect, pp::PointF point, float slop = 0)
{
	return point.x >= rect.left - slop && point.x <= rect.right + slop
		&& point.y >= rect.top - slop && point.y <= rect.bottom + slop;
}


static bool
Intersects(const pp::RectF& a, const pp::RectF& b)
{
	return a.left <= b.right && b.left <= a.right && a.top <= b.bottom
		&& b.top <= a.bottom;
}


// #pragma mark - TextEditor


// The text tool types into this, placed over the text on the page; the
// canvas turns it back into a TextElement when editing ends.
class TextEditor : public BTextView {
public:
	TextEditor(BRect frame, const BFont& font, rgb_color color)
		:
		BTextView(frame, "text editor", frame.OffsetToCopy(B_ORIGIN),
			B_FOLLOW_NONE, B_WILL_DRAW | B_FRAME_EVENTS),
		fLastFrame(frame)
	{
		SetStylable(false);
		SetWordWrap(false);
		SetInsets(0, 0, 0, 0);
		SetFontAndColor(&font, B_FONT_ALL, &color);
		fFont = font;
		SetViewColor(255, 255, 255);
		SetLowColor(255, 255, 255);
		_Fit();
	}

	void SetTextFont(const BFont& font, rgb_color color)
	{
		SetFontAndColor(&font, B_FONT_ALL, &color);
		fFont = font;
		_Fit();
	}

	virtual void InsertText(const char* text, int32 length, int32 offset,
		const text_run_array* runs)
	{
		BTextView::InsertText(text, length, offset, runs);
		_Fit();
		_Edited();
	}

	virtual void DeleteText(int32 fromOffset, int32 toOffset)
	{
		BTextView::DeleteText(fromOffset, toOffset);
		_Fit();
		_Edited();
	}

	virtual void KeyDown(const char* bytes, int32 numBytes)
	{
		if (bytes[0] == B_ESCAPE) {
			BMessage message(kMsgEndTextEdit);
			message.AddPointer("editor", this);
			Looper()->PostMessage(&message, Parent());
			return;
		}
		BTextView::KeyDown(bytes, numBytes);
	}

	virtual void FrameResized(float width, float height)
	{
		BTextView::FrameResized(width, height);
		// the canvas draws a frame round the editor
		if (Parent() != NULL)
			Parent()->Invalidate((fLastFrame | Frame()).InsetByCopy(-4, -4));
		fLastFrame = Frame();
	}

private:
	// Sizes the box to its text before BTextView lays it out and scrolls to
	// the caret, so nothing scrolls out of sight. MakeResizable() only
	// resizes a container view and never the height, so it isn't used.
	void _Fit()
	{
		font_height height;
		fFont.GetHeight(&height);
		// as BTextView spaces its lines
		float lineHeight = ceilf(height.ascent + height.descent) + 1;
		float width = 0;
		int32 lines = 1;
		const char* line = Text();
		while (true) {
			const char* end = strchr(line, '\n');
			int32 length = end != NULL ? end - line : strlen(line);
			width = std::max(width, fFont.StringWidth(line, length));
			if (end == NULL)
				break;
			line = end + 1;
			lines++;
		}
		// room for the caret after the last character
		width = std::max(ceilf(width) + 2, fFont.Size());
		ResizeTo(width, lines * lineHeight);
		ScrollTo(B_ORIGIN);
	}

	void _Edited()
	{
		if (Parent() == NULL)
			return;
		BMessage message(kMsgTextEdited);
		message.AddPointer("editor", this);
		Looper()->PostMessage(&message, Parent());
	}

	BRect fLastFrame;
	BFont fFont;
};


// #pragma mark - JournalView


JournalView::JournalView(pp::Journal* journal, Renderer* renderer)
	:
	BView("journal view", B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE
		| B_FULL_UPDATE_ON_RESIZE),
	fJournal(journal),
	fRenderer(renderer),
	fLayer(0),
	fDocumentWidth(0),
	fDocumentHeight(0),
	fScale(1),
	fZoom(1),
	fZoomMode(kZoomFitWidth),
	fGeneration(1),
	fCurrentPage(0),
	fAction(kActionNone),
	fActionPage(-1),
	fLastPressure(-1),
	fHandle(pp::kHandleNone),
	fEdited(false),
	fEditPage(-1),
	fSelectionPage(-1),
	fSelectionLayer(0),
	fTextEditor(NULL),
	fTextPage(-1),
	fTextLayer(0),
	fTextIndex(-1),
	fTextChanged(false),
	fCurrentHit(-1),
	fPreviewPage(-1),
	fPreviewAngle(0)
{
	SetViewColor(B_TRANSPARENT_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR, B_DARKEN_2_TINT);
}


JournalView::~JournalView()
{
	for (auto& entry : fCache)
		delete entry.second.bitmap;
}


void
JournalView::SetTarget(BMessenger target)
{
	fTarget = target;
}


void
JournalView::AttachedToWindow()
{
	BView::AttachedToWindow();
	_Layout(false);
	_UpdateCursor();
}


void
JournalView::FrameResized(float width, float height)
{
	// fitting zoom modes rescale the pages under the editor
	_EndTextEdit();
	float zoom = fZoom;
	_Layout(true);
	Invalidate();
	// fit page and fit width follow the window's size
	if (fZoom != zoom)
		_Notify(kMsgCanvasZoomChanged);
}


void
JournalView::WindowActivated(bool active)
{
	BView::WindowActivated(active);
	// on Renku the editor's text vanishes while the window is inactive (a
	// panel or dialog in front): the canvas draws it meanwhile, see _DrawPage()
	if (fTextEditor == NULL || active != fTextEditor->IsHidden(fTextEditor))
		return;
	if (active)
		fTextEditor->Show();
	else {
		fText.text = fTextEditor->Text();
		fTextEditor->Hide();
	}
	Invalidate(fTextEditor->Frame().InsetByCopy(-4, -4));
}


// #pragma mark - Tools


void
JournalView::SetToolSettings(const ToolSettings& settings)
{
	int32 oldTool = fSettings.tool;
	fSettings = settings;
	if (settings.tool != oldTool) {
		_EndTextEdit();
		bool selecting = settings.tool == kToolSelectRect
			|| settings.tool == kToolSelectLasso
			|| settings.tool == kToolSelectObject
			|| settings.tool == kToolImage;
		if (!selecting)
			_ClearSelection();
		if (settings.tool != kToolSelectText)
			_ClearTextSelection();
	} else if (fTextEditor != NULL) {
		// the font or colour chosen while typing applies to that text
		fText.font = settings.font.String();
		fText.size = settings.fontSize;
		fText.color = settings.color;
		BRect old = fTextEditor->Frame();
		fTextEditor->SetTextFont(TextFont(fText, fScale),
			ColorFromARGB(fText.color));
		_TextEdited();
		// the canvas draws it while the font dialog is in front
		Invalidate((old | fTextEditor->Frame()).InsetByCopy(-4, -4));
	}
	_UpdateCursor();
}


const ToolSettings&
JournalView::GetToolSettings() const
{
	return fSettings;
}


void
JournalView::SetCurrentLayer(int32 layer)
{
	_EndTextEdit();
	fLayer = std::max((int32)0, layer);
	if (!fSelection.empty() && _Layer(fSelectionPage) != fSelectionLayer)
		_ClearSelection();
}


int32
JournalView::CurrentLayer() const
{
	return fLayer;
}


void
JournalView::SetPlacementImage(const std::string& png)
{
	fPlacementImage = png;
}


void
JournalView::_UpdateCursor()
{
	BCursorID id = B_CURSOR_ID_SYSTEM_DEFAULT;
	switch (fSettings.tool) {
		case kToolPen:
		case kToolHighlighter:
		case kToolEraser:
		case kToolImage:
		case kToolStraighten:
			id = B_CURSOR_ID_CROSS_HAIR;
			break;
		case kToolText:
		case kToolSelectText:
			id = B_CURSOR_ID_I_BEAM;
			break;
		case kToolHand:
			id = B_CURSOR_ID_GRAB;
			break;
		case kToolVerticalSpace:
			id = B_CURSOR_ID_RESIZE_NORTH_SOUTH;
			break;
	}
	BCursor cursor(id);
	SetViewCursor(&cursor);
}


int32
JournalView::_Layer(int32 page) const
{
	const std::vector<pp::Layer>& layers = fJournal->Pages()[page].layers;
	return std::max((int32)0, std::min(fLayer, (int32)layers.size() - 1));
}


// #pragma mark - Navigation and zoom


int32
JournalView::CurrentPage() const
{
	return fCurrentPage;
}


float
JournalView::Zoom() const
{
	return fZoom;
}


int32
JournalView::ZoomMode() const
{
	return fZoomMode;
}


float
JournalView::_FitScale(int32 mode) const
{
	float viewWidth = Bounds().Width() + 1 - 2 * kGap;
	float viewHeight = Bounds().Height() + 1 - 2 * kGap;
	const std::vector<pp::JournalPage>& pages = fJournal->Pages();
	float maxWidth = 1;
	for (const pp::JournalPage& page : pages)
		maxWidth = std::max(maxWidth, page.size.width);
	float scale = viewWidth / maxWidth;
	if (mode == kZoomFitPage && !pages.empty()) {
		const pp::SizeF& size = pages[std::min((size_t)fCurrentPage,
			pages.size() - 1)].size;
		scale = std::min(viewWidth / std::max(size.width, 1.0f),
			viewHeight / std::max(size.height, 1.0f));
	}
	return std::max(0.02f, scale);
}


void
JournalView::_Layout(bool keepPosition)
{
	int32 anchor = fCurrentPage;
	float fraction = 0;
	if (keepPosition && anchor < (int32)fFrames.size()) {
		BRect frame = fFrames[anchor];
		fraction = (Bounds().top - frame.top) / std::max(1.0f, frame.Height());
	}

	const std::vector<pp::JournalPage>& pages = fJournal->Pages();
	if (fZoomMode != kZoomCustom) {
		float scale = _FitScale(fZoomMode);
		if (scale != fScale) {
			fScale = scale;
			fGeneration++;
			if (fRenderer != NULL)
				fRenderer->SetGeneration(kRenderPage, fGeneration);
		}
		fZoom = fScale / kScreenScale;
	}

	float maxWidth = 0;
	for (const pp::JournalPage& page : pages)
		maxWidth = std::max(maxWidth, ceilf(page.size.width * fScale));
	fDocumentWidth = std::max(maxWidth + 2 * kGap, Bounds().Width() + 1);
	fFrames.resize(pages.size());
	float y = kGap;
	for (size_t i = 0; i < pages.size(); i++) {
		float width = ceilf(pages[i].size.width * fScale);
		float height = ceilf(pages[i].size.height * fScale);
		float x = floorf((fDocumentWidth - width) / 2);
		fFrames[i].Set(x, y, x + width - 1, y + height - 1);
		y += height + kGap;
	}
	fDocumentHeight = y;

	_UpdateScrollBars();
	if (keepPosition && anchor < (int32)fFrames.size()) {
		BRect frame = fFrames[anchor];
		float left = Bounds().left;
		if (fDocumentWidth <= Bounds().Width() + 1)
			left = 0;
		ScrollTo(BPoint(left, frame.top + fraction * frame.Height()));
	} else
		_RequestVisible();
}


void
JournalView::_UpdateScrollBars()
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
JournalView::ScrollTo(BPoint where)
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
JournalView::_UpdateCurrentPage()
{
	if (fFrames.empty())
		return;
	BRect bounds = Bounds();
	float probe = bounds.top + (bounds.Height() + 1) / 3;
	int32 page = fCurrentPage;
	for (int32 i = 0; i < (int32)fFrames.size(); i++) {
		if (fFrames[i].bottom + kGap >= probe) {
			page = i;
			break;
		}
	}
	// at the very end, the last page is current even if short
	if (bounds.bottom >= fDocumentHeight - 2)
		page = fFrames.size() - 1;
	if (page != fCurrentPage) {
		fCurrentPage = page;
		_Notify(kMsgCurrentPageChanged);
	}
}


void
JournalView::GoToPage(int32 page)
{
	if (fFrames.empty())
		return;
	page = std::max((int32)0, std::min(page, (int32)fFrames.size() - 1));
	ScrollTo(BPoint(Bounds().left, fFrames[page].top - kGap));
	if (fCurrentPage != page) {
		// a short last page can't scroll to the top; it is current anyway
		fCurrentPage = page;
		_Notify(kMsgCurrentPageChanged);
	}
}


void
JournalView::_SetScale(float scale, int32 mode)
{
	// the editor is placed and sized for the old scale
	_EndTextEdit();
	fZoomMode = mode;
	scale = std::max(0.02f, std::min(scale, 16 * kScreenScale));
	if (scale != fScale) {
		fScale = scale;
		fGeneration++;
		if (fRenderer != NULL)
			fRenderer->SetGeneration(kRenderPage, fGeneration);
	}
	fZoom = fScale / kScreenScale;
	_Layout(true);
	Invalidate();
	_Notify(kMsgCanvasZoomChanged);
}


void
JournalView::SetZoom(int32 mode, float zoom)
{
	if (mode == kZoomCustom)
		_SetScale(zoom * kScreenScale, kZoomCustom);
	else {
		fZoomMode = mode;
		_SetScale(_FitScale(mode), mode);
	}
}


void
JournalView::ZoomIn()
{
	for (int32 i = 0; i < kZoomStepCount; i++) {
		if (kZoomSteps[i] > fZoom * 1.01f) {
			SetZoom(kZoomCustom, kZoomSteps[i]);
			return;
		}
	}
}


void
JournalView::ZoomOut()
{
	for (int32 i = kZoomStepCount - 1; i >= 0; i--) {
		if (kZoomSteps[i] < fZoom * 0.99f) {
			SetZoom(kZoomCustom, kZoomSteps[i]);
			return;
		}
	}
}


// #pragma mark - PDF renders


int32
JournalView::_PdfPage(int32 page) const
{
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (page < 0 || page >= (int32)fJournal->Pages().size() || pdf == NULL)
		return -1;
	const pp::Background& background = fJournal->Pages()[page].background;
	if (background.kind != pp::kBackgroundPdf || background.pdfPage < 0
		|| background.pdfPage >= pdf->PageCount())
		return -1;
	return background.pdfPage;
}


void
JournalView::_RequestVisible()
{
	if (fFrames.empty() || Window() == NULL || fRenderer == NULL)
		return;
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	BRect bounds = Bounds();
	BRect wanted = bounds.InsetByCopy(0, -bounds.Height() * 0.5f);
	for (int32 page = 0; page < (int32)fFrames.size(); page++) {
		const BRect& frame = fFrames[page];
		int32 pdfPage = _PdfPage(page);
		if (pdfPage < 0 || !frame.Intersects(wanted))
			continue;

		RenderRequest request;
		request.page = pdfPage;
		request.kind = kRenderPage;
		request.scale = fScale;
		request.revision = pdf->PageRevision(pdfPage);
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

		auto it = fCache.find(pdfPage);
		if (it != fCache.end()) {
			const CacheEntry& entry = it->second;
			bool same = entry.scale == fScale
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
JournalView::_Evict()
{
	BRect bounds = Bounds();
	int32 first = (int32)fFrames.size();
	int32 last = -1;
	for (int32 i = 0; i < (int32)fFrames.size(); i++) {
		if (fFrames[i].Intersects(bounds)) {
			first = std::min(first, i);
			last = std::max(last, i);
		}
	}
	// keep the renders of the PDF pages of the pages near the visible ones
	std::map<int32, bool> keep;
	for (int32 i = std::max((int32)0, first - 4);
			i <= std::min(last + 4, (int32)fFrames.size() - 1); i++)
		keep[_PdfPage(i)] = true;
	for (auto it = fCache.begin(); it != fCache.end();) {
		if (keep.find(it->first) == keep.end()) {
			delete it->second.bitmap;
			it = fCache.erase(it);
		} else
			it++;
	}
}


void
JournalView::_PageRendered(BMessage* message)
{
	BBitmap* bitmap = NULL;
	if (message->FindPointer("bitmap", (void**)&bitmap) != B_OK)
		return;
	int32 pdfPage = message->GetInt32("page", -1);
	float scale = message->GetFloat("scale", 0);
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	if (pdf == NULL || pdfPage < 0 || pdfPage >= pdf->PageCount()) {
		delete bitmap;
		return;
	}
	auto it = fCache.find(pdfPage);
	// an older render is still better than nothing while the new one comes
	if (scale != fScale && it != fCache.end() && it->second.bitmap != NULL) {
		delete bitmap;
		return;
	}
	CacheEntry& entry = fCache[pdfPage];
	delete entry.bitmap;
	entry.bitmap = bitmap;
	entry.scale = scale;
	entry.revision = (uint64)message->GetInt64("revision", 0);
	entry.clip = message->GetRect("clip", BRect());
	for (int32 page = 0; page < (int32)fFrames.size(); page++) {
		if (_PdfPage(page) == pdfPage)
			Invalidate(fFrames[page]);
	}
}


// #pragma mark - Coordinates


int32
JournalView::_PageAt(BPoint where) const
{
	for (int32 i = 0; i < (int32)fFrames.size(); i++) {
		if (fFrames[i].Contains(where))
			return i;
	}
	return -1;
}


BPoint
JournalView::_ToView(int32 page, pp::PointF point) const
{
	return BPoint(fFrames[page].left + point.x * fScale,
		fFrames[page].top + point.y * fScale);
}


BRect
JournalView::_ToView(int32 page, const pp::RectF& rect) const
{
	BPoint a = _ToView(page, pp::PointF{rect.left, rect.top});
	BPoint b = _ToView(page, pp::PointF{rect.right, rect.bottom});
	return BRect(a, b);
}


pp::PointF
JournalView::_ToPage(int32 page, BPoint where) const
{
	return pp::PointF{(where.x - fFrames[page].left) / fScale,
		(where.y - fFrames[page].top) / fScale};
}


void
JournalView::_InvalidatePage(int32 page, const pp::RectF& rect, float extra)
{
	if (page < 0 || page >= (int32)fFrames.size())
		return;
	float inset = extra * fScale + 2;
	Invalidate(_ToView(page, rect).InsetByCopy(-inset, -inset));
}


// #pragma mark - Drawing


void
JournalView::Draw(BRect updateRect)
{
	SetHighColor(LowColor());
	FillRect(updateRect);
	for (int32 page = 0; page < (int32)fFrames.size(); page++) {
		BRect frame = fFrames[page].InsetByCopy(-2, -2);
		frame.right += 3;
		frame.bottom += 3;
		if (frame.Intersects(updateRect))
			_DrawPage(page, updateRect);
	}
	_DrawSelection(updateRect);

	rgb_color navigation = ui_color(B_NAVIGATION_BASE_COLOR);
	if (fAction == kActionSelectText || fAction == kActionSelectRect) {
		BRect rect(std::min(fStart.x, fNow.x), std::min(fStart.y, fNow.y),
			std::max(fStart.x, fNow.x), std::max(fStart.y, fNow.y));
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(navigation);
		StrokeRect(rect);
		rgb_color fill = navigation;
		fill.alpha = 40;
		SetHighColor(fill);
		FillRect(rect.InsetByCopy(1, 1));
		SetDrawingMode(B_OP_COPY);
	} else if (fAction == kActionSelectLasso && fLasso.size() > 1) {
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(navigation);
		BPoint previous = _ToView(fActionPage, fLasso[0]);
		for (size_t i = 1; i <= fLasso.size(); i++) {
			BPoint point = _ToView(fActionPage, fLasso[i % fLasso.size()]);
			StrokeLine(previous, point);
			previous = point;
		}
		SetDrawingMode(B_OP_COPY);
	} else if (fAction == kActionStraighten) {
		SetPenSize(2);
		SetHighColor(220, 60, 40);
		StrokeLine(fStart, fNow);
		SetPenSize(1);
	}

	if (fTextEditor != NULL) {
		SetHighColor(navigation);
		StrokeRect(fTextEditor->Frame().InsetByCopy(-2, -2));
	}
}


void
JournalView::_DrawPage(int32 page, BRect updateRect)
{
	BRect frame = fFrames[page];
	const pp::JournalPage& journalPage = fJournal->Pages()[page];
	BPoint origin = frame.LeftTop();

	// shadow and border
	SetHighColor(tint_color(LowColor(), B_DARKEN_2_TINT));
	FillRect(frame.OffsetByCopy(3, 3));
	SetHighColor(tint_color(LowColor(), B_DARKEN_4_TINT));
	StrokeRect(frame.InsetByCopy(-1, -1));

	DrawPaperBackground(this, journalPage, fScale, origin, updateRect);

	int32 pdfPage = _PdfPage(page);
	bool preview = page == fPreviewPage && fPreviewAngle != 0
		&& !std::isnan(fPreviewAngle);
	auto it = fCache.find(pdfPage);
	if (pdfPage >= 0 && it != fCache.end() && it->second.bitmap != NULL) {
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
			ClipToRect(frame & updateRect);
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

	// find hits and selected text, under the ink
	SetDrawingMode(B_OP_ALPHA);
	if (pdfPage >= 0) {
		for (int32 i = 0; i < (int32)fHits.size(); i++) {
			if (fHits[i].page != pdfPage)
				continue;
			if (i == fCurrentHit)
				SetHighColor(255, 120, 0, 120);
			else
				SetHighColor(255, 220, 0, 100);
			for (const pp::RectF& box : fHits[i].boxes)
				FillRect(_ToView(page, box).InsetByCopy(-1, -1));
		}
	}
	rgb_color selection = ui_color(B_NAVIGATION_BASE_COLOR);
	selection.alpha = 80;
	SetHighColor(selection);
	for (const SelectedWord& word : fTextSelection) {
		if (word.page == page)
			FillRect(_ToView(page, word.box).InsetByCopy(-1, -1));
	}
	SetDrawingMode(B_OP_COPY);

	DrawPageElements(this, journalPage, fScale, origin, updateRect);
	if (fTextEditor != NULL && fTextPage == page
		&& fTextEditor->IsHidden(fTextEditor))
		DrawElement(this, fText, fScale, origin);

	if (fAction == kActionDraw && fActionPage == page) {
		PushState();
		ClipToRect(frame & updateRect);
		DrawElement(this, fStroke, fScale, origin);
		PopState();
	} else if (fAction == kActionVerticalSpace && fActionPage == page) {
		float top = _ToView(page, fLastPoint).y;
		BRect band(frame.left, std::min(top, fNow.y), frame.right,
			std::max(top, fNow.y));
		rgb_color color = ui_color(B_NAVIGATION_BASE_COLOR);
		color.alpha = 40;
		SetDrawingMode(B_OP_ALPHA);
		SetHighColor(color);
		FillRect(band & frame);
		color.alpha = 255;
		SetHighColor(color);
		StrokeLine(BPoint(frame.left, fNow.y), BPoint(frame.right, fNow.y));
		SetDrawingMode(B_OP_COPY);
	}
}


void
JournalView::_DrawSelection(BRect updateRect)
{
	if (fSelection.empty() || fSelectionPage >= (int32)fFrames.size())
		return;
	BRect box = _ToView(fSelectionPage, fSelectionBox).InsetByCopy(-2, -2);
	if (!box.InsetByCopy(-kHandleSize, -kHandleSize).Intersects(updateRect))
		return;
	// marching-ants stripes in the navigation colour over white
	static const pattern kStripes = {{0xf0, 0xe1, 0xc3, 0x87, 0x0f, 0x1e,
		0x3c, 0x78}};
	PushState();
	SetHighColor(ui_color(B_NAVIGATION_BASE_COLOR));
	SetLowColor(255, 255, 255);
	StrokeRect(box, kStripes);
	pp::RectF handles{box.left, box.top, box.right, box.bottom};
	float half = floorf(kHandleSize / 2);
	for (int handle = pp::kHandleTopLeft; handle <= pp::kHandleLeft;
			handle++) {
		pp::PointF center = pp::HandlePosition(handles, handle);
		BRect square(floorf(center.x) - half, floorf(center.y) - half,
			floorf(center.x) + half, floorf(center.y) + half);
		SetHighColor(255, 255, 255);
		FillRect(square);
		SetHighColor(ui_color(B_NAVIGATION_BASE_COLOR));
		StrokeRect(square);
	}
	PopState();
}


// #pragma mark - Mouse


void
JournalView::MouseDown(BPoint where)
{
	if (fAction != kActionNone)
		return;
	BMessage* current = Window()->CurrentMessage();
	int32 buttons = B_PRIMARY_MOUSE_BUTTON;
	bool stylusEraser = false;
	if (current != NULL) {
		current->FindInt32("buttons", &buttons);
		stylusEraser = current->GetInt32("be:tablet_eraser", 0) != 0;
	}

	if (fTextEditor != NULL) {
		// a click in the editor goes to the editor, so this one is outside
		_EndTextEdit();
		if (fSettings.tool == kToolText
			&& (buttons & B_PRIMARY_MOUSE_BUTTON) != 0) {
			// a click on another text edits it; elsewhere it only ends
			// the editing, so stray clicks don't leave empty boxes
			int32 page = _PageAt(where);
			if (page < 0)
				return;
			pp::PointF point = _ToPage(page, where);
			const pp::Layer& layer
				= fJournal->Pages()[page].layers[_Layer(page)];
			bool onText = false;
			for (const pp::Element& element : layer.elements) {
				if (std::holds_alternative<pp::TextElement>(element)
					&& Contains(MeasuredBounds(element), point, 2))
					onText = true;
			}
			if (!onText)
				return;
		}
	}
	MakeFocus(true);

	int32 page = _PageAt(where);
	fStart = fNow = where;
	fEdited = false;
	uint32 eventOptions = B_LOCK_WINDOW_FOCUS;

	if ((buttons & B_TERTIARY_MOUSE_BUTTON) != 0
		|| ((buttons & B_PRIMARY_MOUSE_BUTTON) != 0
			&& fSettings.tool == kToolHand)) {
		fAction = kActionPan;
		fStart = ConvertToScreen(where);
		fScrollStart = Bounds().LeftTop();
		BCursor cursor(B_CURSOR_ID_GRABBING);
		SetViewCursor(&cursor);
	} else if ((buttons & B_SECONDARY_MOUSE_BUTTON) != 0 || stylusEraser
		|| fSettings.tool == kToolEraser) {
		// the right button and the stylus's eraser end erase whatever the
		// tool, as in Xournal++
		if (page < 0)
			return;
		_ClearSelection();
		if (fSettings.eraserMode == kEraserWhiteout)
			_StartStroke(page, where, true);
		else {
			_BeginLiveEdit(page);
			fAction = kActionErase;
			fActionPage = page;
			fLastPoint = _ToPage(page, where);
			_EraseAlong(fLastPoint, fLastPoint);
		}
		eventOptions |= B_FULL_POINTER_HISTORY;
	} else {
		switch (fSettings.tool) {
			case kToolPen:
			case kToolHighlighter:
				if (page < 0)
					return;
				_ClearSelection();
				_StartStroke(page, where, false);
				eventOptions |= B_FULL_POINTER_HISTORY;
				break;

			case kToolText:
				if (page >= 0)
					_StartTextEdit(page, where);
				return;

			case kToolImage:
				if (!_StartSelectionDrag(where) && page >= 0)
					_PlaceImage(page, where);
				break;

			case kToolSelectRect:
			case kToolSelectLasso:
				if (_StartSelectionDrag(where))
					break;
				_ClearSelection();
				if (page < 0)
					return;
				fActionPage = page;
				if (fSettings.tool == kToolSelectRect)
					fAction = kActionSelectRect;
				else {
					fAction = kActionSelectLasso;
					fLasso.assign(1, _ToPage(page, where));
				}
				break;

			case kToolSelectObject:
				if (_StartSelectionDrag(where))
					break;
				_ClearSelection();
				if (page < 0)
					return;
				_SelectAt(page, where);
				// what was just picked can be dragged at once
				_StartSelectionDrag(where);
				break;

			case kToolVerticalSpace:
				if (page >= 0)
					_StartVerticalSpace(page, where);
				break;

			case kToolSelectText:
				_ClearTextSelection();
				fAction = kActionSelectText;
				break;

			case kToolStraighten:
				if (page < 0)
					return;
				fAction = kActionStraighten;
				fActionPage = page;
				break;
		}
	}
	if (fAction != kActionNone)
		SetMouseEventMask(B_POINTER_EVENTS, eventOptions);
}


void
JournalView::MouseMoved(BPoint where, uint32 transit,
	const BMessage* dragMessage)
{
	switch (fAction) {
		case kActionNone:
			return;

		case kActionPan:
		{
			BPoint delta = ConvertToScreen(where) - fStart;
			ScrollTo(fScrollStart - delta);
			return;
		}

		case kActionDraw:
			_ContinueStroke(where);
			break;

		case kActionErase:
		{
			pp::PointF point = _ToPage(fActionPage, where);
			_EraseAlong(fLastPoint, point);
			fLastPoint = point;
			break;
		}

		case kActionSelectLasso:
		{
			pp::PointF point = _ToPage(fActionPage, where);
			pp::RectF segment = PointsBounds({fLasso.back(), point,
				fLasso.front()});
			fLasso.push_back(point);
			// the closing line moves too
			_InvalidatePage(fActionPage, Union(segment,
				PointsBounds({fLasso[fLasso.size() - 2], fLasso.front()})));
			break;
		}

		case kActionMove:
		case kActionResize:
			_DragSelection(where);
			break;

		case kActionVerticalSpace:
		{
			float dy = (where.y - fStart.y) / fScale;
			pp::JournalPage& page = fJournal->Pages()[fActionPage];
			for (size_t i = 0; i < fMoving.size(); i++) {
				pp::Element element = fMovingOriginal[i];
				pp::TransformElement(element, pp::PointF{0, dy},
					pp::PointF{1, 1});
				page.layers[fMoving[i].first].elements[fMoving[i].second]
					= element;
			}
			fEdited = dy != 0;
			fNow = where;
			Invalidate(fFrames[fActionPage].InsetByCopy(-2, -2));
			break;
		}

		case kActionSelectRect:
		case kActionSelectText:
		case kActionStraighten:
		{
			BRect old(std::min(fStart.x, fNow.x), std::min(fStart.y, fNow.y),
				std::max(fStart.x, fNow.x), std::max(fStart.y, fNow.y));
			fNow = where;
			BRect now(std::min(fStart.x, fNow.x), std::min(fStart.y, fNow.y),
				std::max(fStart.x, fNow.x), std::max(fStart.y, fNow.y));
			Invalidate((old | now).InsetByCopy(-3, -3));
			break;
		}
	}
	fNow = where;
}


void
JournalView::MouseUp(BPoint where)
{
	int32 action = fAction;
	if (action == kActionNone)
		return;
	fNow = where;

	switch (action) {
		case kActionPan:
			_UpdateCursor();
			break;

		case kActionDraw:
			_FinishStroke();
			break;

		case kActionErase:
			if (fEdited)
				_CommitLiveEdit(B_TRANSLATE("eraser"));
			else
				_CancelLiveEdit();
			break;

		case kActionSelectRect:
		{
			BRect rect(std::min(fStart.x, where.x), std::min(fStart.y, where.y),
				std::max(fStart.x, where.x), std::max(fStart.y, where.y));
			fAction = kActionNone;
			Invalidate(rect.InsetByCopy(-3, -3));
			_SelectInArea(false, rect);
			break;
		}

		case kActionSelectLasso:
			fAction = kActionNone;
			_InvalidatePage(fActionPage, PointsBounds(fLasso));
			_SelectInArea(true, BRect());
			fLasso.clear();
			break;

		case kActionMove:
		case kActionResize:
			if (fEdited) {
				_CommitLiveEdit(action == kActionMove ? B_TRANSLATE("move")
					: B_TRANSLATE("resize"));
				_UpdateSelectionBox();
			} else
				_CancelLiveEdit();
			Invalidate();
			break;

		case kActionVerticalSpace:
		{
			if (!fEdited) {
				_CancelLiveEdit();
				Invalidate(fFrames[fActionPage].InsetByCopy(-2, -2));
				break;
			}
			// paper grows to keep what was pushed off its bottom; a PDF
			// or image page keeps its size
			pp::JournalPage& page = fJournal->Pages()[fActionPage];
			bool grew = false;
			if (page.background.kind == pp::kBackgroundPaper) {
				float bottom = 0;
				for (const pp::Layer& layer : page.layers) {
					for (const pp::Element& element : layer.elements)
						bottom = std::max(bottom,
							MeasuredBounds(element).bottom);
				}
				if (bottom > page.size.height) {
					page.size.height = ceilf(bottom + 36);
					grew = true;
				}
			}
			_CommitLiveEdit(B_TRANSLATE("vertical space"));
			if (grew)
				_Layout(true);
			Invalidate();
			break;
		}

		case kActionSelectText:
		{
			BRect rect(std::min(fStart.x, where.x),
				std::min(fStart.y, where.y), std::max(fStart.x, where.x),
				std::max(fStart.y, where.y));
			_SelectTextInRect(rect);
			Invalidate();
			break;
		}

		case kActionStraighten:
		{
			Invalidate();
			float dx = where.x - fStart.x;
			float dy = where.y - fStart.y;
			if (fabsf(dx) < 10)
				break;
			// the line the user drew should become level: turn it back
			float angle = -atan2f(dy, dx) * 180 / M_PI;
			if (fabsf(angle) > 45)
				break;
			BMessage message(kMsgCanvasStraighten);
			message.AddInt32("page", fActionPage);
			message.AddInt32("count", (int32)fFrames.size());
			message.AddFloat("angle", angle);
			fTarget.SendMessage(&message);
			break;
		}
	}
	fAction = kActionNone;
	fMoving.clear();
	fMovingOriginal.clear();
}


// #pragma mark - Pen, highlighter, eraser


float
JournalView::_Pressure() const
{
	BMessage* message = Window() != NULL ? Window()->CurrentMessage() : NULL;
	float pressure = 0;
	if (!fSettings.pressure || message == NULL
		|| message->FindFloat("be:tablet_pressure", &pressure) != B_OK)
		return -1;
	return std::max(0.0f, std::min(pressure, 1.0f));
}


float
JournalView::_EraserRadius() const
{
	// the eraser tool's width is its diameter
	if (fSettings.tool == kToolEraser)
		return std::max(fSettings.width / 2, 3.0f);
	return kEraserRadius;
}


void
JournalView::_StartStroke(int32 page, BPoint where, bool whiteout)
{
	fAction = kActionDraw;
	fActionPage = page;
	fStroke = pp::Stroke();
	if (whiteout) {
		fStroke.tool = pp::kStrokeWhiteout;
		fStroke.color = 0xffffffff;
		fStroke.width = 2 * _EraserRadius();
	} else {
		bool highlighter = fSettings.tool == kToolHighlighter;
		fStroke.tool = highlighter ? pp::kStrokeHighlighter : pp::kStrokePen;
		fStroke.color = highlighter
			? (fSettings.color & 0x00ffffff) | 0x7f000000 : fSettings.color;
		fStroke.width = fSettings.width;
		fStroke.style = (pp::LineStyle)fSettings.lineStyle;
		fStroke.fillAlpha = fSettings.fillAlpha;
	}
	pp::PointF point = _ToPage(page, where);
	fStroke.points.assign(1, point);
	fLastPoint = point;
	// assists draw idealised lines, so pressure doesn't apply to them
	bool assisted = !whiteout && fSettings.assist != kAssistNone
		&& fSettings.assist != kAssistShapes;
	fLastPressure = assisted ? -1 : _Pressure();
	_InvalidatePage(page, PointsBounds(fStroke.points), fStroke.width * 2);
}


void
JournalView::_ContinueStroke(BPoint where)
{
	pp::PointF point = _ToPage(fActionPage, where);
	bool whiteout = fStroke.tool == pp::kStrokeWhiteout;
	int32 assist = whiteout ? kAssistNone : fSettings.assist;
	if (assist != kAssistNone && assist != kAssistShapes) {
		pp::AssistShape shape = pp::kShapeLine;
		switch (assist) {
			case kAssistRectangle: shape = pp::kShapeRectangle; break;
			case kAssistEllipse: shape = pp::kShapeEllipse; break;
			case kAssistArrow: shape = pp::kShapeArrow; break;
			case kAssistDoubleArrow: shape = pp::kShapeDoubleArrow; break;
		}
		pp::RectF old = PointsBounds(fStroke.points);
		pp::PointF start = fLastPoint;
		float length = hypotf(point.x - start.x, point.y - start.y);
		float head = std::min(length / 2,
			std::max(8.0f, fStroke.width * 5));
		uint32 keys = modifiers();
		fStroke.points = pp::AssistShapePoints(shape, start, point,
			(keys & B_COMMAND_KEY) != 0, (keys & B_SHIFT_KEY) != 0, head);
		_InvalidatePage(fActionPage, Union(old,
			PointsBounds(fStroke.points)), fStroke.width);
		return;
	}

	pp::PointF last = fStroke.points.back();
	if (hypotf(point.x - last.x, point.y - last.y) * fScale < 0.5f)
		return;
	fStroke.points.push_back(point);
	float width = fStroke.width;
	if (fLastPressure >= 0) {
		float pressure = _Pressure();
		if (pressure < 0)
			pressure = fLastPressure;
		width = pp::PressureWidth(fStroke.width,
			(fLastPressure + pressure) / 2);
		fStroke.widths.push_back(width);
		fLastPressure = pressure;
	}
	if (fStroke.fillAlpha > 0)
		_InvalidatePage(fActionPage, PointsBounds(fStroke.points), width);
	else
		_InvalidatePage(fActionPage, PointsBounds({last, point}), width);
}


void
JournalView::_FinishStroke()
{
	int32 page = fActionPage;
	pp::Stroke stroke = std::move(fStroke);
	fStroke = pp::Stroke();
	fAction = kActionNone;
	if (stroke.points.empty())
		return;
	if (stroke.points.size() == 1) {
		// a click leaves a dot
		stroke.points.push_back(stroke.points[0]);
		if (fLastPressure >= 0)
			stroke.widths.assign(1, pp::PressureWidth(stroke.width,
				fLastPressure));
	}
	pp::RectF bounds = PointsBounds(stroke.points);

	const char* label = B_TRANSLATE("pen stroke");
	if (stroke.tool == pp::kStrokeHighlighter)
		label = B_TRANSLATE("highlighter stroke");
	else if (stroke.tool == pp::kStrokeWhiteout)
		label = B_TRANSLATE("whiteout");
	pp::Stroke shape;
	if (stroke.tool != pp::kStrokeWhiteout && fSettings.assist == kAssistShapes
		&& pp::RecognizeShape(stroke, &shape)) {
		stroke = shape;
		bounds = Union(bounds, PointsBounds(stroke.points));
		label = B_TRANSLATE("shape");
	}
	int32 layer = _Layer(page);
	_EditPage(page, label, [&](pp::JournalPage& journalPage) {
		journalPage.layers[layer].elements.push_back(stroke);
	});
	_InvalidatePage(page, bounds, stroke.width * 2);
}


void
JournalView::_EraseAt(pp::PointF point, std::vector<pp::RectF>& bounds)
{
	std::vector<pp::Element>& elements
		= fJournal->Pages()[fActionPage].layers[_Layer(fActionPage)].elements;
	float radius = _EraserRadius();
	bool whole = fSettings.eraserMode == kEraserDeleteStroke;
	auto same = [](const pp::PointF& a, const pp::PointF& b) {
		return a.x == b.x && a.y == b.y;
	};
	for (size_t i = elements.size(); i-- > 0;) {
		if (!Contains(bounds[i], point, radius))
			continue;
		const pp::Stroke& stroke = std::get<pp::Stroke>(elements[i]);
		if (!pp::HitTest(stroke, point, radius))
			continue;
		std::vector<pp::Stroke> pieces;
		if (!whole) {
			pieces = pp::EraseFromStroke(stroke, point, radius);
			// grazed but not cut: nothing to undo
			if (pieces.size() == 1 && std::equal(pieces[0].points.begin(),
					pieces[0].points.end(), stroke.points.begin(),
					stroke.points.end(), same))
				continue;
		}
		_InvalidatePage(fActionPage, bounds[i], 1);
		fEdited = true;
		elements.erase(elements.begin() + i);
		elements.insert(elements.begin() + i, pieces.begin(), pieces.end());
		bounds.erase(bounds.begin() + i);
		for (size_t k = 0; k < pieces.size(); k++) {
			bounds.insert(bounds.begin() + i + k,
				pp::ElementBounds(elements[i + k]));
		}
	}
}


void
JournalView::_EraseAlong(pp::PointF from, pp::PointF to)
{
	const std::vector<pp::Element>& elements
		= fJournal->Pages()[fActionPage].layers[_Layer(fActionPage)].elements;
	float radius = _EraserRadius();
	// each stroke's bounds once per move, and only those the eraser can
	// reach; the rest (and non-strokes) get bounds nothing is in
	pp::RectF sweep = {std::min(from.x, to.x) - radius,
		std::min(from.y, to.y) - radius, std::max(from.x, to.x) + radius,
		std::max(from.y, to.y) + radius};
	std::vector<pp::RectF> bounds(elements.size(),
		pp::RectF{INFINITY, INFINITY, -INFINITY, -INFINITY});
	for (size_t i = 0; i < elements.size(); i++) {
		if (!std::holds_alternative<pp::Stroke>(elements[i]))
			continue;
		pp::RectF box = pp::ElementBounds(elements[i]);
		if (Intersects(box, sweep))
			bounds[i] = box;
	}

	// steps of half the radius, so a quick drag doesn't skip strokes
	float distance = hypotf(to.x - from.x, to.y - from.y);
	int steps = std::max(1, (int)ceilf(distance / (radius / 2)));
	for (int i = 1; i <= steps; i++) {
		float t = (float)i / steps;
		_EraseAt(pp::PointF{from.x + (to.x - from.x) * t,
			from.y + (to.y - from.y) * t}, bounds);
	}
}


// #pragma mark - Image, vertical space


void
JournalView::_PlaceImage(int32 page, BPoint where)
{
	std::shared_ptr<BBitmap> bitmap = DecodedImage(fPlacementImage);
	if (bitmap == NULL)
		return;
	const pp::SizeF& size = fJournal->Pages()[page].size;
	// a pixel per point, shrunk to fit the page with a margin
	BRect bounds = bitmap->Bounds();
	float width = bounds.Width() + 1;
	float height = bounds.Height() + 1;
	float fit = std::min(1.0f, std::min((size.width - 40) / width,
		(size.height - 40) / height));
	fit = std::max(fit, 0.01f);
	width *= fit;
	height *= fit;
	pp::PointF point = _ToPage(page, where);
	pp::ImageElement image;
	image.rect.left = std::max(0.0f, std::min(point.x, size.width - width));
	image.rect.top = std::max(0.0f, std::min(point.y, size.height - height));
	image.rect.right = image.rect.left + width;
	image.rect.bottom = image.rect.top + height;
	image.png = fPlacementImage;

	_ClearSelection();
	int32 layer = _Layer(page);
	int32 index = (int32)fJournal->Pages()[page].layers[layer].elements.size();
	_EditPage(page, B_TRANSLATE("image"), [&](pp::JournalPage& journalPage) {
		journalPage.layers[layer].elements.push_back(image);
	});
	_InvalidatePage(page, image.rect);
	// selected, so it can be moved and sized at once
	_Select(page, layer, std::vector<int32>(1, index));
}


void
JournalView::_StartVerticalSpace(int32 page, BPoint where)
{
	_ClearSelection();
	_BeginLiveEdit(page);
	fAction = kActionVerticalSpace;
	fActionPage = page;
	fLastPoint = _ToPage(page, where);
	fMoving.clear();
	fMovingOriginal.clear();
	// everything below the line, on every layer
	const pp::JournalPage& journalPage = fJournal->Pages()[page];
	for (size_t layer = 0; layer < journalPage.layers.size(); layer++) {
		const std::vector<pp::Element>& elements
			= journalPage.layers[layer].elements;
		for (size_t i = 0; i < elements.size(); i++) {
			if (MeasuredBounds(elements[i]).top >= fLastPoint.y) {
				fMoving.push_back(std::make_pair((int32)layer, (int32)i));
				fMovingOriginal.push_back(elements[i]);
			}
		}
	}
}


// #pragma mark - Selection


void
JournalView::_Select(int32 page, int32 layer,
	const std::vector<int32>& indices)
{
	_ClearSelection();
	if (indices.empty())
		return;
	fSelectionPage = page;
	fSelectionLayer = layer;
	fSelection = indices;
	std::sort(fSelection.begin(), fSelection.end());
	_UpdateSelectionBox();
	_Notify(kMsgCanvasSelection);
}


void
JournalView::_ClearSelection()
{
	if (fSelection.empty())
		return;
	_InvalidatePage(fSelectionPage, fSelectionBox, kHandleSize / fScale);
	fSelection.clear();
	fSelectionPage = -1;
	_Notify(kMsgCanvasSelection);
}


void
JournalView::_UpdateSelectionBox()
{
	if (fSelection.empty())
		return;
	_InvalidatePage(fSelectionPage, fSelectionBox, kHandleSize / fScale);
	const std::vector<pp::Element>& elements = fJournal->Pages()
		[fSelectionPage].layers[fSelectionLayer].elements;
	fSelectionBox = MeasuredBounds(elements[fSelection[0]]);
	for (int32 index : fSelection)
		fSelectionBox = Union(fSelectionBox, MeasuredBounds(elements[index]));
	_InvalidatePage(fSelectionPage, fSelectionBox, kHandleSize / fScale);
}


std::vector<pp::Element>
JournalView::_SelectedElements() const
{
	std::vector<pp::Element> selected;
	if (fSelection.empty())
		return selected;
	const std::vector<pp::Element>& elements = fJournal->Pages()
		[fSelectionPage].layers[fSelectionLayer].elements;
	for (int32 index : fSelection)
		selected.push_back(elements[index]);
	return selected;
}


void
JournalView::_SelectInArea(bool lasso, BRect rect)
{
	int32 page = fActionPage;
	int32 layer = _Layer(page);
	pp::RectF area;
	if (!lasso) {
		BRect part = rect & fFrames[page];
		if (!part.IsValid())
			return;
		pp::PointF a = _ToPage(page, part.LeftTop());
		pp::PointF b = _ToPage(page, part.RightBottom());
		area = pp::RectF{a.x, a.y, b.x, b.y};
	} else if (fLasso.size() < 3)
		return;
	auto inside = [&](pp::PointF point) {
		return lasso ? pp::PointInPolygon(fLasso, point)
			: Contains(area, point);
	};

	// what lies wholly inside: a stroke's points, other elements' corners
	std::vector<int32> indices;
	const std::vector<pp::Element>& elements
		= fJournal->Pages()[page].layers[layer].elements;
	for (size_t i = 0; i < elements.size(); i++) {
		std::vector<pp::PointF> points;
		if (const pp::Stroke* stroke = std::get_if<pp::Stroke>(&elements[i]))
			points = stroke->points;
		else {
			pp::RectF box = MeasuredBounds(elements[i]);
			points = {{box.left, box.top}, {box.right, box.top},
				{box.right, box.bottom}, {box.left, box.bottom}};
		}
		bool all = !points.empty();
		for (const pp::PointF& point : points) {
			if (!inside(point)) {
				all = false;
				break;
			}
		}
		if (all)
			indices.push_back((int32)i);
	}
	_Select(page, layer, indices);
}


void
JournalView::_SelectAt(int32 page, BPoint where)
{
	pp::PointF point = _ToPage(page, where);
	float radius = kPickRadius / fScale;
	int32 layer = _Layer(page);
	const std::vector<pp::Element>& elements
		= fJournal->Pages()[page].layers[layer].elements;
	// the topmost one
	for (size_t i = elements.size(); i-- > 0;) {
		const pp::Stroke* stroke = std::get_if<pp::Stroke>(&elements[i]);
		bool hit = stroke != NULL ? pp::HitTest(*stroke, point, radius)
			: Contains(MeasuredBounds(elements[i]), point, radius);
		if (hit) {
			_Select(page, layer, std::vector<int32>(1, (int32)i));
			return;
		}
	}
}


bool
JournalView::_StartSelectionDrag(BPoint where)
{
	if (fSelection.empty() || fSelectionPage >= (int32)fFrames.size())
		return false;
	int32 page = fSelectionPage;
	// the handles sit on the box drawn 2 pixels outside the elements
	float outset = 2 / fScale;
	pp::RectF box{fSelectionBox.left - outset, fSelectionBox.top - outset,
		fSelectionBox.right + outset, fSelectionBox.bottom + outset};
	pp::PointF point = _ToPage(page, where);
	fHandle = pp::HandleAt(box, point, (kHandleSize / 2 + 2) / fScale);
	if (fHandle != pp::kHandleNone)
		fAction = kActionResize;
	else if (Contains(box, point, 2 / fScale))
		fAction = kActionMove;
	else
		return false;

	_BeginLiveEdit(page);
	fActionPage = page;
	fStart = where;
	fSelectionStartBox = fSelectionBox;
	fMoving.clear();
	fMovingOriginal.clear();
	const std::vector<pp::Element>& elements
		= fJournal->Pages()[page].layers[fSelectionLayer].elements;
	for (int32 index : fSelection) {
		fMoving.push_back(std::make_pair(fSelectionLayer, index));
		fMovingOriginal.push_back(elements[index]);
	}
	return true;
}


void
JournalView::_DragSelection(BPoint where)
{
	pp::PointF delta{(where.x - fStart.x) / fScale,
		(where.y - fStart.y) / fScale};
	pp::RectF box = fSelectionStartBox;
	pp::PointF offset{delta.x, delta.y};
	pp::PointF scale{1, 1};
	if (fAction == kActionMove) {
		box.left += delta.x;
		box.right += delta.x;
		box.top += delta.y;
		box.bottom += delta.y;
	} else {
		box = pp::ResizeBox(fSelectionStartBox, fHandle, delta,
			1 / fScale);
		pp::BoxTransform(fSelectionStartBox, box, &offset, &scale);
	}

	pp::RectF old = fSelectionBox;
	pp::JournalPage& page = fJournal->Pages()[fActionPage];
	for (size_t i = 0; i < fMoving.size(); i++) {
		pp::Element element = fMovingOriginal[i];
		pp::TransformElement(element, offset, scale);
		page.layers[fMoving[i].first].elements[fMoving[i].second] = element;
	}
	fSelectionBox = box;
	fEdited = delta.x != 0 || delta.y != 0;
	// widths scale with the box, so the ink may reach beyond it
	_InvalidatePage(fActionPage, Union(old, box),
		(kHandleSize + 2) / fScale + 2 * std::max(scale.x, scale.y));
}


void
JournalView::_MoveSelectionBy(float dx, float dy)
{
	if (fSelection.empty())
		return;
	int32 layer = fSelectionLayer;
	std::vector<int32> selection = fSelection;
	_EditPage(fSelectionPage, B_TRANSLATE("move"),
		[&](pp::JournalPage& page) {
			for (int32 index : selection)
				pp::TransformElement(page.layers[layer].elements[index],
					pp::PointF{dx, dy}, pp::PointF{1, 1});
		});
	_UpdateSelectionBox();
}


bool
JournalView::HasSelection() const
{
	return !fSelection.empty() || !fTextSelection.empty();
}


void
JournalView::Copy()
{
	BString text;
	std::string bytes;
	if (!fSelection.empty()) {
		std::vector<pp::Element> elements = _SelectedElements();
		bytes = pp::FlattenElements(elements);
		// other programs get the texts as plain text
		for (const pp::Element& element : elements) {
			if (const pp::TextElement* textElement
					= std::get_if<pp::TextElement>(&element)) {
				if (text.Length() > 0)
					text << "\n";
				text << textElement->text.c_str();
			}
		}
	} else if (!fTextSelection.empty())
		text = SelectedText();
	else
		return;

	if (!be_clipboard->Lock())
		return;
	be_clipboard->Clear();
	BMessage* clip = be_clipboard->Data();
	if (!bytes.empty()) {
		clip->AddData(kElementsMimeType, B_MIME_TYPE, bytes.data(),
			bytes.size());
	}
	if (text.Length() > 0) {
		clip->AddData("text/plain", B_MIME_TYPE, text.String(),
			text.Length());
	}
	be_clipboard->Commit();
	be_clipboard->Unlock();
}


void
JournalView::Cut()
{
	Copy();
	if (fSelection.empty())
		return;
	int32 layer = fSelectionLayer;
	std::vector<int32> selection = fSelection;
	int32 page = fSelectionPage;
	pp::RectF box = fSelectionBox;
	_ClearSelection();
	_EditPage(page, B_TRANSLATE("cut"), [&](pp::JournalPage& journalPage) {
		std::vector<pp::Element>& elements = journalPage.layers[layer].elements;
		for (size_t i = selection.size(); i-- > 0;)
			elements.erase(elements.begin() + selection[i]);
	});
	_InvalidatePage(page, box, 2);
}


void
JournalView::Paste()
{
	std::vector<pp::Element> elements;
	BString text;
	if (be_clipboard->Lock()) {
		BMessage* clip = be_clipboard->Data();
		const void* data = NULL;
		ssize_t size = 0;
		if (clip != NULL && clip->FindData(kElementsMimeType, B_MIME_TYPE,
				&data, &size) == B_OK) {
			pp::UnflattenElements(std::string((const char*)data, size),
				&elements);
		} else if (clip != NULL && clip->FindData("text/plain", B_MIME_TYPE,
				&data, &size) == B_OK)
			text.SetTo((const char*)data, size);
		be_clipboard->Unlock();
	}
	// shortcut: images on the clipboard aren't pasted; encode an
	// "image/bitmap" archive to PNG here if people paste screenshots.
	if (elements.empty() && text.IsEmpty())
		return;
	_EndTextEdit();
	if (fFrames.empty())
		return;
	if (elements.empty()) {
		pp::TextElement textElement;
		textElement.text = text.String();
		textElement.font = fSettings.font.String();
		textElement.size = fSettings.fontSize;
		textElement.color = fSettings.color;
		elements.push_back(textElement);
	}

	pp::RectF box = MeasuredBounds(elements[0]);
	for (const pp::Element& element : elements)
		box = Union(box, MeasuredBounds(element));
	// centred on the pointer if it is over a page, else where it was
	BPoint pointer;
	uint32 buttons;
	GetMouse(&pointer, &buttons, false);
	int32 page = Bounds().Contains(pointer) ? _PageAt(pointer) : -1;
	pp::PointF offset{0, 0};
	if (page >= 0) {
		pp::PointF point = _ToPage(page, pointer);
		offset.x = point.x - (box.left + box.right) / 2;
		offset.y = point.y - (box.top + box.bottom) / 2;
	} else
		page = fCurrentPage;
	// and kept on the page
	const pp::SizeF& size = fJournal->Pages()[page].size;
	offset.x = std::max(-box.left, std::min(offset.x, size.width - box.right));
	offset.y = std::max(-box.top, std::min(offset.y, size.height - box.bottom));
	for (pp::Element& element : elements)
		pp::TransformElement(element, offset, pp::PointF{1, 1});

	_ClearSelection();
	int32 layer = _Layer(page);
	int32 first = (int32)fJournal->Pages()[page].layers[layer].elements.size();
	_EditPage(page, B_TRANSLATE("paste"), [&](pp::JournalPage& journalPage) {
		std::vector<pp::Element>& layerElements
			= journalPage.layers[layer].elements;
		layerElements.insert(layerElements.end(), elements.begin(),
			elements.end());
	});
	std::vector<int32> indices;
	for (int32 i = 0; i < (int32)elements.size(); i++)
		indices.push_back(first + i);
	_Select(page, layer, indices);
}


void
JournalView::DeleteSelection()
{
	if (fSelection.empty())
		return;
	int32 layer = fSelectionLayer;
	std::vector<int32> selection = fSelection;
	int32 page = fSelectionPage;
	pp::RectF box = fSelectionBox;
	_ClearSelection();
	_EditPage(page, B_TRANSLATE("delete"), [&](pp::JournalPage& journalPage) {
		std::vector<pp::Element>& elements = journalPage.layers[layer].elements;
		for (size_t i = selection.size(); i-- > 0;)
			elements.erase(elements.begin() + selection[i]);
	});
	_InvalidatePage(page, box, 2);
}


void
JournalView::SelectAll()
{
	if (fFrames.empty())
		return;
	_EndTextEdit();
	if (fSettings.tool == kToolSelectText) {
		_SelectTextInRect(fFrames[fCurrentPage]);
		Invalidate();
		return;
	}
	int32 layer = _Layer(fCurrentPage);
	std::vector<int32> indices;
	int32 count = (int32)fJournal->Pages()[fCurrentPage].layers[layer]
		.elements.size();
	for (int32 i = 0; i < count; i++)
		indices.push_back(i);
	_Select(fCurrentPage, layer, indices);
}


// #pragma mark - Text tool


void
JournalView::_StartTextEdit(int32 page, BPoint where)
{
	_ClearSelection();
	pp::PointF point = _ToPage(page, where);
	int32 layer = _Layer(page);
	std::vector<pp::Element>& elements
		= fJournal->Pages()[page].layers[layer].elements;
	fTextIndex = -1;
	for (size_t i = elements.size(); i-- > 0;) {
		if (std::holds_alternative<pp::TextElement>(elements[i])
			&& Contains(MeasuredBounds(elements[i]), point, 2)) {
			fTextIndex = (int32)i;
			break;
		}
	}
	if (fTextIndex >= 0) {
		// taken off the page while it is edited, put back when done
		fText = std::get<pp::TextElement>(elements[fTextIndex]);
		_BeginLiveEdit(page);
		std::vector<pp::Element>& live
			= fJournal->Pages()[page].layers[layer].elements;
		live.erase(live.begin() + fTextIndex);
		_InvalidatePage(page, MeasuredBounds(fText), 2);
	} else {
		fText = pp::TextElement();
		fText.font = fSettings.font.String();
		fText.size = fSettings.fontSize;
		fText.color = fSettings.color;
		// the click is the middle of the first line, so it lands where
		// the pointer's I-beam was
		BFont font = TextFont(fText, 1);
		font_height height;
		font.GetHeight(&height);
		fText.origin = pp::PointF{point.x,
			point.y - (height.ascent + height.descent) / 2};
	}
	fTextPage = page;
	fTextLayer = layer;

	BFont font = TextFont(fText, fScale);
	BRect frame = _ToView(page, MeasuredBounds(fText));
	frame.right = std::max(frame.right, frame.left + font.Size());
	fTextEditor = new TextEditor(frame, font, ColorFromARGB(fText.color));
	AddChild(fTextEditor);
	fTextEditor->SetText(fText.text.c_str());
	int32 length = fTextEditor->TextLength();
	fTextEditor->Select(length, length);
	fTextEditor->MakeFocus(true);
	Invalidate(frame.InsetByCopy(-4, -4));
}


void
JournalView::_EndTextEdit()
{
	if (fTextEditor == NULL)
		return;
	bool changed = HasTextChanges();
	std::string text = fTextEditor->Text();
	BRect frame = fTextEditor->Frame();
	RemoveChild(fTextEditor);
	delete fTextEditor;
	fTextEditor = NULL;
	fTextChanged = false;
	Invalidate(frame.InsetByCopy(-4, -4));
	if (!IsFocus() && Window() != NULL && Window()->IsActive())
		MakeFocus(true);

	fText.text = text;
	int32 page = fTextPage;
	if (fTextIndex >= 0) {
		if (!changed)
			_CancelLiveEdit();
		else {
			if (!text.empty()) {
				std::vector<pp::Element>& elements = fJournal->Pages()[page]
					.layers[fTextLayer].elements;
				elements.insert(elements.begin() + fTextIndex, fText);
			}
			_CommitLiveEdit(text.empty() ? B_TRANSLATE("delete text")
				: B_TRANSLATE("edit text"));
		}
	} else if (!text.empty()) {
		int32 layer = fTextLayer;
		pp::TextElement element = fText;
		_EditPage(page, B_TRANSLATE("text"), [&](pp::JournalPage& journalPage) {
			journalPage.layers[layer].elements.push_back(element);
		});
	}
	_InvalidatePage(page, MeasuredBounds(fText), 2);
}


bool
JournalView::HasTextChanges() const
{
	if (fTextEditor == NULL)
		return false;
	if (fTextIndex < 0)
		return fTextEditor->TextLength() > 0;
	const pp::TextElement& old = std::get<pp::TextElement>(
		fBefore.layers[fTextLayer].elements[fTextIndex]);
	return old.text != fTextEditor->Text() || old.font != fText.font
		|| old.size != fText.size || old.color != fText.color;
}


void
JournalView::_TextEdited()
{
	if (HasTextChanges() == fTextChanged)
		return;
	fTextChanged = !fTextChanged;
	// the window shows "*" from the journal's state and HasTextChanges()
	_Notify(kMsgCanvasUndoChanged);
}


// #pragma mark - Text selection (the background PDF's)


const pp::PageText*
JournalView::_Text(int32 page)
{
	int32 pdfPage = _PdfPage(page);
	if (pdfPage < 0)
		return NULL;
	std::shared_ptr<pp::Document> pdf = fJournal->Pdf();
	uint64 revision = pdf->PageRevision(pdfPage);
	auto it = fTexts.find(pdfPage);
	if (it != fTexts.end() && it->second.first == revision)
		return &it->second.second;
	pp::PageText text;
	pdf->GetPageText(pdfPage, &text);
	fTexts[pdfPage] = std::make_pair(revision, text);
	return &fTexts[pdfPage].second;
}


void
JournalView::_SelectTextInRect(BRect rect)
{
	fTextSelection.clear();
	for (int32 page = 0; page < (int32)fFrames.size(); page++) {
		BRect part = rect & fFrames[page];
		if (!part.IsValid())
			continue;
		const pp::PageText* text = _Text(page);
		if (text == NULL)
			continue;
		pp::PointF a = _ToPage(page, part.LeftTop());
		pp::PointF b = _ToPage(page, part.RightBottom());
		pp::RectF area{a.x, a.y, b.x, b.y};
		for (const pp::TextLine& line : text->lines) {
			size_t before = fTextSelection.size();
			for (const pp::TextWord& word : line.words) {
				if (Intersects(word.box, area)) {
					fTextSelection.push_back(SelectedWord{page, word.box,
						word.text.c_str(), false});
				}
			}
			if (fTextSelection.size() > before)
				fTextSelection.back().lineEnd = true;
		}
	}
	_Notify(kMsgCanvasSelection);
}


void
JournalView::_ClearTextSelection()
{
	if (fTextSelection.empty())
		return;
	fTextSelection.clear();
	Invalidate();
	_Notify(kMsgCanvasSelection);
}


BString
JournalView::SelectedText() const
{
	BString text;
	for (size_t i = 0; i < fTextSelection.size(); i++) {
		text << fTextSelection[i].text;
		if (i + 1 == fTextSelection.size())
			break;
		if (fTextSelection[i].lineEnd
			|| fTextSelection[i + 1].page != fTextSelection[i].page)
			text << "\n";
		else
			text << " ";
	}
	return text;
}


// #pragma mark - Find, straighten preview


void
JournalView::SetHighlights(const std::vector<pp::SearchHit>& hits,
	int32 current)
{
	fHits = hits;
	fCurrentHit = current;
	Invalidate();
}


void
JournalView::ScrollToHit(int32 index)
{
	if (index < 0 || index >= (int32)fHits.size())
		return;
	fCurrentHit = index;
	const pp::SearchHit& hit = fHits[index];
	int32 page = -1;
	for (int32 i = 0; i < (int32)fFrames.size(); i++) {
		if (_PdfPage(i) == hit.page) {
			page = i;
			break;
		}
	}
	if (page < 0) {
		Invalidate();
		return;
	}
	BRect box = hit.boxes.empty() ? fFrames[page]
		: _ToView(page, hit.boxes[0]);
	BRect bounds = Bounds();
	if (!bounds.InsetByCopy(20, 20).Contains(box)) {
		ScrollTo(BPoint(std::max(0.0f, box.left - bounds.Width() / 2),
			box.top - bounds.Height() / 3));
	}
	Invalidate();
}


void
JournalView::SetStraightenPreview(int32 page, float angle)
{
	int32 old = fPreviewPage;
	fPreviewPage = std::isnan(angle) ? -1 : page;
	fPreviewAngle = std::isnan(angle) ? 0 : angle;
	if (old >= 0 && old < (int32)fFrames.size())
		Invalidate(fFrames[old].InsetByCopy(-4, -4));
	if (fPreviewPage >= 0 && fPreviewPage < (int32)fFrames.size())
		Invalidate(fFrames[fPreviewPage].InsetByCopy(-4, -4));
}


// #pragma mark - Undo


void
JournalView::_EditPage(int32 page, const char* label,
	const std::function<void(pp::JournalPage&)>& change)
{
	fUndo.Begin(*fJournal, std::vector<int>(1, page), label);
	change(fJournal->Pages()[page]);
	fUndo.Commit(*fJournal);
	fJournal->SetModified(true);
	_NotifyChanged(page);
}


void
JournalView::_BeginLiveEdit(int32 page)
{
	fEditPage = page;
	fBefore = fJournal->Pages()[page];
	fEdited = false;
}


void
JournalView::_CommitLiveEdit(const char* label)
{
	if (fEditPage < 0)
		return;
	// the page has changed already: put the snapshot back for the undo
	// step to record, then the change again
	pp::JournalPage& page = fJournal->Pages()[fEditPage];
	pp::JournalPage after = std::move(page);
	page = std::move(fBefore);
	fUndo.Begin(*fJournal, std::vector<int>(1, fEditPage), label);
	page = std::move(after);
	fUndo.Commit(*fJournal);
	fJournal->SetModified(true);
	_NotifyChanged(fEditPage);
	fBefore = pp::JournalPage();
	fEditPage = -1;
}


void
JournalView::_CancelLiveEdit()
{
	if (fEditPage < 0)
		return;
	fJournal->Pages()[fEditPage] = std::move(fBefore);
	fBefore = pp::JournalPage();
	fEditPage = -1;
}


bool
JournalView::CanUndo() const
{
	return fUndo.CanUndo();
}


bool
JournalView::CanRedo() const
{
	return fUndo.CanRedo();
}


BString
JournalView::UndoLabel() const
{
	return BString(fUndo.UndoLabel().c_str());
}


BString
JournalView::RedoLabel() const
{
	return BString(fUndo.RedoLabel().c_str());
}


void
JournalView::Undo()
{
	_EndTextEdit();
	if (fAction != kActionNone || !fUndo.CanUndo())
		return;
	bool structural = false;
	std::vector<int> pages = fUndo.Undo(*fJournal, &structural);
	_AfterUndoRedo(pages, structural);
}


void
JournalView::Redo()
{
	_EndTextEdit();
	if (fAction != kActionNone || !fUndo.CanRedo())
		return;
	bool structural = false;
	std::vector<int> pages = fUndo.Redo(*fJournal, &structural);
	_AfterUndoRedo(pages, structural);
}


void
JournalView::_AfterUndoRedo(const std::vector<int>& pages, bool structural)
{
	fSelection.clear();
	fSelectionPage = -1;
	fTextSelection.clear();
	// (UndoStack marks the journal modified, or not back at its saved state)
	// a page size step isn't structural, but the layout around it changes
	for (int page : pages)
		structural = structural || _PageResized(page);
	if (structural) {
		for (auto& entry : fCache)
			delete entry.second.bitmap;
		fCache.clear();
	}
	int32 count = (int32)fJournal->Pages().size();
	bool pageMoved = fCurrentPage >= count;
	if (pageMoved)
		fCurrentPage = std::max((int32)0, count - 1);
	_Layout(true);
	Invalidate();

	BMessage message(kMsgJournalChanged);
	message.AddInt32("page", fCurrentPage);
	message.AddInt32("count", count);
	if (!structural) {
		for (int page : pages)
			message.AddInt32("pages", page);
	}
	fTarget.SendMessage(&message);
	_Notify(kMsgCanvasSelection);
	_Notify(kMsgCanvasUndoChanged);
	if (pageMoved)
		_Notify(kMsgCurrentPageChanged);
}


// Is the page's size not what it was laid out at (or is it new)?
bool
JournalView::_PageResized(int32 page) const
{
	if (page < 0 || page >= (int32)fJournal->Pages().size())
		return false;
	if (page >= (int32)fFrames.size())
		return true;
	const pp::SizeF& size = fJournal->Pages()[page].size;
	return fFrames[page].Width() + 1 != ceilf(size.width * fScale)
		|| fFrames[page].Height() + 1 != ceilf(size.height * fScale);
}


pp::UndoStack&
JournalView::UndoHistory()
{
	return fUndo;
}


void
JournalView::JournalChanged(bool structural)
{
	_EndTextEdit();
	// a gesture can't go on over pages that changed under it
	if (fAction != kActionNone) {
		fAction = kActionNone;
		fEditPage = -1;
		fBefore = pp::JournalPage();
		fMoving.clear();
		fMovingOriginal.clear();
		fLasso.clear();
	}
	fSelection.clear();
	fSelectionPage = -1;
	fTextSelection.clear();
	fTexts.clear();
	if (structural) {
		for (auto& entry : fCache)
			delete entry.second.bitmap;
		fCache.clear();
	}
	int32 count = (int32)fJournal->Pages().size();
	if (fCurrentPage >= count)
		fCurrentPage = std::max((int32)0, count - 1);
	// a turned or resized page: where it was scrolled to may be off it now
	bool resized = _PageResized(fCurrentPage);
	_Layout(true);
	if (resized)
		GoToPage(fCurrentPage);
	Invalidate();
	_Notify(kMsgCurrentPageChanged);
	_Notify(kMsgCanvasSelection);
	_Notify(kMsgCanvasUndoChanged);
}


// #pragma mark - Keyboard and messages


void
JournalView::KeyDown(const char* bytes, int32 numBytes)
{
	if (!fSelection.empty() && fAction == kActionNone) {
		float step = (modifiers() & B_SHIFT_KEY) != 0
			? 10 * kArrowStep : kArrowStep;
		switch (bytes[0]) {
			case B_UP_ARROW:
				_MoveSelectionBy(0, -step);
				return;
			case B_DOWN_ARROW:
				_MoveSelectionBy(0, step);
				return;
			case B_LEFT_ARROW:
				_MoveSelectionBy(-step, 0);
				return;
			case B_RIGHT_ARROW:
				_MoveSelectionBy(step, 0);
				return;
			case B_DELETE:
			case B_BACKSPACE:
				DeleteSelection();
				return;
			case B_ESCAPE:
				_ClearSelection();
				return;
		}
	}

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
			_ClearTextSelection();
			return;
		default:
			BView::KeyDown(bytes, numBytes);
			return;
	}
	ScrollTo(where);
}


void
JournalView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgRendered:
			_PageRendered(message);
			break;

		case kMsgEndTextEdit:
		{
			// only the editor that asked; another may have replaced it
			void* editor = NULL;
			if (message->FindPointer("editor", &editor) == B_OK
				&& editor == fTextEditor)
				_EndTextEdit();
			break;
		}
		case kMsgTextEdited:
		{
			void* editor = NULL;
			if (message->FindPointer("editor", &editor) == B_OK
				&& editor == fTextEditor)
				_TextEdited();
			break;
		}

		case B_MOUSE_WHEEL_CHANGED:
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

		case B_COPY:
			Copy();
			break;
		case B_CUT:
			Cut();
			break;
		case B_PASTE:
			Paste();
			break;
		case B_SELECT_ALL:
			SelectAll();
			break;
		case B_UNDO:
			Undo();
			break;
		case B_REDO:
			Redo();
			break;

		default:
			BView::MessageReceived(message);
	}
}


void
JournalView::_Notify(uint32 what)
{
	BMessage message(what);
	message.AddInt32("page", fCurrentPage);
	message.AddInt32("count", (int32)fFrames.size());
	if (what == kMsgCanvasZoomChanged) {
		message.AddFloat("zoom", fZoom);
		message.AddInt32("mode", fZoomMode);
	} else if (what == kMsgCanvasSelection)
		message.AddBool("has", HasSelection());
	fTarget.SendMessage(&message);
}


void
JournalView::_NotifyChanged(int32 page)
{
	BMessage message(kMsgJournalChanged);
	message.AddInt32("page", fCurrentPage);
	message.AddInt32("count", (int32)fJournal->Pages().size());
	message.AddInt32("pages", page);
	fTarget.SendMessage(&message);
	_Notify(kMsgCanvasUndoChanged);
}
