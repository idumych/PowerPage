/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The journal: pages, page operations, following the background PDF.
// Loading, saving and PDF export need MuPDF and live in
// src/core/engine/JournalFile.cpp and JournalExport.cpp.
//
// Clean-room: from Xournal++'s user documentation and file format only.

#include "Journal.h"

#include <algorithm>


namespace pp {


namespace {


int
NormaliseRotation(int degrees)
{
	return ((degrees % 360) + 360) % 360;
}


// Turns everything on a page of the given (old) size clockwise by a
// multiple of 90 degrees, about the page centre.
// shortcut: text and images keep their upright shape and only move (the
// model has no rotation for them); give them an angle if users rotate
// pages with pictures on them.
void
RotateElements(JournalPage& page, int degrees)
{
	float width = page.size.width;
	float height = page.size.height;
	auto map = [&](PointF p) {
		switch (degrees) {
			case 90:
				return PointF{height - p.y, p.x};
			case 180:
				return PointF{width - p.x, height - p.y};
			case 270:
				return PointF{p.y, width - p.x};
		}
		return p;
	};
	for (Layer& layer : page.layers) {
		for (Element& element : layer.elements) {
			if (Stroke* stroke = std::get_if<Stroke>(&element)) {
				for (PointF& p : stroke->points)
					p = map(p);
				continue;
			}
			// Move the box's centre.
			RectF box = ElementBounds(element);
			PointF center = map({(box.left + box.right) / 2,
				(box.top + box.bottom) / 2});
			PointF offset = {center.x - (box.left + box.right) / 2,
				center.y - (box.top + box.bottom) / 2};
			TransformElement(element, offset, {1, 1});
		}
	}
}


}	// namespace


// #pragma mark - Journal


Journal::Journal()
	:
	fPages(1)
{
}


Status
Journal::FromPdf(std::shared_ptr<Document> pdf,
	std::unique_ptr<Journal>* _journal)
{
	if (pdf == nullptr || _journal == nullptr)
		return Status(kStatusBadValue);
	std::unique_ptr<Journal> journal(new Journal);
	journal->fPages.clear();
	int count = pdf->PageCount();
	for (int i = 0; i < count; i++) {
		JournalPage page;
		Status status = pdf->PageSize(i, &page.size);
		if (!status.Ok())
			return status;
		page.background.kind = kBackgroundPdf;
		page.background.pdfPage = i;
		journal->fPages.push_back(std::move(page));
		journal->fPdfRotations.push_back(pdf->PageRotation(i));
	}
	if (journal->fPages.empty())
		return Status(kStatusFormatError, "The document has no pages.");
	journal->fPdf = pdf;
	*_journal = std::move(journal);
	return Status();
}


void
Journal::SetModified(bool modified)
{
	fModified = modified;
	if (modified)
		fRevision++;
}


void
Journal::SyncWithPdf()
{
	if (fPdf == nullptr)
		return;
	int count = fPdf->PageCount();
	std::vector<int> rotations(count);
	for (int i = 0; i < count; i++) {
		rotations[i] = fPdf->PageRotation(i);
		// Pages we haven't seen yet (inserted through Engine.h) have
		// turned by nothing.
		if (i >= (int)fPdfRotations.size())
			fPdfRotations.push_back(rotations[i]);
	}

	bool changed = false;
	for (JournalPage& page : fPages) {
		int pdfPage = page.background.pdfPage;
		if (page.background.kind != kBackgroundPdf || pdfPage < 0
			|| pdfPage >= count)
			continue;
		int delta = NormaliseRotation(rotations[pdfPage]
			- fPdfRotations[pdfPage]);
		if (delta != 0) {
			RotateElements(page, delta);
			changed = true;
		}
		SizeF size;
		if (fPdf->PageSize(pdfPage, &size).Ok()
			&& (size.width != page.size.width
				|| size.height != page.size.height)) {
			page.size = size;
			changed = true;
		}
	}
	fPdfRotations = rotations;
	if (changed)
		SetModified();
}


// #pragma mark - Page operations


void
Journal::InsertPage(int index, int like)
{
	index = std::max(0, std::min(index, (int)fPages.size()));
	JournalPage page;
	if (like >= 0 && like < (int)fPages.size()) {
		page.size = fPages[like].size;
		// A page like a PDF or image page gets plain paper: the
		// background of an annotated page isn't paper to copy.
		if (fPages[like].background.kind == kBackgroundPaper)
			page.background = fPages[like].background;
	}
	fPages.insert(fPages.begin() + index, std::move(page));
	SetModified();
}


void
Journal::DeletePage(int index)
{
	// A journal always has a page.
	if (index < 0 || index >= (int)fPages.size() || fPages.size() == 1)
		return;
	fPages.erase(fPages.begin() + index);
	SetModified();
}


void
Journal::MovePage(int from, int to)
{
	int count = (int)fPages.size();
	if (from < 0 || from >= count || to < 0 || to >= count || from == to)
		return;
	JournalPage page = std::move(fPages[from]);
	fPages.erase(fPages.begin() + from);
	fPages.insert(fPages.begin() + to, std::move(page));
	SetModified();
}


Status
Journal::RotatePage(int index, int degrees)
{
	if (index < 0 || index >= (int)fPages.size() || degrees % 90 != 0)
		return Status(kStatusBadValue);
	degrees = NormaliseRotation(degrees);
	if (degrees == 0)
		return Status();
	JournalPage& page = fPages[index];
	int pdfPage = page.background.pdfPage;
	if (page.background.kind == kBackgroundPdf && fPdf != nullptr
		&& pdfPage >= 0 && pdfPage < fPdf->PageCount()) {
		// The PDF page turns; SyncWithPdf() then turns this page (and any
		// other page showing the same PDF page) with it.
		SyncWithPdf();
		Status status = fPdf->SetPageRotation(pdfPage,
			fPdf->PageRotation(pdfPage) + degrees);
		if (!status.Ok())
			return status;
		SyncWithPdf();
		return Status();
	}
	// shortcut: an image background is stretched to the turned page, not
	// turned; turn its pixels if scanned-image pages become common.
	RotateElements(page, degrees);
	if (degrees != 180)
		std::swap(page.size.width, page.size.height);
	SetModified();
	return Status();
}


}	// namespace pp
