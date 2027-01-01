// SPDX-License-Identifier: Apache-2.0
// The panel of the game without the game: what it asks the launcher, what it keeps while the launcher is closed, its key and its console.
// Its page with the real process is in selfcheck_desk.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <windows.h>

#include "GamePanel.h"
#include "LauncherLink.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>
#include <sstream>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "bcrypt.lib")

using namespace scarlett;
namespace fs = std::filesystem;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }
static std::string Whole(const fs::path& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }

static const fs::path g_pages = fs::path(__FILE__).parent_path() / "panel";
static panel::Reader FromFolder() {
    return [](const panel::File& f, script::Bytes& out) { const std::string s = Whole(g_pages / f.path); out.assign(s.begin(), s.end()); return !s.empty(); };
}

struct FakeScreen : panel::Screen {
    std::vector<std::string> said;
    std::vector<nui::PageCall> calls;
    std::shared_ptr<const script::Package> package;
    bool open = false, gone = false;
    int answered = 0;
    void OpenOwn(std::shared_ptr<const script::Package> p, const std::string&, const std::string&) override { package = std::move(p); open = true; }
    void CloseOwn() override { open = false; }
    void SayOwn(const std::string& json) override { said.push_back(json); }
    void AnswerOwn(int64_t, const std::string&) override { ++answered; }
    std::vector<nui::PageCall> TakeOwnCalls() override { return std::exchange(calls, {}); }
    bool TakeOwnGone() override { return std::exchange(gone, false); }
    void Call(const std::string& name, const std::string& body = "") { nui::PageCall c; c.resource = panel::kName; c.name = name; c.body = body; calls.push_back(c); }
    bool Said(const std::string& what) const { return std::any_of(said.begin(), said.end(), [&](const std::string& s) { return s.find(what) != std::string::npos; }); }
};

static void Text() {
    Check(panel::Quote("a\"b\\c\n\x01") == "\"a\\\"b\\\\c\\u000a\\u0001\"", "text: quotes, bars and lines");
    Check(panel::Quote("ni\xC3\xB1o \xF0\x9F\x98\x80 \xC3(") == "\"ni\xC3\xB1o \xF0\x9F\x98\x80 ?(\"", "text: what is not a letter does not spoil the message");
    const std::string said = R"({"number":7,"list":[{"name":"a \"settings\":{\"keyMenu\":\"X\"}","number":3}],"entry":{"phase":"ask","number":2},"took":["keyChat","voiceVolume"],"settings":{"keyMenu":"F1","language":"es"}})";
    const panel::Values s = panel::ReadValues(said, "settings"), t = panel::ReadValues(said, "took");
    Check(s.size() == 2 && s.at("keyMenu") == "F1" && s.at("language") == "es", "text: the name of a server does not pass for a setting");
    Check(t.size() == 2 && t.count("voiceVolume") == 1 && panel::ReadValues(said, "nothing").empty(), "text: a list of names");
    Check(panel::ReadOne(said, "number") == "7" && panel::ReadOne(said, "phase") == "ask" && panel::ReadOne("{\r\n  \"voiceVolume\": 100,\r\n  \"homeGuard\": true\r\n}", "homeGuard") == "true", "text: one value, also as the session file is written");
    Check(panel::ReadValues("{\"settings\":{\"a\":\"b", "settings").size() <= 1 && panel::ReadOne("{\"a\":", "a").empty(), "text: what comes cut does not break anything");
}

static void KeptChoices(const fs::path& folder) {
    panel::Choices c;
    c.Open(folder.wstring());
    Check(c.Set("keyMenu", "F7") && c.Set("voiceVolume", "80") && !c.Set("bad=name", "1") && !c.Set("keyChat", "two words") && !c.Set("", "1"), "choices: only what the file can hold");
    panel::Choices again;
    again.Open(folder.wstring());
    Check(again.Waiting().size() == 2 && again.Waiting().at("keyMenu") == "F7", "choices: closing the game does not lose them");
    const panel::Values sent = again.Waiting();
    again.Set("voiceVolume", "90");
    again.Taken(sent, {{"keyMenu", ""}, {"voiceVolume", ""}, {"other", ""}});
    Check(again.Waiting() == panel::Values{{"voiceVolume", "90"}}, "choices: what changed while it was on its way still waits");
    again.Taken(again.Waiting(), {{"voiceVolume", ""}});
    Check(again.Waiting().empty() && !fs::exists(folder / panel::Choices::kFile), "choices: with nothing waiting there is no file");
}

