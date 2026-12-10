/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "Icons.h"

#include <Application.h>
#include <Bitmap.h>
#include <Font.h>
#include <IconUtils.h>
#include <Resources.h>
#include <String.h>

#include <map>
#include <string>


const BBitmap*
ToolbarIcon(const char* name, int32 size)
{
	static std::map<std::string, BBitmap*> sCache;
	BString key;
	key.SetToFormat("%s@%d", name, (int)size);
	auto it = sCache.find(key.String());
	if (it != sCache.end())
		return it->second;

	BBitmap* bitmap = NULL;
	BResources* resources = BApplication::AppResources();
	BString resourceName("tb:");
	resourceName << name;
	size_t dataSize = 0;
	const void* data = resources != NULL ? resources->LoadResource('VICN',
		resourceName.String(), &dataSize) : NULL;
	if (data != NULL) {
		bitmap = new BBitmap(BRect(0, 0, size - 1, size - 1), B_RGBA32);
		if (bitmap->InitCheck() != B_OK
			|| BIconUtils::GetVectorIcon((const uint8*)data, dataSize, bitmap)
				!= B_OK) {
			delete bitmap;
			bitmap = NULL;
		}
	}
	sCache[key.String()] = bitmap;
	return bitmap;
}


int32
ToolbarIconSize()
{
	float size = be_plain_font->Size();
	return size <= 12 ? 22 : (int32)(size * 22 / 12 + 0.5f);
}
