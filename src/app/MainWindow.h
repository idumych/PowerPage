/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_MAIN_WINDOW_H
#define POWERPAGE_MAIN_WINDOW_H

#include <Window.h>


class BStringView;


class MainWindow : public BWindow {
public:
								MainWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_Open(const entry_ref& ref);

			BStringView*		fStatus;
};


#endif	// POWERPAGE_MAIN_WINDOW_H
