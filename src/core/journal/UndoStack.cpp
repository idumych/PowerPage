/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// Undo history of page snapshots.
//
// Clean-room: from Xournal++'s user documentation only.

#include "Journal.h"


namespace pp {


void
UndoStack::Begin(const Journal& journal, const std::vector<int>& pages,
	const std::string& label)
{
	fPending = Step();
	fPending.label = label;
	const std::vector<JournalPage>& all = journal.Pages();
	for (int page : pages) {
		if (page < 0 || page >= (int)all.size())
			continue;
		fPending.pages.push_back(page);
		fPending.before.push_back(all[page]);
	}
	fHavePending = true;
}


void
UndoStack::BeginStructural(const Journal& journal, const std::string& label)
{
	fPending = Step();
	fPending.label = label;
	fPending.structural = true;
	fPending.before = journal.Pages();
	fHavePending = true;
}


void
UndoStack::Commit(const Journal& journal)
{
	if (!fHavePending)
		return;
	fHavePending = false;
	const std::vector<JournalPage>& all = journal.Pages();
	if (fPending.structural)
		fPending.after = all;
	else {
		for (int page : fPending.pages) {
			if (page < (int)all.size())
				fPending.after.push_back(all[page]);
			else
				fPending.after.push_back(JournalPage());
		}
	}
	fSteps.resize(fNext);
	fSteps.push_back(std::move(fPending));
	fPending = Step();
	if (limit > 0 && fSteps.size() > limit)
		fSteps.erase(fSteps.begin(), fSteps.end() - limit);
	fNext = fSteps.size();
}


bool
UndoStack::CanUndo() const
{
	return fNext > 0;
}


bool
UndoStack::CanRedo() const
{
	return fNext < fSteps.size();
}


std::string
UndoStack::UndoLabel() const
{
	return CanUndo() ? "Undo " + fSteps[fNext - 1].label : "Undo";
}


std::string
UndoStack::RedoLabel() const
{
	return CanRedo() ? "Redo " + fSteps[fNext].label : "Redo";
}


namespace {


std::vector<int>
Restore(Journal& journal, bool structural, const std::vector<int>& pages,
	const std::vector<JournalPage>& snapshot)
{
	std::vector<JournalPage>& all = journal.Pages();
	std::vector<int> changed;
	if (structural) {
		all = snapshot;
		for (int i = 0; i < (int)all.size(); i++)
			changed.push_back(i);
	} else {
		for (size_t k = 0; k < pages.size(); k++) {
			if (pages[k] >= (int)all.size())
				continue;
			all[pages[k]] = snapshot[k];
			changed.push_back(pages[k]);
		}
	}
	journal.SetModified();
	return changed;
}


}	// namespace


std::vector<int>
UndoStack::Undo(Journal& journal)
{
	if (!CanUndo())
		return {};
	const Step& step = fSteps[--fNext];
	return Restore(journal, step.structural, step.pages, step.before);
}


std::vector<int>
UndoStack::Redo(Journal& journal)
{
	if (!CanRedo())
		return {};
	const Step& step = fSteps[fNext++];
	return Restore(journal, step.structural, step.pages, step.after);
}


void
UndoStack::Clear()
{
	fSteps.clear();
	fNext = 0;
	fPending = Step();
	fHavePending = false;
}


}	// namespace pp
