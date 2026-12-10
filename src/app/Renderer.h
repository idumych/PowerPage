/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_RENDERER_H
#define POWERPAGE_RENDERER_H

#include <Messenger.h>

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

#include "Engine.h"


class BBitmap;


enum render_kind {
	kRenderPage = 0,
	kRenderThumbnail
};


struct RenderRequest {
	int32				page = 0;
	int32				kind = kRenderPage;
	float				scale = 1;		// pixels per point
	int32				rotation = 0;	// view rotation
	uint64				revision = 0;
	pp::RectF			clip;			// empty = whole page
	int32				generation = 0;	// requests of an older one are dropped
	BMessenger			target;

	bool SameAs(const RenderRequest& other) const;
};


// Renders pages on its own thread, newest request first, and sends each
// result to the request's target as kMsgPageRendered with "bitmap" (a
// BBitmap* the receiver owns), "page", "kind", "scale", "rotation",
// "revision", "generation" and "clip" (BRect, invalid for a whole page).
class Renderer {
public:
								Renderer(
									std::shared_ptr<pp::Document> document);
								~Renderer();

			void				Request(const RenderRequest& request);
	// Drops queued requests of this kind older than generation, and stops
	// the one being rendered if it is.
			void				SetGeneration(int32 kind, int32 generation);

	static	BBitmap*			ToBitmap(const pp::Bitmap& bitmap);

private:
			void				_Run();

			std::shared_ptr<pp::Document> fDocument;
			std::mutex			fLock;
			std::condition_variable fCondition;
			std::deque<RenderRequest> fQueue;
			int32				fGeneration[2];
			bool				fQuit;
			volatile bool		fCancelCurrent;
			RenderRequest		fCurrent;
			bool				fBusy;
			std::thread			fThread;
};


#endif	// POWERPAGE_RENDERER_H