static void Lines() {
    panel::Console c;
    uint64_t seen = 0;
    Check(c.After(seen).empty(), "console: nothing yet");
    for (int i = 0; i < 1000; ++i) c.Push("line " + std::to_string(i));
    std::string first = c.After(seen);
    Check(first.find("\"line 200\"") != std::string::npos && first.find("\"line 399\"") != std::string::npos && first.find("\"line 400\"") == std::string::npos, "console: the last ones, in parts");
    int parts = 1;
    while (!c.After(seen).empty()) ++parts;
    c.Push("new", "told");
    const std::string last = c.After(seen);
    Check(parts == 4 && last.find("\"told\",\"new\"") != std::string::npos && last.find("line") == std::string::npos, "console: and then only what is new");
}

static void Files(const fs::path& folder) {
    script::PackageStore store;
    store.Open((folder / "script_cache").wstring(), nullptr);
    const auto p = panel::Pack(store, FromFolder());
    bool all = p && p->files.size() == std::size(panel::kFiles);
    for (size_t i = 0; all && i < p->files.size(); ++i) { script::Bytes b; all = store.ReadCached(p->files[i].sha, p->files[i].bytes, b) && !b.empty(); }
    Check(all, "files: the page is where the process of the pages reads");
    const std::string rc = Whole(g_pages / "panel.rc"), html = Whole(g_pages / "index.html"), app = Whole(g_pages / "app.js"), css = Whole(g_pages / "style.css");
    bool same = true, used = true;
    for (const panel::File& f : panel::kFiles) {
        same = same && rc.find(std::to_string(f.number) + " 10 \"" + f.path + "\"") != std::string::npos;
        used = used && (std::string(f.path) == panel::kPage || html.find(f.path) != std::string::npos || css.find(f.path) != std::string::npos);
    }
    Check(same && used, "files: the numbers of panel.rc are these ones, and the page uses them all");
    bool named = true;
    for (const char* name : panel::kSettings) named = named && app.find(std::string("'") + name + "'") != std::string::npos;
    Check(named, "files: the page has every setting");
    Check(!panel::Pack(store, [](const panel::File&, script::Bytes&) { return false; }), "files: without them there is no page");
}

/// A plugin that is not there.
struct Around {
    std::vector<std::string> asked, told, ran, bound, chosen;
    std::vector<panel::Heard> heard;
    std::set<int> down;
    std::string server, wheel, moves;
    std::vector<std::string> wheeled;
    int lookedAtWheel = 0;
    bool may = true, clean = true, full = false;

    panel::Panel::Plugin Make(const fs::path& folder) {
        panel::Panel::Plugin p;
        p.directory = folder.wstring();
        p.version = "test";
        p.files = FromFolder();
        p.log = [](const std::string&) {};
        p.tell = [this](const std::string& s) { told.push_back(s); };
        p.may = [this] { return may; };
        p.down = [this](int code) { return down.count(code) != 0; };
        p.ask = [this](std::string s) { if (full) return false; asked.push_back(std::move(s)); return true; };
        p.heard = [this] { return std::exchange(heard, {}); };
        p.server = [this] { return server; };
        p.keys = [] { return std::vector<panel::ScriptKey>{{"voicerange", "Whisper", "F9"}}; };
        p.bind = [this](const std::string& id, const std::string& key) { bound.push_back(id + "=" + key); };
        p.run = [this](const std::string& s) { ran.push_back(s); };
        p.microphones = [] { return std::vector<panel::Microphone>{{"id1", "Mic \"one\"", true}}; };
        p.choose = [this](const std::string& id) { chosen.push_back(id); };
        p.clean = [this] { return clean; };
        p.setClean = [this](bool on) { clean = on; return true; };
        p.level = [] { return 0.1f; };
        p.wheel = [this] { ++lookedAtWheel; return wheel; };
        p.wheelMoves = [this] { return moves; };
        p.toWheel = [this](const std::string& what, const std::string& value) { wheeled.push_back(what + "=" + value); };
        return p;
    }
    size_t Asked(const std::string& what) const { size_t n = 0; for (const std::string& s : asked) n += s.find(what) != std::string::npos; return n; }
};

