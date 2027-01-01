// SPDX-License-Identifier: Apache-2.0
// The panel inside of the game: the servers, the settings, the keys and the console, in one page of the plugin. Only the launcher can
// enter a server, so what the page says about servers goes to it and its answers come back. The settings work at once and without it.
#pragma once

#include "NativeI18n.h"
#include "PadReports.h"
#include "PanelChoices.h"
#include "PanelConsole.h"
#include "PanelFiles.h"
#include "ScriptKeys.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace scarlett::panel {

/// Where its page is drawn. The checks use an invented one.
struct Screen {
    virtual ~Screen() = default;
    /// It has the keyboard and the mouse while it is open, before any page of a server.
    virtual void OpenOwn(std::shared_ptr<const script::Package> package, const std::string& page, const std::string& data) = 0;
    virtual void CloseOwn() = 0;
    virtual void SayOwn(const std::string& json) = 0;
    virtual void AnswerOwn(int64_t number, const std::string& json) = 0;
    virtual std::vector<nui::PageCall> TakeOwnCalls() = 0;
    /// It is not there any more: the player used the emergency key, or the pages of another server took its place.
    virtual bool TakeOwnGone() = 0;
};

/// The settings that are of the launcher, with the names of the session file. The rest of that file is not touched here.
inline constexpr const char* kSettings[] = {"keyChat", "keyScoreboard", "keyCharacter", "keyShop", "keyVoicePtt", "keyVoiceRadio", "keyMenu", "padChat", "padScoreboard", "padCharacter", "padShop", "padVoice",
    "voiceEnabled", "voicePushToTalk", "voiceVolume", "voiceRangeMeters", "homeGuard", "returnsAlone", "askDownload", "pingServers", "streamerPrivacy", "language", "textSize"};

struct ScriptKey { std::string command, label, key; };
struct Microphone { std::string id, name; bool chosen = false; };
struct Heard { bool launcher = false; std::string text; };

class Panel {
public:
    static constexpr uint64_t kAskMs = 1000, kAskBusyMs = 300, kAskClosedMs = 15000, kWaitingMs = 3000, kShowMs = 200, kLevelMs = 90;
    static constexpr uint64_t kSlowMs = 800, kBlankMs = 20000;  // without a sign of the page: it is not going to come
    static constexpr uint64_t kFirstKeyMs = 10000;  // until then, the key of the settings may still be on its way
    static constexpr size_t kMaxOrder = 16 << 10;
    static constexpr const char* kKey = "F1";

    /// What it needs from the rest of the plugin.
    struct Plugin {
        std::wstring directory;
        std::string version;
        Reader files;
        std::function<void(const std::string&)> log, tell;  // tell: on the screen of the player
        std::function<bool()> may;                          // the game is in front, and nothing of ours has the keys
        std::function<bool(int)> down;
        std::function<bool(std::string)> ask;               // to the launcher. False when it has too much waiting
        std::function<std::vector<Heard>()> heard;
        std::function<std::string()> server;                // its name, or nothing when the player is not in one
        std::function<std::vector<ScriptKey>()> keys;
        std::function<void(const std::string&, const std::string&)> bind;
        std::function<void(const std::string&)> run;
        std::function<std::vector<Microphone>()> microphones;
        std::function<void(const std::string&)> choose;
        std::function<bool()> clean;
        std::function<bool(bool)> setClean;
        std::function<float()> level;
        // The steering wheel: what there is ("off", or nothing without one), how it is being moved, and what the page asks for.
        std::function<std::string()> wheel, wheelMoves;
        std::function<void(const std::string&, const std::string&)> toWheel;
    };

    explicit Panel(Screen& screen) : screen_(screen) {}
    ~Panel() { if (thread_.joinable()) thread_.detach(); }  // when the process ends, its thread is already gone

    /// Without a thread, the checks call Turn.
    void Open(Plugin plugin, bool thread = true) {
        if (ready_) return;
        plugin_ = std::move(plugin);
        store_.Open(plugin_.directory + L"\\script_cache", nullptr);
        choices_.Open(plugin_.directory);
        { std::lock_guard<std::mutex> lock(mu_); base_ = choices_.Waiting(); }
        ready_ = true;
        if (thread) thread_ = std::thread([this] { while (!stop_) { Turn(GetTickCount64()); Sleep(shown_ ? 16 : 30); } });
    }
    void Stop() { stop_ = true; if (thread_.joinable()) thread_.join(); }

    // ---- Any thread.

