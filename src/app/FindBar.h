/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_FIND_BAR_H
#define POWERPAGE_FIND_BAR_H

#include <GroupView.h>


class BCheckBox;
class BStringView;
class BTextControl;


// Edit > Find…: a bar above the pages. Searches the document's text,
// including the text recognised by OCR. Enter finds the next match.
class FindBar : public BGroupView {
public:
								FindBar();

	virtual	void				AttachedToWindow();

			const char*			Text() const;
			bool				CaseSensitive() const;
			void				SetResult(const char* text);
			void				Focus();

private:
			BTextControl*		fText;
			BCheckBox*			fCase;
			BStringView*		fResult;
};


#endif	// POWERPAGE_FIND_BAR_H
