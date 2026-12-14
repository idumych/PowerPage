/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_TOOL_BAR_H
#define POWERPAGE_TOOL_BAR_H

#include <GroupView.h>

#include <map>
#include <utility>
#include <vector>


class BBitmap;
class BButton;
class BPopUpMenu;


// A row of flat buttons with our own icons (Icons.h), optional labels and
// tooltips; tool buttons with a drop-down arrow beside them (Xournal++'s
// pen, eraser, selection and shape buttons) and colour swatches. Buttons
// are found again by their message's what, or by their icon name with
// Button().
class ToolBar : public BGroupView {
public:
								ToolBar();
	virtual						~ToolBar();

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			BButton*			AddButton(const char* icon, const char* label,
									const char* toolTip, uint32 what,
									bool toggle = false);
	// A toggle button and a narrow arrow beside it that opens menu (the
	// toolbar owns it; its items go to the window).
			BButton*			AddMenuButton(const char* icon,
									const char* toolTip, uint32 what,
									BPopUpMenu* menu);
	// A round swatch of colour (0xAARRGGBB), a toggle button named
	// "color <index>" that sends what with "color" added.
			BButton*			AddColor(int32 index, uint32 color,
									const char* toolTip, uint32 what);
			void				AddView(BView* view);
			void				AddSeparator();
			void				AddGlue();

			BButton*			Button(const char* name) const;
			void				SetEnabled(uint32 what, bool enabled);
			void				SetPressed(uint32 what, bool pressed);

	// A filled circle (or square) of colour, diameter pixels wide, centred
	// on a size x size transparent icon. The caller owns it.
	static	BBitmap*			SwatchIcon(uint32 color, int32 size,
									float diameter, bool round = true);

private:
			std::map<uint32, BButton*> fButtons;
			std::vector<std::pair<BButton*, BPopUpMenu*> > fMenus;
};


#endif	// POWERPAGE_TOOL_BAR_H
