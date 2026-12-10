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


class BCardLayout;
class BFilePanel;
class BMenu;
class BMenuBar;
class BMenuItem;
class DocumentView;
class FindBar;
class StatusView;
class TabBar;
class ToolBar;


// The one main window: menu bar, toolbar, document tabs, find bar, the
// open documents (one DocumentView each, in a card layout) and the status
// bar. Commands go to the active document.
class MainWindow : public BWindow {
public:
								MainWindow(BRect frame);
	virtual						~MainWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
	virtual	void				MenusBeginning();

private:
			BMenuBar*			_BuildMenuBar();
			ToolBar*			_BuildToolBar();
			BMenuItem*			_Item(BMenu* menu, const char* label,
									uint32 what, char shortcut = 0,
									uint32 modifiers = 0);

			DocumentView*		_Active() const;
			void				_OpenRefs(BMessage* message);
			void				_Open(const entry_ref& ref);
			void				_NewFromImages(
									const std::vector<entry_ref>& refs);
			void				_AddDocument(DocumentView* view);
			void				_Select(int32 index);
			bool				_Close(int32 index);
			bool				_ConfirmClose(DocumentView* view);
			void				_ShowSavePanel();
			void				_ShowImagesPanel(uint32 what);
			void				_HandleDrop(BMessage* message);
			void				_UpdateTitle();
			void				_UpdateStatus();
			void				_UpdateTools();
			void				_ShowFind(bool show);
			void				_Find(bool backwards);

			BMenuBar*			fMenuBar;
			ToolBar*			fToolBar;
			TabBar*				fTabBar;
			FindBar*			fFindBar;
			BCardLayout*		fCards;
			BView*				fEmptyView;
			StatusView*			fStatus;
			std::vector<DocumentView*> fDocuments;
			int32				fActive;
			int32				fTool;
			BString				fLastFind;
			bool				fLastFindCase;

			BFilePanel*			fSavePanel;
			BFilePanel*			fImagesPanel;
			BMenu*				fRecentMenu;
};


#endif	// POWERPAGE_MAIN_WINDOW_H
