/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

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
	int failedTests = 0;
	for (const TestCase& test : AllTests()) {
		int before = gFailures;
		test.run();
		bool ok = gFailures == before;
		if (!ok)
			failedTests++;
		std::cout << (ok ? "ok    " : "FAIL  ") << test.name << "\n";
	}
	std::cout << AllTests().size() - failedTests << "/" << AllTests().size()
		<< " tests passed\n";
	return failedTests == 0 ? 0 : 1;
}
