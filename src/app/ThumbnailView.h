/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_THUMBNAIL_VIEW_H
#define POWERPAGE_THUMBNAIL_VIEW_H

#include <Messenger.h>
#include <View.h>

#include <map>
#include <memory>
#include <vector>

#include "Engine.h"


class BBitmap;
class Renderer;


// Page thumbnails in one column, with page numbers. A click sends
// kMsgGoToPage; dragging a thumbnail to another place sends kMsgMovePage
// ("from", "to") to the target.
class ThumbnailView : public BView {
public:
								ThumbnailView(
									std::shared_ptr<pp::Document> document,
									Renderer* renderer);
	virtual						~ThumbnailView();

			void				SetTarget(BMessenger target)
									{ fTarget = target; }

	virtual	void				AttachedToWindow();
	virtual	void				FrameResized(float width, float height);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				ScrollTo(BPoint where);

			void				SetCurrentPage(int32 page);
			void				DocumentChanged(bool pagesMoved);

private:
			struct Entry {
				BBitmap*		bitmap = NULL;
				uint64			revision = 0;
				float			scale = 0;
			};

			void				_Layout();
			void				_RequestVisible();
			int32				_CellAt(BPoint where) const;
			int32				_DropIndex(BPoint where) const;
			BRect				_ThumbRect(int32 page) const;

			std::shared_ptr<pp::Document> fDocument;
			Renderer*			fRenderer;
			BMessenger			fTarget;
			std::vector<BRect>	fCells;
			std::vector<pp::SizeF> fSizes;
			std::map<int32, Entry> fCache;
			float				fThumbWidth;
			float				fHeight;
			int32				fCurrentPage;
			int32				fGeneration;

			int32				fPressed;
			BPoint				fPressPoint;
			bool				fDragging;
			int32				fDropIndex;
};


#endif	// POWERPAGE_THUMBNAIL_VIEW_H
