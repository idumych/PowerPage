/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "PageRange.h"
#include "Test.h"

using namespace pp;


static std::string
Parse(const std::string& text, int count)
{
	std::vector<int> pages;
	Status status = ParsePageRange(text, count, &pages);
	if (!status.Ok())
		return "error";
	return FormatPageRange(pages);
}


TEST(PageRangeAll)
{
	CHECK_EQ(Parse("", 5), std::string("1-5"));
	CHECK_EQ(Parse("  all ", 3), std::string("1-3"));
	CHECK_EQ(Parse("All", 1), std::string("1"));
}


TEST(PageRangeParts)
{
	CHECK_EQ(Parse("1-3, 7", 10), std::string("1-3, 7"));
	CHECK_EQ(Parse("7,1-3", 10), std::string("1-3, 7"));
	CHECK_EQ(Parse("2 - 4 ; 4-5", 10), std::string("2-5"));
	CHECK_EQ(Parse("8-", 10), std::string("8-10"));
	CHECK_EQ(Parse("-2", 10), std::string("1-2"));
	CHECK_EQ(Parse("3,3,3", 10), std::string("3"));
	CHECK_EQ(Parse("1,,2,", 10), std::string("1-2"));
}


TEST(PageRangeErrors)
{
	CHECK_EQ(Parse("0", 10), std::string("error"));
	CHECK_EQ(Parse("11", 10), std::string("error"));
	CHECK_EQ(Parse("5-3", 10), std::string("error"));
	CHECK_EQ(Parse("a", 10), std::string("error"));
	CHECK_EQ(Parse("1-2-3", 10), std::string("error"));
	CHECK_EQ(Parse(",", 10), std::string("error"));
	CHECK_EQ(Parse("99999999999", 10), std::string("error"));
}


TEST(PageRangeFormat)
{
	CHECK_EQ(FormatPageRange({}), std::string(""));
	CHECK_EQ(FormatPageRange({4, 0, 1, 2, 9}), std::string("1-3, 5, 10"));
}


TEST(StatusMessages)
{
	CHECK(Status().Ok());
	CHECK(!Status(kStatusCancelled).Ok());
	CHECK_EQ(Status(kStatusCancelled).Message(),
		std::string(StatusCodeString(kStatusCancelled)));
	CHECK_EQ(Status(kStatusError, "Custom.").Message(), std::string("Custom."));
}
