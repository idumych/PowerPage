/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_CANVAS_CLIPBOARD_H
#define POWERPAGE_CANVAS_CLIPBOARD_H

// Elements as bytes, for the clipboard under the canvas's private MIME
// type. The bytes only travel between PowerPage instances on one machine,
// so they are in host byte order.
//
// Clean-room: PowerPage's own format; no Xournal++ code was read.

#include <string>
#include <vector>

#include "Journal.h"


namespace pp {


std::string FlattenElements(const std::vector<Element>& elements);
// False (and nothing added) for bytes that aren't a whole flattened list.
bool UnflattenElements(const std::string& bytes,
	std::vector<Element>* _elements);


}	// namespace pp


#endif	// POWERPAGE_CANVAS_CLIPBOARD_H