    Console& Lines() { return console_; }
    /// What the session of now says. What the player changed since then is over it.
    void Base(const Values& values) {
        std::lock_guard<std::mutex> lock(mu_);
        for (const auto& kv : values) base_[kv.first] = kv.second;
        for (const auto& kv : choices_.Waiting()) base_[kv.first] = kv.second;
        known_ = true;
    }
    Values Waiting() const { return choices_.Waiting(); }
    bool Set(const std::string& name, const std::string& value) {
        if (!choices_.Set(name, value)) return false;
        std::lock_guard<std::mutex> lock(mu_);
        base_[name] = value;
        return true;
    }
    std::string Get(const std::string& name, const std::string& otherwise = "") const {
        std::lock_guard<std::mutex> lock(mu_);
        const auto it = base_.find(name);
        return it == base_.end() || it->second.empty() ? otherwise : it->second;
    }
    std::string KeyName() const { return Get("keyMenu", kKey); }
    bool Shown() const { return shown_; }
    /// servers, settings, keys or console. Another name is the one where it was the last time.
    void Show(const std::string& tab) { std::lock_guard<std::mutex> lock(mu_); wantedTab_ = IsTab(tab) ? tab : tab_; want_ = Want::Show; }
    void Hide() { std::lock_guard<std::mutex> lock(mu_); want_ = Want::Hide; }

    /// "/menu", with a part of it, or to turn its key on and off.
    bool Order(const std::string& line) {
        if (line != "/menu" && line.rfind("/menu ", 0) != 0) return false;
        std::string what = line.size() > 6 ? line.substr(6) : "";
        what.erase(std::remove(what.begin(), what.end(), ' '), what.end());
        if (what == "off" || what == "on") {
            Set("keyMenu", what == "on" ? kKey : "NONE");
            plugin_.tell(what == "on" ? std::string(i18n::Tr("The menu opens with ", "El men\xC3\xBA se abre con ")) + kKey
                                      : i18n::Tr("The menu has no key now. /menu opens it, and /menu on gives the key back", "El men\xC3\xBA ya no tiene tecla. /menu lo abre, y /menu on le devuelve la tecla"));
        } else Show(what);
        return true;
    }

    // ---- Its thread.

    void Turn(uint64_t now) {
        now_ = now;
        if (began_ == 0) began_ = now;
        if (screen_.TakeOwnGone()) Gone();
        for (const nui::PageCall& c : screen_.TakeOwnCalls()) { Hear(c); screen_.AnswerOwn(c.number, "{}"); }
        for (const Heard& h : plugin_.heard()) FromLauncher(h);
        Watch();
        AskLauncher();
        if (shown_) Draw();
    }

private:
    enum class Want { Nothing, Show, Hide };

    static bool IsTab(const std::string& s) { return s == "servers" || s == "settings" || s == "keys" || s == "console"; }

    void Watch() {
        Want want = Want::Nothing;
        {
            std::lock_guard<std::mutex> lock(mu_);
            want = std::exchange(want_, Want::Nothing);
            if (want == Want::Show) tab_ = wantedTab_;
        }
        const int code = Code(KeyName());
        const bool down = code > 0 && plugin_.down(code), pressed = down && !down_;
        down_ = down;
        if (pressed && !shown_ && (known_ || now_ - began_ > kFirstKeyMs) && plugin_.may()) want = Want::Show;
        // While they write it may be a letter like the others, and while they choose a key it is the one that they choose.
        else if (pressed && shown_ && (typing_ == 0 || (typing_ == 1 && code >= VK_F1 && code <= VK_F24))) want = Want::Hide;
        if (want == Want::Show && !shown_) Begin();
        else if (want == Want::Show) { said_.clear(); }
        else if (want == Want::Hide && shown_) { screen_.CloseOwn(); Gone(); }
        if (shown_ && !alive_ && !told_ && now_ - openedAt_ > kSlowMs) { told_ = true; plugin_.tell(i18n::Tr("Opening the menu...", "Abriendo el men\xC3\xBA...")); }
        if (shown_ && !alive_ && now_ - openedAt_ > kBlankMs) {
            screen_.CloseOwn();
            Gone();
            plugin_.tell(i18n::Tr("The menu could not be drawn. The launcher says what is missing in Settings", "No se ha podido dibujar el men\xC3\xBA. El launcher dice qu\xC3\xA9 falta en Ajustes"));
            plugin_.log("[panel] WARNING its page did not come in " + std::to_string(kBlankMs / 1000) + " seconds");
        }
    }

    static int Code(const std::string& name) { return name == "NONE" ? 0 : name == "TILDE" ? VK_OEM_3 : script::KeyCode(name); }

