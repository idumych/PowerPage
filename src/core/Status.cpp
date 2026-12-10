/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The engine-independent part of Engine.h: status messages.

#include "Engine.h"


namespace pp {


const char*
StatusCodeString(StatusCode code)
{
	switch (code) {
		case kStatusOk:
			return "No error.";
		case kStatusError:
			return "Something went wrong.";
		case kStatusBadValue:
			return "A value is out of range.";
		case kStatusNotFound:
			return "It could not be found.";
		case kStatusIOError:
			return "The file could not be read or written.";
		case kStatusFormatError:
			return "The file is not a PDF document, or it is damaged.";
		case kStatusNeedsPassword:
			return "The document is protected by a password.";
		case kStatusWrongPassword:
			return "The password is not correct.";
		case kStatusNoMemory:
			return "There is not enough memory.";
		case kStatusCancelled:
			return "The operation was cancelled.";
		case kStatusUnsupported:
			return "This version of PowerPage cannot do that.";
		case kStatusOcrUnavailable:
			return "Text recognition is not available. Install Tesseract "
				"and its language data.";
		case kStatusLanguageMissing:
			return "The language data for text recognition is not "
				"installed.";
	}
	return "Unknown error.";
}


std::string
Status::Message() const
{
	if (!fMessage.empty())
		return fMessage;
	return StatusCodeString(fCode);
}


}	// namespace pp
