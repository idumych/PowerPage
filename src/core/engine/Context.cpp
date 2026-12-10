/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// MuPDF contexts (one base context, a clone per thread), errors, UTF-8.

#include "EngineInternal.h"

#include <new>


namespace pp {


namespace {


std::mutex sLocks[FZ_LOCK_MAX];


void
LockFunc(void* /*user*/, int lock)
{
	sLocks[lock].lock();
}


void
UnlockFunc(void* /*user*/, int lock)
{
	sLocks[lock].unlock();
}


fz_context*
BaseContext()
{
	// Made once and kept for the life of the process: documents and the
	// store outlive any one thread.
	static fz_context* sBase = [] {
		static fz_locks_context locks = { nullptr, LockFunc, UnlockFunc };
		fz_context* ctx = fz_new_context(nullptr, &locks, FZ_STORE_DEFAULT);
		if (ctx == nullptr)
			throw std::bad_alloc();
		fz_try(ctx)
			fz_register_document_handlers(ctx);
		fz_catch(ctx) {
			// Only PDF is used; a failure here leaves pdf_open_document
			// working.
		}
		// MuPDF prints errors and warnings about damaged files to stderr;
		// the engine reports errors through Status instead.
		fz_set_warning_callback(ctx, nullptr, nullptr);
		fz_set_error_callback(ctx, nullptr, nullptr);
		return ctx;
	}();
	return sBase;
}


struct ThreadContextHolder {
	fz_context* ctx = nullptr;

	~ThreadContextHolder()
	{
		if (ctx != nullptr)
			fz_drop_context(ctx);
	}
};


}	// namespace


fz_context*
ThreadContext()
{
	static thread_local ThreadContextHolder sHolder;
	if (sHolder.ctx == nullptr) {
		sHolder.ctx = fz_clone_context(BaseContext());
		if (sHolder.ctx == nullptr)
			throw std::bad_alloc();
		fz_set_warning_callback(sHolder.ctx, nullptr, nullptr);
		fz_set_error_callback(sHolder.ctx, nullptr, nullptr);
	}
	return sHolder.ctx;
}


Status
StatusFromException(const std::exception& error, StatusCode fallback)
{
	if (dynamic_cast<const std::bad_alloc*>(&error) != nullptr)
		return Status(kStatusNoMemory);
	if (const MuError* mu = dynamic_cast<const MuError*>(&error)) {
		// MuPDF's messages are technical ("cannot find startxref"); the
		// generic message for the code reads better, with the detail after.
		std::string message = StatusCodeString(fallback);
		if (!mu->what()[0])
			return Status(fallback, message);
		return Status(fallback, message + " (" + mu->what() + ")");
	}
	return Status(fallback, error.what());
}


void
AppendUtf8(std::string& out, int c)
{
	if (c < 0 || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
		c = 0xfffd;
	if (c < 0x80) {
		out += (char)c;
	} else if (c < 0x800) {
		out += (char)(0xc0 | (c >> 6));
		out += (char)(0x80 | (c & 0x3f));
	} else if (c < 0x10000) {
		out += (char)(0xe0 | (c >> 12));
		out += (char)(0x80 | ((c >> 6) & 0x3f));
		out += (char)(0x80 | (c & 0x3f));
	} else {
		out += (char)(0xf0 | (c >> 18));
		out += (char)(0x80 | ((c >> 12) & 0x3f));
		out += (char)(0x80 | ((c >> 6) & 0x3f));
		out += (char)(0x80 | (c & 0x3f));
	}
}


std::vector<int>
DecodeUtf8(const std::string& text)
{
	std::vector<int> out;
	size_t i = 0;
	while (i < text.size()) {
		unsigned char c = text[i];
		int length = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3
			: (c >> 3) == 30 ? 4 : 0;
		if (length == 0 || i + length > text.size()) {
			out.push_back(0xfffd);
			i++;
			continue;
		}
		int code = length == 1 ? c : c & (0x7f >> length);
		bool valid = true;
		for (int k = 1; k < length; k++) {
			unsigned char next = text[i + k];
			if ((next & 0xc0) != 0x80) {
				valid = false;
				break;
			}
			code = (code << 6) | (next & 0x3f);
		}
		if (!valid) {
			out.push_back(0xfffd);
			i++;
			continue;
		}
		out.push_back(code);
		i += length;
	}
	return out;
}


}	// namespace pp