    void Begin() {
        const auto package = Pack(store_, plugin_.files);
        if (!package) { plugin_.log("[panel] WARNING its files could not be written"); return; }
        shown_ = true;
        alive_ = told_ = false;
        typing_ = 0;
        openedAt_ = now_;
        seenList_ = 0;
        seenLine_ = 0;
        askedAt_ = 0;
        said_.clear();
        microphonesTold_ = false;
        screen_.OpenOwn(package, kPage, "{\"language\":\"" + std::string(i18n::Code()) + "\"}");
    }
    void Gone() { shown_ = alive_ = false; typing_ = 0; }

    void Hear(const nui::PageCall& c) {
        const size_t cut = c.name.find('/');
        const std::string what = c.name.substr(0, cut), which = cut == std::string::npos ? "" : c.name.substr(cut + 1);
        if (what == "ready") { alive_ = true; seenList_ = 0; seenLine_ = 0; askedAt_ = 0; microphonesTold_ = false; said_.clear(); }
        else if (what == "tab" && IsTab(c.body)) { { std::lock_guard<std::mutex> lock(mu_); tab_ = c.body; } askedAt_ = 0; said_.clear(); }
        else if (what == "close") Hide();
        else if (what == "typing") typing_ = std::atoi(c.body.c_str());
        else if (what == "set") {
            if (!Set(which, c.body)) return;
            if (which == "language") i18n::SetLanguageFromCode(c.body);
            said_.clear();
            SendChoices();
        }
        else if (what == "bind") plugin_.bind(which, c.body);
        else if (what == "run") { if (!c.body.empty() && c.body.size() <= 512) { console_.Push("> " + c.body, "told"); plugin_.run(c.body[0] == '/' ? c.body : "/" + c.body); } }
        else if (what == "microphones") microphonesTold_ = false;
        else if (what == "microphone") { plugin_.choose(c.body); microphonesTold_ = false; }
        else if (what == "clean") { if (!plugin_.setClean(c.body == "1") && c.body == "1") plugin_.tell(i18n::Tr("This copy of scarlett_opus.dll cannot take the noise away. Update the launcher", "Esta copia de scarlett_opus.dll no sabe quitar el ruido. Actualiza el launcher")); said_.clear(); }
        else if (what == "wheel") { if (plugin_.toWheel && c.body.size() <= 16) plugin_.toWheel(which, c.body); said_.clear(); }
        else if (what == "launcher") ToLauncher(c.body);
    }

    // ---- The launcher.

    /// The page writes the order, and here goes which game it is of.
    void ToLauncher(const std::string& order) {
        if (order.size() < 3 || order.size() > kMaxOrder || order.front() != '{' || order.find('\n') != std::string::npos) return;
        Ask("{\"mods\":" + Quote(Folder()) + ",\"seen\":" + std::to_string(seenList_) + "," + order.substr(1));
        askedAt_ = now_;
    }
    std::string Folder() const {
        const int n = WideCharToMultiByte(CP_UTF8, 0, plugin_.directory.c_str(), -1, nullptr, 0, nullptr, nullptr);
        std::string out(n > 0 ? size_t(n) - 1 : 0, '\0');
        if (!out.empty()) WideCharToMultiByte(CP_UTF8, 0, plugin_.directory.c_str(), -1, out.data(), n, nullptr, nullptr);
        return out;
    }
    void Ask(std::string order) { if (plugin_.ask(std::move(order))) ++asked_; }
    void SendChoices() {
        sent_ = choices_.Waiting();
        if (sent_.empty()) return;
        sentAt_ = now_;
        Ask("{\"do\":\"set\",\"seen\":-1,\"values\":" + Object(sent_) + "}");
    }
    void AskLauncher() {
        if (asked_ > 0) return;
        if (!choices_.Waiting().empty() && now_ - sentAt_ > kWaitingMs) { SendChoices(); return; }
        const bool servers = shown_ && Tab() == "servers";
        const uint64_t every = !shown_ ? kAskClosedMs : entering_ ? kAskBusyMs : servers ? kAskMs : kWaitingMs;
        // Inside of a server the session already says everything that is needed with the panel closed.
        if ((askedAt_ != 0 && now_ - askedAt_ < every) || (!shown_ && !plugin_.server().empty())) return;
        askedAt_ = now_;
        Ask("{\"do\":\"state\",\"seen\":" + std::to_string(servers ? seenList_ : -1) + "}");
    }
    void FromLauncher(const Heard& h) {
        if (asked_ > 0) --asked_;
        launcher_ = h.launcher;
        everHeard_ = true;
        if (!h.launcher) { entering_ = false; return; }
        if (const Values took = ReadValues(h.text, "took"); !took.empty()) choices_.Taken(sent_, took);
        if (const Values now = ReadValues(h.text, "settings"); !now.empty()) {
            Base(now);
            if (plugin_.server().empty()) i18n::SetLanguageFromCode(Get("language"));
        }
        const std::string phase = ReadOne(h.text, "phase");
        entering_ = !phase.empty() && phase != "failed";
        if (!shown_ || !alive_ || h.text.size() <= 2) return;
        if (h.text.find("\"list\":[") != std::string::npos) seenList_ = std::atoi(ReadOne(h.text, "number").c_str());
        screen_.SayOwn("{\"type\":\"launcher\",\"said\":" + h.text + "}");
    }

