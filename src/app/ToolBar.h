/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_TOOL_BAR_H
#define POWERPAGE_TOOL_BAR_H

#include <GroupView.h>

#include <map>


class BButton;


// A row of flat buttons with our own icons (Icons.h), optional labels and
// tooltips. Buttons are found again by their message's what.
class ToolBar : public BGroupView {
public:
								ToolBar();

			BButton*			AddButton(const char* icon, const char* label,
									const char* toolTip, uint32 what,
									bool toggle = false);
			void				AddSeparator();
			void				AddGlue();

			void				SetEnabled(uint32 what, bool enabled);
			void				SetPressed(uint32 what, bool pressed);
			void				SetTarget(BHandler* target);

private:
			std::map<uint32, BButton*> fButtons;
};


#endif	// POWERPAGE_TOOL_BAR_H
