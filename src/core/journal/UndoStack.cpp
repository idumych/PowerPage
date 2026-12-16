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
	// changed outside the history (or never saved): this is not the saved
	// state, so coming back here must leave the journal modified
	if (fNext == fSaved && journal.IsModified())
		fSaved = kNotSaved;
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
	Begin(journal, {}, label);
	fPending.structural = true;
	fPending.before = journal.Pages();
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
	// the saved state was undone and replaced: no step leads back to it
	if (fSaved != kNotSaved && fSaved > fNext)
		fSaved = kNotSaved;
	fSteps.resize(fNext);
	fSteps.push_back(std::move(fPending));
	fPending = Step();
	if (limit > 0 && fSteps.size() > limit) {
		size_t dropped = fSteps.size() - limit;
		fSteps.erase(fSteps.begin(), fSteps.begin() + dropped);
		fSaved = fSaved != kNotSaved && fSaved >= dropped
			? fSaved - dropped : kNotSaved;
	}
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
	return CanUndo() ? "Undo " + fSteps[fNext - 1].label : "";
}


std::string
UndoStack::RedoLabel() const
{
	return CanRedo() ? "Redo " + fSteps[fNext].label : "";
}


namespace {


std::vector<int>
Restore(Journal& journal, bool structural, const std::vector<int>& pages,
	const std::vector<JournalPage>& snapshot, bool saved)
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
	journal.SetModified(!saved);
	return changed;
}


}	// namespace


std::vector<int>
UndoStack::Undo(Journal& journal, bool* _structural)
{
	if (!CanUndo())
		return {};
	const Step& step = fSteps[--fNext];
	if (_structural != nullptr)
		*_structural = step.structural;
	return Restore(journal, step.structural, step.pages, step.before,
		fNext == fSaved);
}


std::vector<int>
UndoStack::Redo(Journal& journal, bool* _structural)
{
	if (!CanRedo())
		return {};
	const Step& step = fSteps[fNext++];
	if (_structural != nullptr)
		*_structural = step.structural;
	return Restore(journal, step.structural, step.pages, step.after,
		fNext == fSaved);
}


void
UndoStack::SetSaved()
{
	fSaved = fNext;
}


void
UndoStack::Clear()
{
	fSteps.clear();
	fNext = 0;
	// what the journal was when saved is gone with the steps
	fSaved = kNotSaved;
	fPending = Step();
	fHavePending = false;
}


}	// namespace pp
