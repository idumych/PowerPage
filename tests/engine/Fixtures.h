/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_TEST_FIXTURES_H
#define POWERPAGE_TEST_FIXTURES_H

// The documents tools/make-test-pdfs.py writes to obj/fixtures, and what
// truth.txt says about them.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "Engine.h"


namespace fixtures {


inline std::string
Path(const std::string& name)
{
	return "obj/fixtures/" + name;
}


// A writable copy in obj/host-work, so tests can change and save it.
inline std::string
Copy(const std::string& name, const std::string& as)
{
	std::string target = "obj/host-work/" + as;
	(void)system("mkdir -p obj/host-work");
	std::ifstream in(Path(name), std::ios::binary);
	std::ofstream out(target, std::ios::binary | std::ios::trunc);
	out << in.rdbuf();
	return target;
}


struct Word {
	int page;
	pp::RectF box;
	std::string text;
};


struct Truth {
	std::vector<std::pair<int, float>> skew;		// page, degrees
	std::vector<std::pair<int, int>> orientation;	// page, degrees
	std::vector<Word> words;
	std::vector<std::pair<int, pp::RectF>> pictures;	// page, points
};


// Facts about one fixture file.
inline Truth
Load(const std::string& file)
{
	Truth truth;
	std::ifstream in(Path("truth.txt"));
	std::string line;
	while (std::getline(in, line)) {
		std::istringstream fields(line);
		std::string kind, name;
		fields >> kind >> name;
		if (name != file)
			continue;
		if (kind == "skew") {
			int page;
			float degrees;
			fields >> page >> degrees;
			truth.skew.push_back({page, degrees});
		} else if (kind == "orient") {
			int page, degrees;
			fields >> page >> degrees;
			truth.orientation.push_back({page, degrees});
		} else if (kind == "word") {
			Word word;
			fields >> word.page >> word.box.left >> word.box.top
				>> word.box.right >> word.box.bottom >> word.text;
			truth.words.push_back(word);
		} else if (kind == "picture") {
			int page;
			pp::RectF box;
			fields >> page >> box.left >> box.top >> box.right >> box.bottom;
			truth.pictures.push_back({page, box});
		}
	}
	return truth;
}


inline std::unique_ptr<pp::Document>
Open(const std::string& path)
{
	std::unique_ptr<pp::Document> document;
	pp::Status status = pp::Document::Open(path, &document);
	if (!status.Ok())
		fprintf(stderr, "cannot open %s: %s\n", path.c_str(),
			status.Message().c_str());
	return document;
}


inline float
Overlap(const pp::RectF& a, const pp::RectF& b)
{
	// Intersection over union.
	float left = std::max(a.left, b.left);
	float right = std::min(a.right, b.right);
	float top = std::max(a.top, b.top);
	float bottom = std::min(a.bottom, b.bottom);
	if (right <= left || bottom <= top)
		return 0;
	float inter = (right - left) * (bottom - top);
	return inter / (a.Width() * a.Height() + b.Width() * b.Height() - inter);
}


}	// namespace fixtures


#endif	// POWERPAGE_TEST_FIXTURES_H