static void Turns(const fs::path& folder) {
    FakeScreen screen;
    Around a;
    panel::Panel panel(screen);
    panel.Open(a.Make(folder), false);
    uint64_t now = 1000;
    const auto turn = [&](uint64_t ms = 50) { for (const uint64_t end = now + ms; now < end; now += 30) panel.Turn(now); };
    const auto press = [&](int code) { a.down.insert(code); turn(); a.down.erase(code); turn(); };
    const auto hears = [&](const std::string& s) { a.heard.push_back({true, s}); turn(); };

    turn();
    Check(a.Asked("\"do\":\"state\",\"seen\":-1") == 1, "panel: closed and without a server, it asks for the settings");
    press(VK_F1);
    Check(!screen.open, "panel: until it knows which is its key, none opens it");
    hears(R"({"number":1,"looking":false,"entry":{"phase":""},"settings":{"keyMenu":"F6","language":"es","voiceVolume":"70"}})");
    press(VK_F1);
    Check(!screen.open && panel.KeyName() == "F6" && i18n::Now() == i18n::Lang::Es && panel.Get("voiceVolume") == "70", "panel: the launcher says the key and the language");
    a.may = false;
    press(VK_F6);
    Check(!screen.open, "panel: with the chat open, or in another window, the key does nothing");
    a.may = true;
    press(VK_F6);
    Check(screen.open && panel.Shown() && screen.package && screen.said.empty(), "panel: the key opens it, and nothing is said before the page is there");
    turn(900);
    Check(a.told.size() == 1, "panel: if the page takes long, the player knows that it comes");
    a.asked.clear();
    hears(R"({"number":5,"list":[{"name":"early"}],"settings":{"keyMenu":"F6"}})");
    screen.Call("ready");
    turn();
    Check(screen.answered == 1 && screen.Said("\"type\":\"state\",\"tab\":\"servers\",\"language\":\"es\"") && screen.Said("[\"voicerange\",\"Whisper\",\"F9\"]"), "panel: the page hears how everything is");
    a.heard.push_back({true, "{}"});
    turn();
    Check(a.Asked("\"do\":\"state\",\"seen\":0}") >= 1, "panel: and asks for the whole list, also if one came before it was ready");
    hears(R"({"number":6,"list":[{"name":"one"}],"looking":false,"entry":{"phase":""},"settings":{"keyMenu":"F6"}})");
    Check(screen.Said("{\"type\":\"launcher\",\"said\":{\"number\":6,\"list\":[{\"name\":\"one\"}]"), "panel: what the launcher says goes as it is");
    a.asked.clear();
    turn(1100);
    Check(a.Asked("\"seen\":6}") == 1, "panel: the list that it has is not asked for again");
    hears("{}");

    a.asked.clear();
    screen.Call("launcher", R"({"do":"enter","address":"1.2.3.4:30120","name":"A \"good\" one"})");
    turn();
    Check(a.asked.size() == 1 && a.asked[0].find("\"seen\":6,\"do\":\"enter\",\"address\":\"1.2.3.4:30120\"") != std::string::npos && a.asked[0].rfind("{\"mods\":\"", 0) == 0, "panel: an order goes with the folder of this game");
    screen.Call("launcher", "{\"do\":\"enter\"}\n{\"do\":\"quick\"}");
    screen.Call("launcher", "nothing");
    turn();
    Check(a.asked.size() == 1, "panel: and only if it is one order");
    hears(R"({"number":6,"entry":{"phase":"joining"},"settings":{"keyMenu":"F6"}})");
    a.asked.clear();
    turn(330);
    Check(a.Asked("\"do\":\"state\"") == 1, "panel: while it enters, it looks more often");
    hears(R"({"number":6,"entry":{"phase":""}})");

    a.asked.clear();
    screen.Call("set/voiceVolume", "120");
    turn();
    Check(panel.Get("voiceVolume") == "120" && a.Asked("\"do\":\"set\",\"seen\":-1,\"values\":{\"voiceVolume\":\"120\"}") == 1, "settings: what changes works now, and the launcher is told");
    hears(R"({"took":["voiceVolume"],"settings":{"voiceVolume":"120"}})");
    Check(panel.Waiting().empty(), "settings: when it has it, it does not wait any more");
    a.heard.push_back({false, ""});
    screen.Call("set/keyChat", "K");
    turn();
    panel.Base({{"keyChat", "Y"}});
    Check(screen.Said("\"launcher\":false") && panel.Get("keyChat") == "K" && panel.Waiting().size() == 1, "settings: with the launcher closed, the change is over what the session says");
    for (int i = 0; i < 3; ++i) a.heard.push_back({false, ""});
    turn();
    a.asked.clear();
    for (int i = 0; i < 16; ++i) { turn(200); a.heard.push_back({false, ""}); }
    turn();
    Check(a.Asked("\"do\":\"set\"") == 1, "settings: and it is offered again until somebody takes it");
    hears(R"({"took":["keyChat"],"settings":{"keyChat":"K"}})");
    screen.Call("set/language", "pt");
    turn();
    Check(screen.Said("\"language\":\"pt\"") && std::string(i18n::Tr("Opening the menu...", "Abriendo el men\xC3\xBA...")) == "Abrindo o menu..."
        && std::string(i18n::Tr("A phrase that nobody translated", "Una frase")) == "A phrase that nobody translated" && i18n::LangOf("pt-BR") == i18n::Lang::Pt, "settings: in Portuguese, and in English what is missing");
    screen.Call("set/language", "en");
    turn();
    Check(i18n::Now() == i18n::Lang::En && screen.Said("\"language\":\"en\""), "settings: the language changes at once");
    hears(R"({"took":["language"],"settings":{"language":"en"}})");

    screen.said.clear();
    screen.Call("tab", "settings");
    turn(150);
    Check(screen.Said("{\"type\":\"microphones\",\"all\":[[\"id1\",\"Mic \\\"one\\\"\",true]]}") && screen.Said("{\"type\":\"level\",\"now\":66}"), "voice: the microphones, and how this one hears");
    screen.Call("microphone", "id2");
    screen.Call("clean", "0");
    screen.Call("bind/voicerange", "K");
    turn();
    Check(a.chosen == std::vector<std::string>{"id2"} && !a.clean && a.bound == std::vector<std::string>{"voicerange=K"}, "voice: another one, the noise, and the key of the whisper");

    Check(a.lookedAtWheel > 0 && screen.Said("\"wheel\":null") && !screen.Said("\"type\":\"wheel\""), "wheel: without one, the page knows that there is none");
    a.wheel = "{\"name\":\"G29\",\"ready\":true}";
    a.moves = "{\"turn\":12}";
    turn(300);
    Check(screen.Said("\"wheel\":{\"name\":\"G29\",\"ready\":true}") && screen.Said("{\"type\":\"wheel\",\"now\":{\"turn\":12}}"), "wheel: what there is, and how it moves");
    screen.said.clear();
    turn(600);
    Check(!screen.Said("\"type\":\"wheel\"") && !screen.Said("\"type\":\"state\""), "wheel: still, nothing is said again");
    a.wheel = "off";
    screen.Call("wheel/force", "35");
    screen.Call("wheel/guide");
    screen.Call("wheel/lock", std::string(100, '9'));
    turn();
    Check(a.wheeled == std::vector<std::string>{"force=35", "guide="} && screen.Said("\"wheel\":{\"off\":true}"), "wheel: what the page asks for arrives, and turned off it says so");
    a.wheel = a.moves = "";
    panel.Lines().Push("[net] hello");
    screen.Call("tab", "console");
    turn();
    const int looked = a.lookedAtWheel;
    turn(600);
    Check(a.lookedAtWheel == looked, "wheel: with the page in another place nobody looks at it, and its guide ends");
    screen.Call("run", "mic");
    screen.Call("run", "/bug");
    turn();
    Check(a.ran == std::vector<std::string>{"/mic", "/bug"} && screen.Said("\"[net] hello\"") && screen.Said("\"> /bug\""), "console: orders, with the bar or without it, and the log");

    screen.Call("typing", "1");
    turn();
    press(VK_F6);
    Check(!screen.open && !panel.Shown(), "panel: the key closes it, also from a field");
    press(VK_F6);
    screen.Call("ready");
    screen.Call("typing", "2");
    turn();
    press(VK_F6);
    Check(screen.open && screen.Said("\"tab\":\"console\""), "panel: it opens where it was, and while they choose a key it does not close");
    screen.Call("typing", "0");
    turn();
    screen.gone = true;
    turn();
    Check(!panel.Shown(), "panel: the key of emergency closes it");
    Check(panel.Order("/menu keys") && !panel.Order("/menus") && !panel.Order("menu"), "order: /menu is of the panel");
    turn();
    screen.Call("ready");
    screen.said.clear();
    turn();
    Check(screen.open && screen.Said("\"tab\":\"keys\""), "order: and opens one of its parts");
    panel.Order("/menu off");
    screen.Call("close");
    turn(90);
    press(VK_F6);
    Check(!screen.open && panel.KeyName() == "NONE", "order: with off there is no key");
    panel.Order("/menu on");
    press(VK_F1);
    Check(screen.open, "order: and with on it has the usual one");
    a.told.clear();
    turn(21000);
    Check(!screen.open && a.told.size() == 2, "panel: a page that never comes does not stay, and the player is told");
    a.heard.push_back({false, ""});
    turn();
    a.server = "Casa";
    for (int i = 0; i < 4; ++i) a.heard.push_back({true, R"({"took":["keyMenu"]})"});
    turn();
    a.asked.clear();
    turn(40000);
    Check(a.asked.empty(), "panel: closed and in a server, it asks nothing");
    a.full = true;
    press(VK_F1);
    screen.Call("ready");
    turn(2000);
    a.full = false;
    a.asked.clear();
    turn(3100);
    Check(!a.asked.empty(), "panel: a question that did not fit does not leave it waiting");
    panel.Stop();
}

