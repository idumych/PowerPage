/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "App.h"

#include <Alert.h>
#include <Catalog.h>
#include <Entry.h>
#include <FilePanel.h>
#include <Mime.h>
#include <Path.h>
#include <Screen.h>

#include <algorithm>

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
const char* kXoppType = "application/x-xopp";
const char* kXojType = "application/x-xojpp";


// Haiku's MIME database has no journal types: install them, so that
// Tracker knows .xopp and .xoj files and opens them with PowerPage. Types
// already there (another app's) are left as they are.
static void
InstallFileTypes()
{
	const struct {
		const char*	type;
		const char*	extension;
		const char*	description;
	} kTypes[] = {
		{kXoppType, "xopp", B_TRANSLATE_MARK("Xournal++ journal")},
		{kXojType, "xoj", B_TRANSLATE_MARK("Xournal journal")},
	};
	for (const auto& entry : kTypes) {
		BMimeType type(entry.type);
		if (type.InitCheck() != B_OK || type.IsInstalled())
			continue;
		if (type.Install() != B_OK)
			continue;
		BMessage extensions;
		extensions.AddString("extensions", entry.extension);
		type.SetFileExtensions(&extensions);
		type.SetShortDescription(B_TRANSLATE_NOCOLLECT(entry.description));
		type.SetPreferredApp(kAppSignature);
	}
}


App::App()
	:
	BApplication(kAppSignature),
	fOpenPanel(NULL)
{
	Settings& settings = Settings::Get();
	settings.Lock();
	settings.Load();
	BRect frame = settings.WindowFrame;
	settings.Unlock();
	InstallFileTypes();

	// saved on a larger screen, or one no longer there
	BRect screen = BScreen().Frame();
	frame.right = frame.left + std::min(frame.Width(), screen.Width() - 20);
	frame.bottom = frame.top + std::min(frame.Height(), screen.Height() - 40);
	if (!frame.Intersects(screen.InsetByCopy(40, 40)))
		frame.OffsetTo(screen.left + 40, screen.top + 40);

	MainWindow* window = new MainWindow(frame);
	// a messenger: posting to a window that has quit is safe
	fWindow = BMessenger(window);
	window->Show();
}


App::~App()
{
	delete fOpenPanel;
}


void
App::ReadyToRun()
{
	// after the documents given on the command line or by Tracker
	fWindow.SendMessage(kMsgNewAtStart);
}


void
App::RefsReceived(BMessage* message)
{
	// the main window opens each in a tab
	fWindow.SendMessage(message);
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
			// Annotate PDF opens the same way: a PDF becomes a journal
			fOpenPanel->Window()->SetTitle(message->GetBool("pdf", false)
				? B_TRANSLATE("Annotate PDF") : B_TRANSLATE("Open"));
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
	about->AddDescription(B_TRANSLATE("Note-taking and PDF annotation, with "
		"text recognition and automatic straightening of scanned pages. "
		"Modelled on Xournal++ (a clean-room design); not affiliated with or "
		"endorsed by the Xournal++ project."));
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
