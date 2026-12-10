/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include <cstdlib>
#include <cstring>

#include "Test.h"

int gFailures = 0;

std::vector<TestCase>&
AllTests()
{
	static std::vector<TestCase> tests;
	return tests;
}


int
main()
{
	// PP_TEST=name runs only the tests whose names contain it.
	const char* filter = getenv("PP_TEST");
	int failedTests = 0;
	int run = 0;
	for (const TestCase& test : AllTests()) {
		if (filter != nullptr && strstr(test.name, filter) == nullptr)
			continue;
		run++;
		int before = gFailures;
		test.run();
		bool ok = gFailures == before;
		if (!ok)
			failedTests++;
		std::cout << (ok ? "ok    " : "FAIL  ") << test.name << "\n";
	}
	std::cout << run - failedTests << "/" << run
		<< " tests passed\n";
	return failedTests == 0 ? 0 : 1;
}