/// A launcher that is not there: a pipe like its own, one at a time.
static void Pipe() {
    const std::wstring name = L"ScarlettLauncher.Check." + std::to_wstring(GetCurrentProcessId());
    launcher::Line line;
    line.Start(name);
    const auto wait = [&](DWORD ms) { std::vector<launcher::Line::Answer> all; for (const ULONGLONG end = GetTickCount64() + ms; all.empty() && GetTickCount64() < end; Sleep(5)) all = line.Take(); return all; };
    ULONGLONG began = GetTickCount64();
    line.Ask("{\"do\":\"state\"}");
    auto got = wait(5000);
    Check(got.size() == 1 && !got[0].heard && GetTickCount64() - began < 2500, "pipe: without the launcher it is known soon");

    std::atomic<int> way{0};
    std::atomic<bool> stop{false};
    std::string heard;
    std::thread server([&] {
        while (!stop) {
            const HANDLE p = CreateNamedPipeW((launcher::Line::kPipe + name).c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT, 1, 65536, 65536, 0, nullptr);
            if (!ConnectNamedPipe(p, nullptr) && GetLastError() != ERROR_PIPE_CONNECTED) { CloseHandle(p); continue; }
            std::string asked;
            char c = 0;
            DWORD n = 0;
            while (ReadFile(p, &c, 1, &n, nullptr) && n == 1 && c != '\n') asked += c;
            if (way == 0) {
                heard = asked;
                const std::string big = "{\"list\":\"" + std::string(300000, 'x') + "\"}\n";
                WriteFile(p, big.data(), 1000, &n, nullptr);
                Sleep(60);
                WriteFile(p, big.data() + 1000, DWORD(big.size() - 1000), &n, nullptr);
            }
            // The other way: it says nothing, and waits for who asked to go away.
            ReadFile(p, &c, 1, &n, nullptr);
            CloseHandle(p);
        }
    });
    for (int i = 0; i < 3; ++i) line.Ask("{\"do\":\"refresh\",\"n\":" + std::to_string(i) + "}");
    std::vector<launcher::Line::Answer> all;
    while (all.size() < 3) { auto some = wait(5000); if (some.empty()) break; for (auto& x : some) all.push_back(std::move(x)); }
    Check(all.size() == 3 && std::all_of(all.begin(), all.end(), [](const auto& x) { return x.heard && x.text.size() == 300011 && x.text.back() == '}'; }) && heard == "{\"do\":\"refresh\",\"n\":2}", "pipe: one after another, and a long answer comes whole");
    way = 1;
    began = GetTickCount64();
    line.Ask("{}");
    got = wait(8000);
    const ULONGLONG took = GetTickCount64() - began;
    Check(got.size() == 1 && !got[0].heard && took >= 3500 && took < 6000, "pipe: a launcher that does not answer does not keep anybody");
    line.Ask("{}");
    Sleep(200);
    began = GetTickCount64();
    line.Stop();
    Check(GetTickCount64() - began < 500, "pipe: the game closes without waiting for it");
    stop = true;
    const HANDLE last = CreateFileW((launcher::Line::kPipe + name).c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    if (last != INVALID_HANDLE_VALUE) { DWORD n = 0; WriteFile(last, "\n", 1, &n, nullptr); CloseHandle(last); }
    server.join();
}

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    const fs::path folder = fs::temp_directory_path() / ("scarlett_panel_" + std::to_string(GetCurrentProcessId()));
    fs::create_directories(folder);
    Text();
    KeptChoices(folder);
    Lines();
    Files(folder);
    Turns(folder);
    Pipe();
    std::error_code ignored;
    fs::remove_all(folder, ignored);
    std::printf(g_failed == 0 ? "PANEL SELF-CHECK OK\n" : "PANEL SELF-CHECK: %d failed\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
