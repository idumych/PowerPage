/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_APP_H
#define POWERPAGE_APP_H

#include <Application.h>
#include <Messenger.h>


class BFilePanel;


class App : public BApplication {
public:
								App();
	virtual						~App();

	virtual	void				ReadyToRun();
	virtual	void				RefsReceived(BMessage* message);
	virtual	void				ArgvReceived(int32 argc, char** argv);
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AboutRequested();

private:
			BMessenger			fWindow;
			BFilePanel*			fOpenPanel;
};


#endif	// POWERPAGE_APP_H
