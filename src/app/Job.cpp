/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

#include "Job.h"

#include <Button.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <StatusBar.h>
#include <Window.h>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>

#include "Constants.h"

#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Job"


static const uint32 kMsgProgress = 'JbPr';


namespace {


struct JobState {
	std::atomic<bool> cancelled{false};
};


class ProgressWindow : public BWindow {
public:
	ProgressWindow(const char* title, BWindow* parent,
			std::shared_ptr<JobState> state)
		:
		BWindow(BRect(0, 0, 360, 100), title, B_MODAL_WINDOW_LOOK,
			parent != NULL ? B_MODAL_SUBSET_WINDOW_FEEL : B_MODAL_APP_WINDOW_FEEL,
			B_NOT_ZOOMABLE | B_NOT_RESIZABLE | B_NOT_CLOSABLE
				| B_AUTO_UPDATE_SIZE_LIMITS | B_CLOSE_ON_ESCAPE),
		fState(state)
	{
		fBar = new BStatusBar("progress");
		fBar->SetText(B_TRANSLATE("Starting…"));
		fBar->SetExplicitMinSize(BSize(320, B_SIZE_UNSET));
		BButton* cancel = new BButton("cancel", B_TRANSLATE("Cancel"),
			new BMessage(kMsgJobCancel));
		BLayoutBuilder::Group<>(this, B_VERTICAL)
			.SetInsets(B_USE_WINDOW_SPACING)
			.Add(fBar)
			.AddGroup(B_HORIZONTAL)
				.AddGlue()
				.Add(cancel)
			.End();
		if (parent != NULL) {
			AddToSubset(parent);
			CenterIn(parent->Frame());
		} else
			CenterOnScreen();
	}

	virtual void MessageReceived(BMessage* message)
	{
		switch (message->what) {
			case kMsgProgress:
			{
				int32 done = message->GetInt32("done", 0);
				int32 total = std::max((int32)1, message->GetInt32("total", 1));
				fBar->SetMaxValue(total);
				fBar->Update(done - fBar->CurrentValue(),
					message->GetString("stage", ""));
				break;
			}
			case kMsgJobCancel:
			case B_CANCEL:
				fState->cancelled = true;
				fBar->SetText(B_TRANSLATE("Cancelling…"));
				break;
			default:
				BWindow::MessageReceived(message);
		}
	}

	virtual bool QuitRequested()
	{
		// Escape (B_CLOSE_ON_ESCAPE) cancels; the job closes the window
		fState->cancelled = true;
		return false;
	}

private:
	std::shared_ptr<JobState> fState;
	BStatusBar* fBar;
};


}	// namespace


void
RunJob(const char* title, BWindow* parent, BMessenger target,
	const BMessage& done, JobWork work)
{
	std::shared_ptr<JobState> state(new JobState);
	BMessenger progress;
	if (title != NULL) {
		ProgressWindow* window = new ProgressWindow(title, parent, state);
		window->Show();
		progress = BMessenger(window);
	}

	std::thread([=]() {
		auto last = std::chrono::steady_clock::now()
			- std::chrono::seconds(1);
		pp::ProgressFunc report = [&](int doneCount, int total,
				const std::string& stage) {
			auto now = std::chrono::steady_clock::now();
			if (progress.IsValid() && (now - last
					> std::chrono::milliseconds(100) || doneCount == total)) {
				last = now;
				BMessage message(kMsgProgress);
				message.AddInt32("done", doneCount);
				message.AddInt32("total", total);
				message.AddString("stage", stage.c_str());
				progress.SendMessage(&message);
			}
			return !state->cancelled.load();
		};
		pp::Status status = work(report);

		// only the job closes its progress window, so it is still there
		BLooper* looper = NULL;
		progress.Target(&looper);
		if (looper != NULL && looper->Lock())
			looper->Quit();
		BMessage message(done);
		message.AddInt32("status", status.Code());
		message.AddString("message", status.Message().c_str());
		target.SendMessage(&message);
	}).detach();
}
