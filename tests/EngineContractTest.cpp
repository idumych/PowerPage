/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// What any engine behind Engine.h must do, stub or real. Engine-specific
// tests (rendering real PDFs, OCR) live with the engine.

#include <cstdio>
#include <fstream>

#include "Engine.h"
#include "Test.h"

using namespace pp;


TEST(EngineOpenMissingFile)
{
	std::unique_ptr<Document> document;
	Status status = Document::Open("/nonexistent/powerpage.pdf", &document);
	CHECK(!status.Ok());
	CHECK(document == nullptr);
}


TEST(EngineOpenNotAPdf)
{
	const char* path = "obj/host/not-a-pdf.txt";
	{
		std::ofstream file(path);
		file << "hello, this is not a PDF\n";
	}
	std::unique_ptr<Document> document;
	Status status = Document::Open(path, &document);
	CHECK(!status.Ok());
	remove(path);
}


TEST(EngineDescription)
{
	CHECK(!EngineDescription().empty());
	CHECK_EQ(OcrLanguageName("eng"), std::string("English"));
	CHECK_EQ(OcrLanguageName("xyz"), std::string("xyz"));
}
