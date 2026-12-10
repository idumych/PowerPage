/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_PAGE_RANGE_H
#define POWERPAGE_PAGE_RANGE_H

// Page range strings as the user types them: "1-3, 7, 10-" (1-based,
// inclusive; "10-" = to the end, "-3" = from the start). Portable.

#include <string>
#include <vector>

#include "Engine.h"


namespace pp {


// Parses text into sorted, unique 0-based page indexes. Empty text or
// "all" = every page. Fails with kStatusBadValue on a malformed part or a
// page outside 1..pageCount.
Status ParsePageRange(const std::string& text, int pageCount,
	std::vector<int>* _pages);

// The reverse: 0-based indexes to "1-3, 7" (sorted, merged).
std::string FormatPageRange(std::vector<int> pages);


}	// namespace pp


#endif	// POWERPAGE_PAGE_RANGE_H
