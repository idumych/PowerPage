/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_JOB_H
#define POWERPAGE_JOB_H

#include <Message.h>
#include <Messenger.h>

#include <functional>

#include "Engine.h"


class BWindow;


typedef std::function<pp::Status(pp::ProgressFunc progress)> JobWork;


// Runs work on its own thread, never on a window's. With a title, a
// progress window (modal to parent) shows its progress and lets the user
// cancel. When it ends, done is sent to target with "status" (int32
// StatusCode) and "message" (string) added.
void RunJob(const char* title, BWindow* parent, BMessenger target,
	const BMessage& done, JobWork work);


#endif	// POWERPAGE_JOB_H
