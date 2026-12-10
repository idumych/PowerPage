/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "Renderer.h"

#include <Bitmap.h>
#include <Message.h>

#include <string.h>

#include "Constants.h"


bool
RenderRequest::SameAs(const RenderRequest& other) const
{
	return page == other.page && kind == other.kind && scale == other.scale
		&& rotation == other.rotation && revision == other.revision
		&& clip.left == other.clip.left && clip.top == other.clip.top
		&& clip.right == other.clip.right && clip.bottom == other.clip.bottom;
}


Renderer::Renderer(std::shared_ptr<pp::Document> document)
	:
	fDocument(document),
	fQuit(false),
	fCancelCurrent(false),
	fBusy(false)
{
	fGeneration[0] = fGeneration[1] = 0;
	fThread = std::thread(&Renderer::_Run, this);
}


Renderer::~Renderer()
{
	{
		std::lock_guard<std::mutex> _(fLock);
		fQuit = true;
		fCancelCurrent = true;
		fQueue.clear();
	}
	fCondition.notify_all();
	fThread.join();
}


void
Renderer::Request(const RenderRequest& request)
{
	{
		std::lock_guard<std::mutex> _(fLock);
		if (fBusy && fCurrent.SameAs(request))
			return;
		for (auto it = fQueue.begin(); it != fQueue.end(); it++) {
			if (it->SameAs(request)) {
				fQueue.erase(it);
				break;
			}
		}
		// newest first: what was asked for last is what is on screen now
		fQueue.push_front(request);
	}
	fCondition.notify_one();
}


void
Renderer::SetGeneration(int32 kind, int32 generation)
{
	std::lock_guard<std::mutex> _(fLock);
	fGeneration[kind] = generation;
	for (auto it = fQueue.begin(); it != fQueue.end();) {
		if (it->kind == kind && it->generation < generation)
			it = fQueue.erase(it);
		else
			it++;
	}
	if (fBusy && fCurrent.kind == kind && fCurrent.generation < generation)
		fCancelCurrent = true;
}


/*static*/ BBitmap*
Renderer::ToBitmap(const pp::Bitmap& source)
{
	if (source.width <= 0 || source.height <= 0)
		return NULL;
	BBitmap* bitmap = new BBitmap(BRect(0, 0, source.width - 1,
		source.height - 1), B_RGBA32);
	if (bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	// 0xAARRGGBB words are B_RGBA32's byte order on little-endian machines
	uint8* bits = (uint8*)bitmap->Bits();
	int32 bpr = bitmap->BytesPerRow();
	for (int y = 0; y < source.height; y++) {
		memcpy(bits + (size_t)y * bpr, &source.pixels[(size_t)y * source.width],
			(size_t)source.width * 4);
	}
	return bitmap;
}


void
Renderer::_Run()
{
	while (true) {
		RenderRequest request;
		{
			std::unique_lock<std::mutex> lock(fLock);
			fCondition.wait(lock, [this] { return fQuit || !fQueue.empty(); });
			if (fQuit)
				return;
			// pages before thumbnails
			auto pick = fQueue.begin();
			for (auto it = fQueue.begin(); it != fQueue.end(); it++) {
				if (it->kind == kRenderPage) {
					pick = it;
					break;
				}
			}
			request = *pick;
			fQueue.erase(pick);
			fCurrent = request;
			fBusy = true;
			fCancelCurrent = false;
		}

		pp::Bitmap pixels;
		pp::RenderOptions options;
		options.extraRotation = request.rotation;
		options.clip = request.clip;
		options.cancel = &fCancelCurrent;
		pp::Status status = fDocument->RenderPage(request.page, request.scale,
			&pixels, options);

		{
			std::lock_guard<std::mutex> _(fLock);
			fBusy = false;
			if (fQuit)
				return;
		}
		if (!status.Ok())
			continue;

		BBitmap* bitmap = ToBitmap(pixels);
		if (bitmap == NULL)
			continue;
		BMessage message(kMsgPageRendered);
		message.AddPointer("bitmap", bitmap);
		message.AddInt32("page", request.page);
		message.AddInt32("kind", request.kind);
		message.AddFloat("scale", request.scale);
		message.AddInt32("rotation", request.rotation);
		message.AddInt64("revision", (int64)request.revision);
		message.AddInt32("generation", request.generation);
		BRect clip;
		if (request.clip.Width() > 0) {
			clip.Set(request.clip.left, request.clip.top, request.clip.right,
				request.clip.bottom);
		}
		message.AddRect("clip", clip);
		if (request.target.SendMessage(&message) != B_OK)
			delete bitmap;
	}
}
