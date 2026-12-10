/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_TEST_H
#define POWERPAGE_TEST_H

// A tiny test harness: TEST(name) { CHECK(...); CHECK_EQ(a, b); }

#include <iostream>
#include <sstream>
#include <string>
#include <vector>

struct TestCase {
	const char* name;
	void (*run)();
};

std::vector<TestCase>& AllTests();
extern int gFailures;

struct TestRegistrar {
	TestRegistrar(const char* name, void (*run)())
		{ AllTests().push_back({name, run}); }
};

#define TEST(name) \
	static void test_##name(); \
	static TestRegistrar registrar_##name(#name, test_##name); \
	static void test_##name()

#define CHECK(cond) do { if (!(cond)) { gFailures++; \
	std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #cond ") failed\n"; \
	} } while (0)

#define CHECK_EQ(a, b) do { auto va = (a); auto vb = (b); if (!(va == vb)) { \
	gFailures++; std::ostringstream s; s << va << " != " << vb; \
	std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_EQ(" #a ", " #b \
		") failed: " << s.str() << "\n"; } } while (0)

#endif	// POWERPAGE_TEST_H
