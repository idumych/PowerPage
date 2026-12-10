/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_CONSTANTS_H
#define POWERPAGE_CONSTANTS_H

#include <SupportDefs.h>


extern const char* kAppSignature;
extern const char* kAppName;

// Messages
enum {
	kMsgOpen			= 'Open',
	kMsgOpenPanel		= 'OpPn',
	kMsgCloseTab		= 'ClTb',
};


#endif	// POWERPAGE_CONSTANTS_H
