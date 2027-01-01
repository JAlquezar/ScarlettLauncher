// SPDX-License-Identifier: Apache-2.0
// What the scripts need from the pages and from the keyboard. The checks use an invented one.
#pragma once

#include "NuiFocus.h"
#include "NuiPlace.h"
#include "ScriptPackage.h"

#include <utility>

namespace scarlett::nui {

/// A page called its resource: https://<resource>/<name>.
struct PageCall {
    int64_t number = 0;
    std::string resource, name, method, body;
    std::vector<std::pair<std::string, std::string>> headers;
};

}  // namespace scarlett::nui

namespace scarlett::script {

/// Besides the keys of Windows, from 1 to 255.
constexpr int kPadCode = 0x100, kPadLeftTrigger = 0x110, kPadRightTrigger = 0x111, kWheelUp = 0x120, kWheelDown = 0x121, kCodes = 0x122;

/// How many pages can be on the objects of the world at once.
constexpr int kBoardPlaces = 4;

struct PageLink {
    virtual ~PageLink() = default;
    virtual void OpenPage(const std::string& resource, const std::string& page, std::shared_ptr<const Package> package) = 0;
    virtual void ClosePage(const std::string& resource) = 0;
    virtual void SayToPage(const std::string& resource, const std::string& json) = 0;
    virtual void AnswerPage(int64_t number, int status, const std::string& headers, const std::string& body) = 0;
    virtual void PageLayer(const std::string& resource, int layer) = 0;
    /// What the pages hold from now on. It is asked for once for each change.
    virtual void HoldInput(const nui::Hold& hold) = 0;
    /// The player used the emergency key since the last time.
    virtual bool TakeReleased() = 0;
    virtual std::vector<nui::PageCall> TakeCalls() = 0;
    /// The scripts of a server end: nothing of its pages stays.
    virtual void PageSession(const std::string& server) = 0;
    /// The server asked for the pages in a window, never inside the frame of the game.
    virtual void PagesInWindow(bool) {}
    /// Whether a page that shows nothing may stop painting, and gives the control back if it had it.
    virtual void PagesMayRest(bool) {}
    /// Whether there is a picture of the pages to be seen. Not while their process starts, nor when it ended.
    virtual bool PagesDrawn() { return true; }
    /// What the pages draw in that place goes to the screen of the phone of the game, with the mouse. Why not, or nothing if it will.
    virtual std::string PutInPhone(const nui::Place&) { return "there are no pages"; }
    virtual void OutOfPhone() {}
    /// The keys that the player has for going back and for choosing in the phone, as they are written.
    virtual std::pair<std::string, std::string> PhoneKeyNames() { return {"R", "ENTER"}; }

    /// ScriptWorldBoards.h: the pages of the objects of the world, each one in a place from 0. Open gives the measures of the texture that its
    /// object needs; a page that was there before goes. Only the ones that somebody can see are drawn.
    struct BoardNow { bool loaded = false; uint32_t copies = 0; std::string state; };
    virtual std::pair<int, int> OpenBoard(int, const std::string& /*resource*/, const std::string& /*page*/, std::shared_ptr<const Package>, int /*wide*/, int /*high*/) { return {}; }
    virtual void CloseBoard(int) {}
    virtual void SayToBoard(int, const std::string& /*json*/) {}
    virtual void TouchBoard(int, uint32_t /*message of the mouse*/, uint32_t /*buttons*/, uint32_t /*data*/, double /*x*/, double /*y*/) {}
    virtual void ShowBoard(int, bool) {}
    virtual BoardNow Board(int) { return {}; }

    /// The loading screen of the server. How many of its resources already run here, in each change.
    virtual void LoadingState(bool, int, int) {}
    virtual bool LoadingShown() { return false; }
    virtual bool SayToLoading(const std::string&) { return false; }
    /// Of one resource, or of any with "". An automatic one ends when the scripts say it; a manual one, only when its own function is called.
    virtual void EndLoading(const std::string&, bool /*unlessManual*/) {}

    /// Whether a key is down now, and whether the keys are for the game: it is in front, and neither a page nor the chat has them.
    virtual bool KeyDown(int code) = 0;
    virtual bool KeysForGame() = 0;
    virtual bool PointerAt(int& x, int& y) = 0;
    virtual void MovePointer(double x, double y) = 0;
};

}  // namespace scarlett::script
