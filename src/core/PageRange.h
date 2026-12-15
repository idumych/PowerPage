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


// A page range box's choice (the OCR dialog's Pages and Subset rows).
enum PageChoice {
	kPagesAll = 0,
	kPagesCurrent,
	kPagesCustom
};

enum PageSubset {
	kSubsetAll = 0,
	kSubsetOdd,			// page numbers 1, 3, 5...
	kSubsetEven
};

// The pages chosen (sorted 0-based indexes): all of them, the current one,
// or the typed list (ParsePageRange; blank text = none), then only those
// with an odd or even page number. Fails as ParsePageRange does.
Status SelectPages(PageChoice choice, int currentPage,
	const std::string& range, PageSubset subset, int pageCount,
	std::vector<int>* _pages);


}	// namespace pp


#endif	// POWERPAGE_PAGE_RANGE_H
