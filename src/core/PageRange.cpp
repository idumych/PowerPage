/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "PageRange.h"

#include <algorithm>
#include <cctype>


namespace pp {


static std::string
Trim(const std::string& text)
{
	size_t start = 0;
	size_t end = text.size();
	while (start < end && isspace((unsigned char)text[start]))
		start++;
	while (end > start && isspace((unsigned char)text[end - 1]))
		end--;
	return text.substr(start, end - start);
}


static bool
ParseNumber(const std::string& text, int* _value)
{
	std::string trimmed = Trim(text);
	if (trimmed.empty() || trimmed.size() > 9)
		return false;
	for (char c : trimmed) {
		if (!isdigit((unsigned char)c))
			return false;
	}
	*_value = std::stoi(trimmed);
	return true;
}


Status
ParsePageRange(const std::string& text, int pageCount,
	std::vector<int>* _pages)
{
	_pages->clear();
	std::string all = Trim(text);
	std::string lower = all;
	std::transform(lower.begin(), lower.end(), lower.begin(), ::tolower);
	if (all.empty() || lower == "all") {
		for (int i = 0; i < pageCount; i++)
			_pages->push_back(i);
		return Status();
	}

	std::vector<int> pages;
	size_t start = 0;
	while (start <= all.size()) {
		size_t comma = all.find_first_of(",;", start);
		if (comma == std::string::npos)
			comma = all.size();
		std::string part = Trim(all.substr(start, comma - start));
		start = comma + 1;
		if (part.empty())
			continue;

		int first;
		int last;
		size_t dash = part.find('-');
		if (dash == std::string::npos) {
			if (!ParseNumber(part, &first))
				return Status(kStatusBadValue,
					"\"" + part + "\" is not a page number.");
			last = first;
		} else {
			std::string from = Trim(part.substr(0, dash));
			std::string to = Trim(part.substr(dash + 1));
			if (from.empty())
				first = 1;
			else if (!ParseNumber(from, &first))
				return Status(kStatusBadValue,
					"\"" + part + "\" is not a page range.");
			if (to.empty())
				last = pageCount;
			else if (!ParseNumber(to, &last))
				return Status(kStatusBadValue,
					"\"" + part + "\" is not a page range.");
		}
		if (first < 1 || last > pageCount || first > last) {
			return Status(kStatusBadValue, "Pages \"" + part
				+ "\" are outside the document (1 to "
				+ std::to_string(pageCount) + ").");
		}
		for (int page = first; page <= last; page++)
			pages.push_back(page - 1);
	}

	std::sort(pages.begin(), pages.end());
	pages.erase(std::unique(pages.begin(), pages.end()), pages.end());
	if (pages.empty())
		return Status(kStatusBadValue, "No pages given.");
	*_pages = pages;
	return Status();
}


std::string
FormatPageRange(std::vector<int> pages)
{
	std::sort(pages.begin(), pages.end());
	pages.erase(std::unique(pages.begin(), pages.end()), pages.end());

	std::string text;
	for (size_t i = 0; i < pages.size();) {
		size_t j = i;
		while (j + 1 < pages.size() && pages[j + 1] == pages[j] + 1)
			j++;
		if (!text.empty())
			text += ", ";
		text += std::to_string(pages[i] + 1);
		if (j > i)
			text += "-" + std::to_string(pages[j] + 1);
		i = j + 1;
	}
	return text;
}


Status
SelectPages(PageChoice choice, int currentPage, const std::string& range,
	PageSubset subset, int pageCount, std::vector<int>* _pages)
{
	_pages->clear();
	std::vector<int> pages;
	if (choice == kPagesCurrent) {
		if (currentPage >= 0 && currentPage < pageCount)
			pages.push_back(currentPage);
	} else if (choice == kPagesAll || !Trim(range).empty()) {
		Status status = ParsePageRange(choice == kPagesAll ? "" : range,
			pageCount, &pages);
		if (!status.Ok())
			return status;
	}
	for (int page : pages) {
		// index 0 is page 1, an odd one
		if (subset == kSubsetAll || (subset == kSubsetOdd) == (page % 2 == 0))
			_pages->push_back(page);
	}
	return Status();
}


}	// namespace pp
