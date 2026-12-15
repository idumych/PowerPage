/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// TEMPORARY stand-in for WriteOcrOutput() until the OCR output work lands;
// deleted at the merge.

#include "EngineInternal.h"


namespace pp {


Status
WriteOcrOutput(fz_context* ctx, Document::Impl& impl, int page,
	const OcrPageContent& content, OcrOutput output)
{
	if (output != kOcrSearchableImage)
		return Status(kStatusUnsupported);
	AddOcrLayer(ctx, impl, page, content.words);
	return Status();
}


}	// namespace pp
