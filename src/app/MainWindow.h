/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */
#ifndef POWERPAGE_MAIN_WINDOW_H
#define POWERPAGE_MAIN_WINDOW_H

#include <Entry.h>
#include <String.h>
#include <Window.h>

#include <vector>

#include "JournalView.h"


class BCardLayout;
class BFilePanel;
class BGroupView;
class BMenu;
class BMenuBar;
class BMenuItem;
class DocumentView;
class FindBar;
class StatusView;
class TabBar;
class ToolBar;


// The one main window, laid out as Xournal++'s: menu bar, two toolbar
// rows, PowerPage's document tabs, the find bar, the open journals (one
// DocumentView each, in a card layout) and the status bar. Keeps the tool
// settings, which every journal shares, and sends commands to the active
// journal.
class MainWindow : public BWindow {
public:
								MainWindow(BRect frame);
	virtual						~MainWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
	virtual	void				MenusBeginning();

private:
			BMenuBar*			_BuildMenuBar();
			void				_BuildToolBars();
			BMenuItem*			_Item(BMenu* menu, const char* label,
									uint32 what, char shortcut = 0,
									uint32 modifiers = 0);
			BMenuItem*			_ToolItem(BMenu* menu, const char* label,
									int32 tool, char shortcut = 0);
			void				_AddWidthItems(BMenu* menu, int32 tool);
			void				_AddLineStyleItems(BMenu* menu);
			void				_AddAssistItems(BMenu* menu, bool shortcuts);
			void				_UpdateMenu(BMenu* menu);

			DocumentView*		_Active() const;
			void				_OpenRefs(BMessage* message);
			void				_Open(const entry_ref& ref);
			void				_NewJournal();
			void				_NewFromImages(
									const std::vector<entry_ref>& refs);
			void				_AddDocument(DocumentView* view);
			void				_Select(int32 index);
			bool				_Close(int32 index);
			bool				_ConfirmClose(DocumentView* view);
			DocumentView*		_PanelDocument(BMessage* message) const;
			void				_ShowSavePanel(DocumentView* document);
			void				_ShowExportPanel(DocumentView* document);
			void				_ShowImagesPanel();
			void				_HandleDrop(BMessage* message);
			void				_SetFullscreen(bool fullscreen);
			void				_UpdateTitle();
			void				_UpdateStatus();
			void				_UpdateTools();
			void				_ShowFind(bool show);
			void				_Find(bool backwards);

	// Tools: what each journal's canvas gets, from the settings
			ToolSettings		_ToolSettings() const;
			void				_ToolsChanged();
			bool				_ToolMessage(BMessage* message);

			BMenuBar*			fMenuBar;
			BGroupView*			fToolBars;
			ToolBar*			fFileBar;
			ToolBar*			fToolBar;
			TabBar*				fTabBar;
			FindBar*			fFindBar;
			BCardLayout*		fCards;
			BView*				fEmptyView;
			StatusView*			fStatus;
			std::vector<DocumentView*> fDocuments;
			int32				fActive;
			int32				fLastSelectTool;
			BString				fLastFind;
			bool				fLastFindCase;
			bool				fFullscreen;
			BRect				fNormalFrame;

			BMenuItem*			fUndoItem;
			BMenuItem*			fRedoItem;
			std::vector<BMenu*>	fToolMenus;		// the toolbar's drop-downs

			BFilePanel*			fSavePanel;
			BFilePanel*			fExportPanel;
			BFilePanel*			fImagesPanel;
			BMenu*				fRecentMenu;
};


#endif	// POWERPAGE_MAIN_WINDOW_H
