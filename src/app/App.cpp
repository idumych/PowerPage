/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "App.h"

#include <Alert.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Path.h>

#if __has_include(<AboutWindow.h>)
#	include <AboutWindow.h>
#else
#	include <private/interface/AboutWindow.h>
#endif

#include "Constants.h"
#include "Engine.h"
#include "MainWindow.h"
#include "Settings.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "App"


const char* kAppSignature = "application/x-vnd.idumych-PowerPage";
const char* kAppName = "PowerPage";


App::App()
	:
	BApplication(kAppSignature),
	fWindow(NULL),
	fOpenPanel(NULL)
{
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.Load();
	BRect frame = settings.WindowFrame;
	settings.Unlock();
	fWindow = new MainWindow(frame);
}


App::~App()
{
	delete fOpenPanel;
}


void
App::ReadyToRun()
{
	fWindow->Show();
}


void
App::RefsReceived(BMessage* message)
{
	// the main window opens each in a tab (as kMsgOpen: Hokku's BWindow
	// doesn't pass B_REFS_RECEIVED on to MessageReceived)
	BMessage open(*message);
	open.what = kMsgOpen;
	fWindow->PostMessage(&open);
}


void
App::ArgvReceived(int32 argc, char** argv)
{
	BMessage refs(B_REFS_RECEIVED);
	const char* cwd = NULL;
	if (CurrentMessage() != NULL)
		CurrentMessage()->FindString("cwd", &cwd);
	for (int32 i = 1; i < argc; i++) {
		BPath path;
		if (argv[i][0] == '/' || cwd == NULL)
			path.SetTo(argv[i]);
		else
			path.SetTo(cwd, argv[i]);
		entry_ref ref;
		BEntry entry(path.Path());
		if (entry.Exists() && entry.GetRef(&ref) == B_OK)
			refs.AddRef("refs", &ref);
		else {
			BString text;
			text.SetToFormat(B_TRANSLATE("\"%s\" could not be found."),
				path.Path());
			(new BAlert(B_TRANSLATE("Open"), text, B_TRANSLATE("OK"), NULL,
				NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT))->Go(NULL);
		}
	}
	if (refs.HasRef("refs"))
		RefsReceived(&refs);
}


void
App::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgOpenPanel:
		{
			if (fOpenPanel == NULL) {
				fOpenPanel = new BFilePanel(B_OPEN_PANEL, NULL, NULL, 0, true,
					NULL, NULL, false, true);
				Settings& settings = Settings::Get();
				settings.Lock();
				BString folder = settings.LastFolder;
				settings.Unlock();
				if (!folder.IsEmpty())
					fOpenPanel->SetPanelDirectory(folder.String());
			}
			fOpenPanel->Window()->SetTitle(B_TRANSLATE("Open"));
			fOpenPanel->Show();
			break;
		}
		default:
			BApplication::MessageReceived(message);
	}
}


void
App::AboutRequested()
{
	BAboutWindow* about = new BAboutWindow(kAppName, kAppSignature);
	about->AddDescription(B_TRANSLATE("A PDF editor with text recognition "
		"and automatic straightening of scanned pages. Modelled on PDF-XChange "
		"Editor; not affiliated with Tracker Software."));
	about->AddCopyright(2026, "Ian Dumych");
	BString engine = B_TRANSLATE("Engine: %engine%");
	engine.ReplaceFirst("%engine%", pp::EngineDescription().c_str());
	about->AddText(engine.String());
	about->AddExtraInfo(B_TRANSLATE("PowerPage's own code is under the MIT "
		"licence. The built application links MuPDF and is therefore "
		"distributed under the GNU Affero General Public License 3.0."));
	about->Show();
}


int
main()
{
	App app;
	app.Run();
	return 0;
}