    // ---- What the page shows.

    std::string Tab() const { std::lock_guard<std::mutex> lock(mu_); return tab_; }

    void Draw() {
        if (!alive_) return;
        const std::string tab = Tab();
        if (said_.empty() || now_ - drawnAt_ >= kShowMs) {
            drawnAt_ = now_;
            std::string keys = "[";
            for (const ScriptKey& k : plugin_.keys()) keys += std::string(keys.size() > 1 ? "," : "") + "[" + Quote(k.command) + "," + Quote(k.label) + "," + Quote(k.key) + "]";
            Values values;
            { std::lock_guard<std::mutex> lock(mu_); values = base_; }
            // Only there, so that its guide does not go on with the page in another place.
            const std::string wheel = tab == "settings" && plugin_.wheel ? plugin_.wheel() : "";
            const std::string state = "{\"type\":\"state\",\"tab\":\"" + tab + "\",\"language\":\"" + i18n::Code() + "\",\"version\":" + Quote(plugin_.version) + ",\"launcher\":" +
                (launcher_ ? "true" : asked_ > 0 && !everHeard_ ? "null" : "false") + ",\"server\":" + Quote(plugin_.server()) + ",\"pad\":" + Quote(pads::NameOf(pads::InUse().load())) + ",\"clean\":" + (plugin_.clean() ? "true" : "false") +
                ",\"wheel\":" + (wheel.empty() ? "null" : wheel == "off" ? "{\"off\":true}" : wheel) +
                ",\"values\":" + Object(values) + ",\"keys\":" + keys + "]}";
            if (state != said_) { said_ = state; screen_.SayOwn(state); }
        }
        if (tab == "settings") {
            if (!microphonesTold_) {
                microphonesTold_ = true;
                std::string all = "[";
                for (const Microphone& m : plugin_.microphones()) all += std::string(all.size() > 1 ? "," : "") + "[" + Quote(m.id) + "," + Quote(m.name) + "," + (m.chosen ? "true" : "false") + "]";
                screen_.SayOwn("{\"type\":\"microphones\",\"all\":" + all + "]}");
            }
            if (now_ - levelAt_ >= kLevelMs) {
                levelAt_ = now_;
                // As the ear hears it: from 60 dB under the loudest to the loudest.
                const float heard = plugin_.level();
                const int level = heard <= 0.001f ? 0 : (std::min)(100, int(100.0f + std::log10(heard) * 100.0f / 3.0f));
                if (level != level_) { level_ = level; screen_.SayOwn("{\"type\":\"level\",\"now\":" + std::to_string(level) + "}"); }
                if (std::string moves = plugin_.wheelMoves ? plugin_.wheelMoves() : ""; moves != moves_) { moves_ = std::move(moves); if (!moves_.empty()) screen_.SayOwn("{\"type\":\"wheel\",\"now\":" + moves_ + "}"); }
            }
        }
        if (tab == "console")
            if (const std::string lines = console_.After(seenLine_); !lines.empty()) screen_.SayOwn("{\"type\":\"lines\",\"all\":" + lines + "}");
    }

    Screen& screen_;
    Plugin plugin_;
    script::PackageStore store_;
    Choices choices_;
    Console console_;
    std::thread thread_;
    std::atomic<bool> stop_{false}, shown_{false}, known_{false};
    bool ready_ = false;

    mutable std::mutex mu_;
    Values base_;
    Want want_ = Want::Nothing;
    std::string tab_ = "servers", wantedTab_ = "servers";

    Values sent_;
    int typing_ = 0;  // 1: in a field. 2: choosing a key
    bool alive_ = false, told_ = false, down_ = false, launcher_ = false, everHeard_ = false, entering_ = false, microphonesTold_ = false;
    int asked_ = 0, seenList_ = 0, level_ = -1;
    uint64_t now_ = 0, began_ = 0, openedAt_ = 0, askedAt_ = 0, sentAt_ = 0, drawnAt_ = 0, levelAt_ = 0, seenLine_ = 0;
    std::string said_, moves_;
};

}  // namespace scarlett::panel
