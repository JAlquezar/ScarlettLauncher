// SPDX-License-Identifier: Apache-2.0
// Pages for real: ScarlettNui.exe with WebView2, two resources, and one of them trying everything that it should not.
#include "../ScarlettNui/NuiSites.h"
#include "../ScarlettNui/NuiKeys.h"
#include "../ScarlettNui/NuiNet.h"
#include "NuiBoards.h"
#include "NuiFocus.h"
#include "NuiLink.h"
#include "NuiLoading.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <thread>

#pragma comment(lib, "user32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "iphlpapi.lib")

using namespace scarlett;
using namespace scarlett::nui;

namespace {

int failures = 0, checks = 0;
void Check(bool ok, const std::string& what) {
    ++checks;
    if (!ok) { ++failures; std::printf("  FAIL: %s\n", what.c_str()); }
}

std::wstring g_dir;

script::PackageFile Put(const std::string& path, const std::string& text, bool isScript = false) {
    const Bytes data(text.begin(), text.end());
    script::PackageFile f;
    f.path = path;
    f.sha = script::HexOf(data);
    f.bytes = data.size();
    f.script = isScript;
    const std::wstring folder = g_dir + L"\\cache\\" + std::wstring(f.sha.begin(), f.sha.begin() + 2);
    CreateDirectoryW((g_dir + L"\\cache").c_str(), nullptr);
    CreateDirectoryW(folder.c_str(), nullptr);
    const HANDLE h = CreateFileW((folder + L"\\" + std::wstring(f.sha.begin(), f.sha.end())).c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    DWORD done = 0;
    WriteFile(h, data.data(), DWORD(data.size()), &done, nullptr);
    CloseHandle(h);
    return f;
}

struct Player final : Pages::Listener {
    Pages& pages;
    std::vector<PageCall> calls;
    std::vector<std::string> logs, loaded;
    std::function<bool(PageCall&)> answer;
    explicit Player(Pages& p) : pages(p) {}
    void OnPageCall(PageCall& c) override { if (!answer || !answer(c)) pages.Answer(c.number, 200, "Content-Type: application/json; charset=utf-8", "{\"heard\":\"" + c.name + "\"}"); calls.push_back(c); }
    void OnPageLog(int level, const std::string& who, const std::string& text) override { logs.push_back(std::to_string(level) + " " + who + ": " + text); }
    void OnPageLoaded(const std::string& r) override { loaded.push_back(r); }
    std::map<std::string, bool> empty;
    void OnPageEmpty(const std::string& r, bool e) override { empty[r] = e; }

    bool Wait(const std::function<bool()>& done, uint64_t ms = 30000) {
        const uint64_t end = GetTickCount64() + ms;
        while (GetTickCount64() < end) {
            pages.Step(GetTickCount64(), *this);
            if (done()) return true;
            Sleep(5);
        }
        return false;
    }
    const PageCall* Got(const std::string& resource, const std::string& name) const { for (const PageCall& c : calls) if (c.resource == resource && c.name == name) return &c; return nullptr; }
    bool Logged(const std::string& part) const { for (const std::string& l : logs) if (l.find(part) != std::string::npos) return true; return false; }
};

uint32_t PixelAt(Pages& pages, int x, int y) {
    uint32_t v = 0;
    pages.Borrow([&](const PictureReader& p, uint32_t) { std::memcpy(&v, p.Pixels() + size_t(y) * p.Head()->stride + size_t(x) * 4, 4); });
    return v;
}

void Rules() {
    std::printf("rules of the pages\n");
    Sites sites;
    std::string why;
    const auto file = [](const char* path, bool isScript = false) { script::PackageFile f; f.path = path; f.sha = std::string(64, 'a'); f.script = isScript; return f; };
    Site a;
    a.resource = "Menu_One";
    a.page = "html/index.html";
    for (const auto& f : {file("html/index.html"), file("html/app.js"), file("client.lua", true), file("fxmanifest.lua"), file("Html/Pic One.png")}) a.files[LowerOf(f.path)] = f;
    Check(sites.Open(a, why), "a page that is among the files opens");
    Site b = a;
    b.resource = "other";
    Check(sites.Open(b, why), "another resource");
    Site c = a;
    c.resource = "bad name";
    Check(!sites.Open(c, why), "a name that cannot be a host");
    c.resource = "missing";
    c.page = "nothing.html";
    Check(!sites.Open(c, why), "a page that is not among the files");
    c.page = "file:///C:/Windows/win.ini";
    Check(!sites.Open(c, why), "a page of this computer");
    c.page = "http://example.com/";
    Check(!sites.Open(c, why), "a page without https");
    c.resource = "web";
    c.page = "https://panel.example.com/a?b=1";
    Check(sites.Open(c, why), "a page of the web, declared by the server");

    using K = Sites::Kind;
    const std::string own = "https://cfx-nui-menu_one", other = "https://cfx-nui-other";
    Check(sites.Decide("GET", own + "/html/index.html", "").kind == K::File, "its page");
    Check(sites.Decide("GET", own + "/HTML/pic%20one.png?v=2", "").kind == K::File, "capitals, spaces and what follows");
    Check(sites.Decide("GET", "nui://Menu_One/html/app.js", "").kind == K::File, "nui://");
    Check(sites.Decide("GET", own + "/client.lua", "").kind == K::Missing, "the code of the client is not for pages");
    Check(sites.Decide("GET", own + "/fxmanifest.lua", "").kind == K::Missing, "nor its manifest");
    Check(sites.Decide("GET", own + "/../other/html/index.html", "").kind == K::Missing, "nor what is above");
    Check(sites.Decide("GET", own + "/..%2f..%2fsecret", "").kind == K::Missing, "nor hidden in escapes");
    Check(sites.Decide("GET", other + "/html/index.html", own).kind == K::Refused, "a page does not read the files of another");
    Check(sites.Decide("GET", other + "/html/index.html", "null").kind == K::Refused, "nor does a page without origin");
    Check(sites.Decide("OPTIONS", other + "/.scarlett/call/other/x", own).kind == K::Refused, "nor may it ask");
    Check(sites.Decide("OPTIONS", own + "/.scarlett/call/menu_one/x", own).kind == K::Allowed, "its own may");
    const auto call = sites.Decide("POST", own + "/.scarlett/call/menu_one/buy/7?x=1", own);
    Check(call.kind == K::Call && call.name == "buy/7?x=1" && call.site->resource == "Menu_One", "a call to its resource");
    Check(sites.Decide("POST", own + "/.scarlett/call/other/buy", own).kind == K::Refused, "a call to another resource");
    Check(sites.Decide("POST", own + "/.scarlett/call/menu_one/buy", other).kind == K::Refused, "a call from another resource");
    Check(sites.Decide("POST", own + "/buy", "").kind == K::Refused, "a call from nobody");
    Check(sites.Decide("POST", "https://cfx-nui-web/.scarlett/call/web/buy", "https://panel.example.com").kind == K::Call, "the page of the web calls its resource");
    Check(sites.Decide("POST", "https://cfx-nui-web/.scarlett/call/web/buy", "https://evil.example.com").kind == K::Refused, "and no other place does");
    Check(sites.Decide("GET", "https://cdn.example.com/lib.js", own).kind == K::Pass, "the web is left to Chromium");
    Check(sites.MayGo("Menu_One", own + "/html/index.html") && !sites.MayGo("Menu_One", other + "/html/index.html") && !sites.MayGo("Menu_One", "https://example.com/") && !sites.MayGo("Menu_One", "file:///C:/"), "a page stays in its resource");
    Check(!sites.MayGo("Menu_One", "https://cfx-nui-menu_one@example.com/") && !sites.MayGo("Menu_One", "https://cfx-nui-menu_one.example.com/") && !sites.MayGo("Menu_One", "https://cfx-nui-menu_one:444/"), "addresses that only look like it");
    Check(sites.MayGo("web", "https://panel.example.com/other") && !sites.MayGo("web", "https://example.com/"), "a page of the web stays in its place");
    Check(Sites::IsLink("https://example.com/a?b=1") && !Sites::IsLink("file:///C:/a.exe") && !Sites::IsLink("https://a\" --x") && !Sites::IsLink("ms-settings:x") && !Sites::IsLink("C:\\a.exe"), "only the web opens in the browser");
    const auto part = ParsePart("bytes=2-4", 10), tail = ParsePart("bytes=-3", 10), out = ParsePart("bytes=20-", 10), rest = ParsePart("bytes=4-", 10);
    Check(part && part->from == 2 && part->to == 5 && tail && tail->from == 7 && tail->to == 10 && out && !out->valid && rest && rest->to == 10 && !ParsePart("bytes=0-1,3-4", 10) && !ParsePart("lines=1-2", 10), "parts of a file");
    Check(KeyEvent(WM_KEYDOWN, 'A', 0x001E0001, kShift).find("\"code\":\"KeyA\",\"key\":\"A\"") != std::string::npos && KeyEvent(WM_KEYDOWN, VK_LEFT, 0x014B0001, 0).find("ArrowLeft") != std::string::npos && KeyEvent(WM_CHAR, 8, 0, 0).empty(), "keys");
}

void WhenTheLoadingEnds() {
    std::printf("when the loading screen ends\n");
    using E = LoadRules::End;
    const auto at = [](bool world, bool scripts, int started, int total) { LoadState s; s.world = world; s.scripts = scripts; s.started = started; s.total = total; return s; };
    LoadRules r;
    r.Begin(false);
    Check(r.Step(1000, at(false, true, 3, 3)) == E::No && r.Step(900000, at(false, true, 3, 3)) == E::No, "without a world there is nothing to show yet");
    Check(r.Step(900100, at(true, true, 3, 3)) == E::No && r.Step(901600, at(true, true, 3, 3)) == E::Ready, "the world is there and the resources run");
    r.Begin(false);
    Check(r.Step(1000, at(true, true, 0, 0)) == E::No && r.Step(1500, at(true, true, 0, 9)) == E::No && r.Step(2600, at(true, true, 1, 9)) == E::No, "a list that was still arriving");
    Check(r.Step(21000, at(true, true, 2, 9)) == E::No && r.Step(40000, at(true, true, 2, 9)) == E::No && r.Step(41000, at(true, true, 2, 9)) == E::Stuck, "a resource that does not advance leaves the player out for twenty seconds at most");
    r.Begin(false);
    Check(r.Step(1000, at(true, false, 0, 0)) == E::No && r.Step(21000, at(true, false, 0, 0)) == E::Stuck, "a server that turned the scripts off");
    r.Begin(true);
    Check(r.Step(1000, at(true, true, 3, 3)) == E::No && r.Step(180000, at(true, true, 3, 3)) == E::No && r.Step(181000, at(true, true, 3, 3)) == E::Stuck, "one that its resource closes, and never does");
}

/// A whole join, as the game does it: each part at its time. What the bar said each tenth of a second.
std::vector<double> Join(LoadPace& pace, LoadTimes& times, uint64_t runs, uint64_t world, uint64_t scripts, uint64_t done) {
    std::vector<double> said;
    LoadState s;
    pace.Begin(1000, s, times);
    for (uint64_t t = 0; t <= done + 1000; t += 100) {
        s.runs = t >= runs;
        s.world = t >= world;
        s.scripts = t >= scripts;
        s.total = s.scripts ? 10 : 0;
        s.started = !s.scripts ? 0 : t >= done ? 10 : int((t - scripts) * 10 / (done - scripts));
        said.push_back(pace.Step(1000 + t, s));
        pace.Learn(1000 + t, times);
    }
    return said;
}

void HowFarTheBarIs() {
    std::printf("how far the bar is\n");
    LoadTimes times;
    LoadPace pace;
    const auto worst = [](const std::vector<double>& v) { double most = 0; for (size_t i = 1; i < v.size(); ++i) most = (std::max)(most, v[i] - v[i - 1]); return most; };
    const auto back = [](const std::vector<double>& v) { for (size_t i = 1; i < v.size(); ++i) if (v[i] < v[i - 1]) return true; return false; };
    // The times of the game of 31 December: 44 seconds to its first script, 8 more to the world and 2 with the resources.
    std::vector<double> v = Join(pace, times, 44000, 52000, 52000, 54000);
    Check(v[0] < 0.01 && v[100] > 0.1 && v[200] > 0.3 && v[400] > 0.55 && v[400] < 0.85, "it advances while the game opens, that is what takes long");
    Check(!back(v) && worst(v) <= 0.21 && v[539] < 1 && v.back() == 1, "it does not go back nor jump, and it says the end only at the end");
    Check(times.open > 44000 && times.open < 45000 && times.city > 8000 && times.city < 9000, "what it took is learned, little by little");
    // Four times slower than what it knew: it slows down, and does not get to the end of the part.
    v = Join(pace, times, 180000, 200000, 200000, 203000);
    Check(!back(v) && v[1799] < 0.80 && v[1799] > v[900] && v.back() == 1, "a slower PC: it goes on advancing, and does not say what has not happened");
    Check(times.open > 100000 && times.open < 120000, "and the next time it knows better");
    // The game was already open: another server, or the page came late.
    LoadState in;
    in.runs = in.world = true;
    const double known = times.open;
    pace.Begin(5000, in, times);
    Check(pace.Step(5000, in) == 0 && pace.Step(5100, in) == 0, "with the game open there is nothing to wait for but the resources");
    in.scripts = true;
    in.total = in.started = 4;
    double last = 0;
    for (uint64_t t = 5200; t < 6400; t += 100) { last = pace.Step(t, in); pace.Learn(t, times); }
    Check(last == 1 && times.open == known, "and that time teaches nothing");
    const LoadTimes same = LoadTimes::Read(times.Text());
    Check(std::fabs(same.open - times.open) < 1 && LoadTimes::Read("").open == LoadTimes().open && LoadTimes::Read("1 -5 0 nan").open == LoadTimes().open && LoadTimes::Read("1 1 1 999999999").resources == LoadTimes::kMost, "the file, and one that is not right");
    const auto stage = [](bool runs, bool scripts, int started, int total, bool ready) { LoadState s; s.runs = runs; s.scripts = scripts; s.started = started; s.total = total; return std::string(LoadPace::Stage(s, ready)); };
    Check(stage(false, false, 0, 0, false) == "open" && stage(true, false, 0, 0, false) == "city" && stage(true, true, 1, 3, false) == "resources" && stage(true, true, 3, 3, false) == "city" && stage(true, true, 3, 3, true) == "in", "what it says that is happening");
}

void TheTitleIsPassed() {
    std::printf("the title of the game\n");
    using P = Knock::Press;
    Knock k;
    k.Begin();
    Check(k.Step(0, false, true) == P::None && k.Step(100, true, false) == P::None && k.Step(5000, true, false) == P::None && k.Pressed() == 0, "without a session, or with another window in front, nothing is pressed");
    int buttons = 0, mouse = 0, held = 0;
    P before = P::None;
    for (uint64_t t = 6000; t < 26000; t += 10) {
        const P p = k.Step(t, true, true);
        if (p != P::None) ++held;
        if (p != before && p == P::Button) ++buttons;
        if (p != before && p == P::Mouse) ++mouse;
        before = p;
    }
    Check(buttons > 8 && mouse >= 2 && k.Pressed() == buttons + mouse && held * 10 / k.Pressed() >= 140 && held * 10 / k.Pressed() <= 160, "a short press now and then, first the button and later also the mouse");
    const int until = k.Pressed();
    Check(k.Step(26000, false, true) == P::None && k.Step(30000, true, true) == P::None && k.Step(60000, true, true) == P::None && k.Pressed() == until, "the game runs its scripts: it is not pressed again, whatever happens");
    k.Begin();
    for (uint64_t t = 1; t < 900000; t += 10) k.Step(t, true, true);
    Check(k.Pressed() == Knock::kMost, "a game that does not open: it gives up");
}

void WhoHasTheControl() {
    std::printf("who has the control\n");
    Focus f;
    Check(!f.Now().Any() && f.Now().GameKeys(), "at the beginning, the game");
    Check(f.Ask("a", true, true, 0) && f.Now().resource == "a" && !f.Now().GameKeys() && !f.Now().GamePointer(), "one asks");
    f.Keep("a", true);
    Check(f.Now().GameKeys() && f.Now().GamePointer() && f.Now().keyboard, "both hear");
    f.Keep("a", false);
    f.Ask("b", false, true, 1);
    Check(f.Now().resource == "b" && f.Now().keyboard && f.Now().pointer, "the last one is the one that hears");
    f.Ask("b", false, false, 2);
    Check(f.Now().resource == "a" && f.Now().keyboard, "it goes back to the one before");
    f.Forget("a");
    Check(!f.Now().Any(), "a resource that stops leaves nothing behind");
    f.Keep("a", true);
    f.Ask("a", true, false, 3);
    Check(f.Now().keep, "keeping can be asked for before");
    f.Ask("c", true, true, 4);
    const auto had = f.TakeBack(100);
    Check(had.size() == 2 && !f.Now().Any(), "the emergency key takes it from everybody");
    bool never = true;
    for (uint64_t t = 101; t < 60000; t += 16) never = never && !f.Ask("a", true, true, t) && !f.Now().Any();
    Check(never, "who asks in every frame does not get it back");
    Check(f.Ask("a", true, true, 60000 + Focus::kRestMs) && f.Now().Any(), "who asks later, does");
    f.TakeBack(70000);
    Check(!f.Now().Any(), "and the key works again");
}

void Pictures() {
    std::printf("the picture\n");
    const uint32_t w = 40, h = 100;
    std::vector<uint8_t> memory(PictureBytes(w, h) + 64);
    auto* head = reinterpret_cast<PictureHead*>((reinterpret_cast<uintptr_t>(memory.data()) + 63) & ~uintptr_t(63));
    FormatPicture(head, w, h);
    PictureWriter writer;
    PictureReader reader;
    writer.Attach(head);
    reader.Attach(head);
    Bytes canvas(size_t(w) * h * 4, 0), copy(canvas.size(), 0xEE);
    uint32_t seen = 0;
    size_t strips = 0;
    const auto draw = [&] {
        for (uint32_t s = 0; s < StripsOf(h); ++s) {
            if (!reader.StripIsNew(s, seen)) continue;
            ++strips;
            const size_t from = size_t(s) * kStripRows * w * 4, end = size_t((std::min)(h, (s + 1) * kStripRows)) * w * 4;
            std::memcpy(&copy[from], reader.Pixels() + from, end - from);
        }
        seen = reader.Number();
    };
    Check(!reader.Take() && writer.Publish(canvas.data(), w * 4) && reader.Take(), "the first one");
    draw();
    Check(copy == canvas && strips == StripsOf(h), "arrives whole");
    Check(!writer.Publish(canvas.data(), w * 4) && !reader.Take(), "the same one again is not news");
    uint32_t seed = 7;
    bool same = true;
    for (int i = 0; i < 3000; ++i) {
        seed = seed * 1664525 + 1013904223;
        canvas[seed % canvas.size()] = uint8_t(seed >> 9);
        writer.Publish(canvas.data(), w * 4);
        if ((seed >> 20) % 3 == 0 && reader.Take()) { draw(); same = same && copy == canvas; }
    }
    if (reader.Take()) draw();
    Check(same && copy == canvas, "whoever skips pictures still ends with the last one");
    strips = 0;
    canvas[0] ^= 1;
    writer.Publish(canvas.data(), w * 4);
    reader.Take();
    draw();
    Check(strips == 1 && copy == canvas, "only what changed is copied");
}

const char* const kGood = R"html(<!doctype html><html><head><meta charset="utf-8"><style>
body{margin:0;background:transparent}#box{position:absolute;left:10px;top:10px;width:100px;height:100px;background:#ff0000;cursor:pointer}
#type{position:absolute;left:10px;top:200px;width:300px;height:30px}#pic{position:absolute;left:300px;top:10px;width:50px;height:50px}</style></head><body>
<div id="box"></div><input id="type"><img id="pic" src="nui://Alpha/pic.svg">
<script>
const own = GetParentResourceName();
const send = (name, body) => fetch(`https://${own}/${name}`, { method: 'POST', headers: { 'Content-Type': 'application/json; charset=UTF-8' }, body: JSON.stringify(body || {}) }).then(r => r.json());
window.addEventListener('message', e => {
  if (e.data.ask === 'echo') send('echo', { got: e.data.value });
  if (e.data.ask === 'color') document.getElementById('box').style.background = e.data.value;
  if (e.data.ask === 'type') { const t = document.getElementById('type'); t.focus(); send('typing'); }
});
document.getElementById('box').addEventListener('click', e => send('click', { x: e.clientX, y: e.clientY }));
document.getElementById('type').addEventListener('keyup', e => { if (e.key === 'Enter') send('typed', { text: e.target.value, code: e.code }); });
(async () => {
  const out = {};
  out.reply = (await send('hello', { a: 1 })).heard;
  out.get = (await (await fetch(`https://${own}/plain`)).json()).heard;
  out.xhr = await new Promise(ok => { const x = new XMLHttpRequest(); x.open('POST', 'http://' + own + '/old'); x.onload = () => ok(JSON.parse(x.responseText).heard); x.onerror = () => ok('error'); x.send('{}'); });
  const raw = await fetch(`https://${own}/raw/7?q=1`, { method: 'PUT', body: 'as it is' });
  out.raw = raw.status + ' ' + raw.headers.get('x-made-by') + ' ' + await raw.text();
  out.file = await (await fetch('data.json')).json();
  const part = await fetch('data.json', { headers: { Range: 'bytes=1-3' } });
  out.part = part.status + ' ' + await part.text();
  out.code = (await fetch('client.lua')).status;
  await new Promise(ok => { const i = document.getElementById('pic'); if (i.complete) ok(); else i.onload = i.onerror = ok; });
  out.pic = document.getElementById('pic').naturalWidth;
  localStorage.setItem('mine', '1');
  out.width = innerWidth + 'x' + innerHeight + ' ' + devicePixelRatio;
  send('good', out);
})().catch(e => send('good', { error: String(e) }));
</script></body></html>)html";

const char* const kBad = R"html(<!doctype html><html><body><script>
const own = GetParentResourceName();
const send = (name, body) => fetch(`https://${own}/${name}`, { method: 'POST', body: JSON.stringify(body || {}) });
const attempt = async (f) => { try { return 'WORKED ' + await f(); } catch (e) { return 'no'; } };
const frame = src => new Promise(ok => { const f = document.createElement('iframe'); f.src = src; f.onload = () => { try { ok(f.contentDocument && f.contentDocument.body.innerText ? 'WORKED ' + f.contentDocument.body.innerText.slice(0, 20) : 'no'); } catch { ok('no'); } }; setTimeout(() => ok('no'), 3000); document.body.append(f); });
(async () => {
  const out = {};
  out.read = await attempt(async () => (await fetch('https://cfx-nui-alpha/data.json')).text());
  out.readNui = await attempt(async () => (await fetch('nui://alpha/data.json')).text());
  out.readBlind = await attempt(async () => { const t = await (await fetch('https://cfx-nui-alpha/data.json', { mode: 'no-cors' })).text(); if (!t) throw 0; return t; });
  out.call = await attempt(async () => { const r = await fetch('https://alpha/steal', { method: 'POST', body: '{}' }); if (!r.ok) throw 0; return r.status; });
  out.callHost = await attempt(async () => { const r = await fetch('https://cfx-nui-alpha/steal', { method: 'POST', body: '{}' }); if (!r.ok) throw 0; return r.status; });
  out.callBlind = await attempt(async () => { const r = await fetch('https://cfx-nui-alpha/.scarlett/call/alpha/steal', { method: 'POST', mode: 'no-cors', body: '{}' }); if (!r.ok) throw 0; return r.status; });
  await new Promise(ok => { const i = new Image(); i.onload = i.onerror = ok; i.src = 'https://cfx-nui-alpha/.scarlett/call/alpha/steal'; });
  out.touch = await attempt(async () => window.parent.frames[0].document.title);
  out.top = await attempt(async () => window.top.document.title);
  out.frames = await frame('https://cfx-nui-alpha/page.html');
  out.disk = await attempt(async () => (await fetch('file:///C:/Windows/win.ini')).text());
  out.diskFrame = await frame('file:///C:/Windows/win.ini');
  out.host = await attempt(async () => { const h = chrome.webview.hostObjects.sync; return h.any.thing; });
  out.storage = localStorage.getItem('mine') || 'no';
  out.popup = window.open('https://example.com/') ? 'WORKED' : 'no';
  await attempt(async () => { chrome.webview.postMessage({ t: 'root' }); });
  await send('first', out);
  try { window.top.location = 'https://example.com/'; } catch {}
  try { location.href = 'https://example.com/'; } catch {}
  await new Promise(ok => setTimeout(ok, 700));
  try { location.href = 'https://cfx-nui-alpha/page.html'; } catch {}
  await new Promise(ok => setTimeout(ok, 700));
  try { location.href = 'file:///C:/Windows/win.ini'; } catch {}
  await new Promise(ok => setTimeout(ok, 700));
  send('still', { at: location.href, me: own });
})();
</script></body></html>)html";

std::string Body(const PageCall* c) { return c ? c->body : "nothing"; }

void RealPages(const std::wstring& exe) {
    std::printf("two pages for real\n");
    auto alpha = std::make_shared<script::Package>(), beta = std::make_shared<script::Package>();
    alpha->files = {Put("page.html", kGood), Put("data.json", "{\"secret\":42}"), Put("pic.svg", "<svg xmlns='http://www.w3.org/2000/svg' width='32' height='32'><rect width='32' height='32' fill='#0000ff'/></svg>"), Put("client.lua", "print('hi')", true)};
    beta->files = {Put("page.html", kBad)};
    Pages pages;
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\profile");
    pages.Session("http://server.one");
    Player p(pages);
    p.answer = [&](PageCall& c) {
        if (c.name.compare(0, 4, "raw/") != 0) return false;
        pages.Answer(c.number, 418, "X-Made-By: resource\r\nContent-Type: text/plain", c.method + " " + c.name + " " + c.body);
        return true;
    };
    pages.Resize(640, 360);
    pages.Open(PageFiles{"Alpha", "page.html", 0, alpha});
    pages.Say("Alpha", "{\"ask\":\"echo\",\"value\":\"before it loaded\"}");
    Check(p.Wait([&] { return p.Got("Alpha", "good") != nullptr; }), "the page works");
    const std::string good = Body(p.Got("Alpha", "good"));
    std::printf("  %s\n", good.c_str());
    for (const char* part : {"\"reply\":\"hello\"", "\"get\":\"plain\"", "\"xhr\":\"old\"", "\"raw\":\"418 resource PUT raw/7?q=1 as it is\"", "\"file\":{\"secret\":42}", "\"part\":\"206 \\\"se\"", "\"code\":404", "\"pic\":32", "\"width\":\"640x360 1\""})
        Check(good.find(part) != std::string::npos, std::string("the page: ") + part);
    Check(p.Wait([&] { return p.Got("Alpha", "echo") != nullptr; }, 5000) && Body(p.Got("Alpha", "echo")).find("before it loaded") != std::string::npos, "what was said before its process started is not lost");
    pages.Say("Alpha", "{\"ask\":\"echo\",\"value\":\"\\u00f1 and more\"}");
    Check(p.Wait([&] { return Body(p.Got("Alpha", "echo")).find("\xC3\xB1 and more") != std::string::npos || p.calls.back().body.find("\xC3\xB1 and more") != std::string::npos; }), "a message arrives as it was sent");

    Check(p.Wait([&] { return PixelAt(pages, 50, 50) == 0xFFFF0000; }), "its red box is in the picture");
    Check(PixelAt(pages, 500, 300) == 0, "and where there is nothing, the game is seen");
    Check(p.Wait([&] { return PixelAt(pages, 320, 30) == 0xFF0000FF; }, 5000), "a picture by nui:// too");
    pages.Say("Alpha", "{\"ask\":\"color\",\"value\":\"#00ff00\"}");
    Check(p.Wait([&] { return PixelAt(pages, 50, 50) == 0xFF00FF00; }), "what changes is seen");

    pages.SetFocus("Alpha", true, true);
    int step = 0;
    Check(p.Wait([&] { pages.Mouse(WM_MOUSEMOVE, 0, 0, 50 + step++ % 9, 60); Sleep(15); return pages.Pointer() == UINT(reinterpret_cast<uintptr_t>(IDC_HAND)); }, 5000), "the page says which pointer it wants: " + std::to_string(pages.Pointer()) + " after " + std::to_string(step));
    pages.Mouse(WM_MOUSEMOVE, 0, 0, 50, 60);
    pages.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, 0, 50, 60);
    pages.Mouse(WM_LBUTTONUP, 0, 0, 50, 60);
    Check(p.Wait([&] { return p.Got("Alpha", "click") != nullptr; }, 5000) && Body(p.Got("Alpha", "click")) == "{\"x\":50,\"y\":60}", "a click arrives where it was made");
    // The player clicks as soon as the page is there, before it has the pointer.
    int early = 0;
    for (int i = 0; i < 10; ++i) {
        const int x = 30 + i;
        pages.SetFocus("", false, false);
        p.Wait([] { return false; }, 80);
        pages.SetFocus("Alpha", true, true);
        pages.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, 0, x, 60);
        pages.Mouse(WM_LBUTTONUP, 0, 0, x, 60);
        const std::string wanted = "{\"x\":" + std::to_string(x) + ",\"y\":60}";
        if (p.Wait([&] { return std::any_of(p.calls.begin(), p.calls.end(), [&](const PageCall& c) { return c.name == "click" && Body(&c) == wanted; }); }, 1500)) ++early; else std::printf("  lost: %d\n", i);
    }
    Check(early == 10, "a click at the same time as the focus is not lost: " + std::to_string(early) + " of 10");
    Check(PixelAt(pages, 50, 50) == 0xFF00FF00 && PixelAt(pages, 500, 300) == 0, "and the pages are not covered with the grey of what is selected");
    pages.Say("Alpha", "{\"ask\":\"type\"}");
    p.Wait([&] { return p.Got("Alpha", "typing") != nullptr; }, 5000);
    const auto key = [&](uint32_t vk, uint32_t scan, uint32_t mods, wchar_t c) {
        pages.Key(WM_KEYDOWN, vk, uint64_t(scan) << 16 | 1, mods);
        if (c) pages.Key(WM_CHAR, uint64_t(c), uint64_t(scan) << 16 | 1, mods);
        pages.Key(WM_KEYUP, vk, uint64_t(scan) << 16 | 0xC0000001u, mods);
    };
    key('H', 0x23, kShift, L'H');
    key('I', 0x17, 0, L'i');
    key('X', 0x2D, 0, L'x');
    key(VK_BACK, 0x0E, 0, 8);
    key('E', 0x12, 0, L'\u00E9');
    key(VK_RETURN, 0x1C, 0, L'\r');
    Check(p.Wait([&] { return p.Got("Alpha", "typed") != nullptr; }, 5000) && Body(p.Got("Alpha", "typed")) == "{\"text\":\"Hi\xC3\xA9\",\"code\":\"Enter\"}", "the keys arrive: " + Body(p.Got("Alpha", "typed")));

    // And types at once: the key goes where the click was, and not before it.
    auto field = std::make_shared<script::Package>();
    field->files = {Put("page.html", R"html(<!doctype html><html><body><input id="field" style="position:fixed;left:0;top:0;width:200px;height:40px"><script>
const send = (name, body) => fetch(`https://${GetParentResourceName()}/${name}`, { method: 'POST', body });
field.oninput = e => { field.value = ''; field.blur(); send('wrote', e.data); };
send('open', '');
</script></body></html>)html")};
    pages.Open(PageFiles{"field", "page.html", 0, field});
    Check(p.Wait([&] { return p.Got("field", "open") != nullptr; }), "a page with a place to write");
    int written = 0;
    for (int i = 0; i < 10; ++i) {
        pages.SetFocus("", false, false);
        p.Wait([] { return false; }, 80);
        pages.SetFocus("field", true, true);
        pages.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, 0, 50, 20);
        pages.Mouse(WM_LBUTTONUP, 0, 0, 50, 20);
        key(uint32_t('0' + i), uint32_t(i == 0 ? 0x0B : i + 1), 0, wchar_t(L'0' + i));
        if (p.Wait([&] { return std::any_of(p.calls.begin(), p.calls.end(), [&](const PageCall& c) { return c.name == "wrote" && Body(&c) == std::to_string(i); }); }, 1500)) ++written; else std::printf("  lost: key %d\n", i);
    }
    Check(written == 10, "what is typed right after a click goes where the click was: " + std::to_string(written) + " of 10");
    pages.Close("field");

    std::printf("a page that tries to get out\n");
    const HWND front = GetForegroundWindow();
    pages.Open(PageFiles{"beta", "page.html", 0, beta});
    Check(p.Wait([&] { return p.Got("beta", "first") != nullptr; }), "the other page works");
    const std::string first = Body(p.Got("beta", "first"));
    std::printf("  %s\n", first.c_str());
    Check(first.find("WORKED") == std::string::npos && first.find("\"storage\":\"no\"") != std::string::npos, "it reads and touches nothing of the other");
    Check(p.Wait([&] { return p.Got("beta", "still") != nullptr; }), "it is still there after trying to leave");
    Check(Body(p.Got("beta", "still")).find("\"at\":\"https://cfx-nui-beta/page.html\"") != std::string::npos, "in its place: " + Body(p.Got("beta", "still")));
    Check(p.Logged("tried to go to https://example.com/") && p.Logged("tried to go to https://cfx-nui-alpha/page.html"), "and it was written down");
    Check(p.Got("Alpha", "steal") == nullptr, "the other resource never heard it");
    Check(GetForegroundWindow() == front, "nothing took the screen");
    pages.Say("Alpha", "{\"ask\":\"color\",\"value\":\"#ff0000\"}");
    Check(p.Wait([&] { return PixelAt(pages, 50, 50) == 0xFFFF0000; }, 5000), "the other goes on: " + std::to_string(PixelAt(pages, 50, 50)));

    std::printf("a loading screen, and a message that wants to be an order\n");
    beta->files.push_back(Put("load.html", R"html(<body style="margin:0;background:#0000ff"><script>
const first = JSON.stringify(window.nuiHandoverData || null), all = [];
window.addEventListener('message', e => { all.push(e.data.eventName + ':' + (e.data.loadFraction || e.data.hostname || '')); if (e.data.eventName === 'last') fetch(`https://${GetParentResourceName()}/loading`, { method: 'POST', body: JSON.stringify({ first, all, name: GetParentResourceName() }) }); });
</script></body>)html"));
    pages.Open(PageFiles{"beta#loading", "load.html", 100000, beta, "{\"address\":\"1.2.3.4:30120\",\"facts\":{\"server\":{\"hostname\":\"Mi \\\"casa\\\"\"},\"handover\":{\"name\":\"Ana\"}}}"});
    pages.Say("beta#loading", "{\"eventName\":\"loadProgress\",\"loadFraction\":0.5}");
    Check(p.Wait([&] { return std::find(p.loaded.begin(), p.loaded.end(), "beta#loading") != p.loaded.end() && PixelAt(pages, 600, 300) == 0xFF0000FF; }), "it opens beside the page of its resource, over everything");
    pages.Say("beta#loading", "{\"eventName\":\"last\"}");
    Check(p.Wait([&] { return p.Got("beta", "loading") != nullptr; }, 5000), "it calls its resource");
    const std::string told = Body(p.Got("beta", "loading"));
    std::printf("  %s\n", told.c_str());
    Check(told.find("\\\"name\\\":\\\"Ana\\\"") != std::string::npos && told.find("\\\"serverAddress\\\":\\\"1.2.3.4:30120\\\"") != std::string::npos, "what the server hands over is there from the beginning");
    Check(told.find("vimpServer:Mi \\\"casa\\\"") != std::string::npos && told.find("loadProgress:0.5") != std::string::npos && told.find("\"name\":\"beta\"") != std::string::npos, "and its messages");
    pages.Close("beta#loading");
    Check(p.Wait([&] { return PixelAt(pages, 600, 300) != 0xFF0000FF; }, 5000), "it closes, and the page of its resource stays");
    pages.Say("beta", "{},\"t\":\"close\",\"id\":\"Alpha\"");
    pages.Say("beta", "1,\"t\":\"close\",\"id\":\"Alpha\",\"d\":1");
    Check(p.Wait([&] { return p.Logged("beta: a message for its page is not valid JSON"); }, 5000) && PixelAt(pages, 50, 50) == 0xFFFF0000, "what a resource writes is never an order: the page of the other is still there");

    std::printf("another size, and a fall\n");
    pages.Resize(1280, 720);
    Check(p.Wait([&] { uint32_t w = 0; pages.Borrow([&](const PictureReader& r, uint32_t) { w = r.Head()->width; }); return w == 1280 && PixelAt(pages, 50, 50) == 0xFFFF0000; }), "the picture follows the size of the game");
    const DWORD before = pages.Pid();
    p.calls.clear();
    const HANDLE process = OpenProcess(PROCESS_TERMINATE, FALSE, before);
    TerminateProcess(process, 9);
    CloseHandle(process);
    Check(p.Wait([&] { return pages.Pid() != before && p.Got("Alpha", "good") != nullptr; }), "if its process falls, the pages come back by themselves");
    pages.Close("beta");
    pages.Close("Alpha");
    Check(p.Wait([&] { return PixelAt(pages, 50, 50) == 0; }, 5000), "a page that closes leaves nothing on the screen");

    // On 2026-12-27 the page of the demonstration, dark and with nothing drawn, covered the whole game in grey.
    std::printf("dark pages\n");
    struct Dark { const char* name; const char* head; const char* scheme; };
    for (const Dark& d : {Dark{"night", "<style>:root{color-scheme:dark}</style>", "dark"}, Dark{"night2", "<meta name=\"color-scheme\" content=\"dark\">", "dark"},
             Dark{"night3", "<style>html{color-scheme:dark!important}</style>", "dark"}, Dark{"day", "<style>:root{color-scheme:light}</style>", "light"},
             Dark{"both", "<style>body{color-scheme:dark}</style>", "dark"}, Dark{"none", "", "normal"}}) {
        auto pack = std::make_shared<script::Package>();
        pack->files = {Put("p.html", std::string("<!doctype html><html><head>") + d.head + R"html(</head><body style="margin:0"><div style="width:100px;height:100px;background:#ff0000"></div><script>
addEventListener('load', () => setTimeout(() => { const s = getComputedStyle(document.body), t = document.createElement('i'); document.body.append(t);
fetch(`https://${GetParentResourceName()}/seen`, { method: 'POST', body: s.colorScheme + ' ' + getComputedStyle(t).color }); }, 50));
</script></body></html>)html")};
        p.calls.clear();
        pages.Open(PageFiles{d.name, "p.html", 0, pack});
        Check(p.Wait([&] { return p.Got(d.name, "seen") != nullptr && PixelAt(pages, 50, 50) == 0xFFFF0000; }, 8000), std::string(d.name) + ": it is drawn");
        const uint32_t empty = PixelAt(pages, 600, 300);
        const std::string seen = Body(p.Got(d.name, "seen"));
        std::printf("  %s: where there is nothing %08X, %s\n", d.name, empty, seen.c_str());
        Check(empty == 0, std::string(d.name) + ": and the game is seen where there is nothing");
        const bool white = seen.find("rgb(255, 255, 255)") != std::string::npos;
        Check(seen.rfind(d.scheme, 0) == 0 && white == (d.scheme[0] == 'd' && d.name[0] == 'n'), std::string(d.name) + ": with the colours it asked for");
        pages.Close(d.name);
        Check(p.Wait([&] { return PixelAt(pages, 50, 50) == 0; }, 5000), std::string(d.name) + ": closed");
    }
    pages.CloseAll();

    std::printf("another server\n");
    p.calls.clear();
    auto gamma = std::make_shared<script::Package>();
    gamma->files = {Put("p.html", "<script>fetch('https://Alpha/kept',{method:'POST',body:localStorage.getItem('mine')||'nothing'})</script>")};
    pages.Session("http://server.two");
    pages.Open(PageFiles{"Alpha", "p.html", 0, gamma});
    Check(p.Wait([&] { return p.Got("Alpha", "kept") != nullptr; }) && Body(p.Got("Alpha", "kept")) == "nothing", "what a page keeps is of one server");
    pages.Session("http://server.one");
    p.calls.clear();
    pages.Open(PageFiles{"Alpha", "p.html", 0, gamma});
    Check(p.Wait([&] { return p.Got("Alpha", "kept") != nullptr; }) && Body(p.Got("Alpha", "kept")) == "1", "and stays there: " + Body(p.Got("Alpha", "kept")));
    pages.CloseAll();
    if (failures != 0) for (const std::string& l : p.logs) std::printf("  log %s\n", l.c_str());
}

/// A page with nothing to be seen stops painting, and is back as soon as it has something. What is counted are its frames in each second.
void RestingPages(const std::wstring& exe) {
    std::printf("pages that rest\n");
    Pages pages;
    Player p(pages);
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\data");
    pages.Session("http://server.one");
    pages.Resize(640, 360);
    auto pack = std::make_shared<script::Package>();
    pack->files = {Put("p.html", R"html(<!doctype html><html><body style="margin:0"><div id="box" style="display:none;width:100px;height:100px;background:#ff0000"></div><p id="quiet" style="display:none"></p><script>
let frames = 0;
const tick = () => { ++frames; requestAnimationFrame(tick); };
tick();
setInterval(() => { quiet.textContent = frames; fetch(`https://${GetParentResourceName()}/beat`, { method: 'POST', body: String(frames) }); frames = 0; }, 1000);
addEventListener('message', ({ data }) => {
  if (data.box !== undefined) requestAnimationFrame(() => { box.style.display = data.box ? 'block' : 'none'; });
  if (data.later) setTimeout(() => {   // as jQuery does it: clear first, and a little less in each frame
    box.style.opacity = 0;
    box.style.display = 'block';
    const from = performance.now(), step = () => { box.style.opacity = Math.min(1, (performance.now() - from) / 300); if (box.style.opacity < 1) requestAnimationFrame(step); };
    requestAnimationFrame(step);
  }, data.later);
});
</script></body></html>)html")};
    const auto beat = [&](size_t n) {  // the frames of the second number n from now, or -1
        p.calls.clear();
        if (!p.Wait([&] { return p.calls.size() >= n; }, 8000)) return -1;
        return std::atoi(p.calls[n - 1].body.c_str());
    };
    const auto red = [&] { return PixelAt(pages, 50, 50) == 0xFFFF0000; };
    pages.Open(PageFiles{"sleepy", "p.html", 0, pack});
    Check(p.Wait([&] { return !p.calls.empty(); }), "rest: the page works");
    const int before = beat(1);
    Check(p.Wait([&] { return p.empty["sleepy"]; }, 10000), "rest: it says that nothing of it is seen");
    const int asleep = beat(3);
    std::printf("  frames in a second: %d, and %d while it rests\n", before, asleep);
    Check(before >= 20 && asleep >= 0 && asleep <= 2, "rest: and its frames stop, but not its clock");
    uint64_t at = GetTickCount64();
    pages.Say("sleepy", "{\"box\":true}");
    Check(p.Wait(red, 3000), "rest: a message brings it back");
    std::printf("  back in %d ms\n", int(GetTickCount64() - at));
    Check(!p.empty["sleepy"] && beat(2) >= 20, "rest: with its frames");
    pages.Say("sleepy", "{\"box\":false,\"later\":7000}");
    Check(p.Wait([&] { return p.empty["sleepy"] && !red(); }, 6500) , "rest: it goes again");
    Check(p.Wait(red, 6000), "rest: one that shows itself by its own clock is seen whole");
    pages.Say("sleepy", "{\"box\":false}");
    Check(p.Wait([&] { return p.empty["sleepy"]; }, 8000) && beat(2) <= 2, "rest: and rests again");
    pages.SetFocus("sleepy", true, true);
    Check(beat(3) >= 20 && p.empty["sleepy"], "rest: with the control it does not, although it is empty");
    pages.SetFocus("", false, false);
    Check(beat(3) <= 2, "rest: without it, it does");
    pages.Rest(false);
    Check(beat(3) >= 20, "rest: turned off, no page rests");
    pages.Rest(true);

    // What is seen of each page, one by one. A page that is taken for empty when it is not would go from the screen.
    struct Case { const char* name; const char* body; bool empty; };
    const Case cases[] = {
        {"text", "<p>hello</p>", false}, {"nothing", "", true}, {"hidden", "<div style='visibility:hidden'><b>a</b></div>", true}, {"child", "<div style='visibility:hidden'><b style='visibility:visible'>a</b></div>", false},
        {"clear", "<div style='opacity:0'><img width=50 height=50></div>", true}, {"red", "<div style='width:9px;height:9px;background:rgb(255,0,0)'></div>", false}, {"veil", "<div style='width:100vw;height:100vh;background:rgba(0,0,0,0)'></div>", true},
        {"shade", "<div style='width:0;height:0;box-shadow:20px 20px 0 9px #fff'></div>", false}, {"before", "<style>i::before{content:'';position:absolute;width:9px;height:9px;background:#fff}</style><i></i>", false},
        {"flat", "<div style='height:0'>text that does not fit</div>", false}, {"away", "<div style='position:fixed;left:-500px;width:90px'>drawer</div>", true}, {"canvas", "<canvas></canvas>", false}, {"border", "<div style='width:0;border-top:9px solid #fff;border-left:9px solid transparent'></div>", false},
        {"shadow", "<div id=s></div><script>s.attachShadow({mode:'open'}).innerHTML='<b>in</b>'</script>", false}, {"field", "<input style='background:none;border:0'>", false}, {"contents", "<div style='display:contents'>bare</div>", false},
        {"picture", "<div style='width:9px;height:9px;background:linear-gradient(red,blue)'></div>", false}, {"body", "<style>body{background:#123}</style>", false}, {"svg", "<svg width=20 height=20><circle r=9 cx=9 cy=9 /></svg>", false}};
    for (const Case& c : cases) {
        auto one = std::make_shared<script::Package>();
        one->files = {Put("p.html", std::string("<!doctype html><html><body>") + c.body + "</body></html>")};
        pages.Open(PageFiles{c.name, "p.html", 0, one});
    }
    p.Wait([&] { return std::all_of(std::begin(cases), std::end(cases), [&](const Case& c) { return !c.empty || p.empty[c.name]; }); }, 15000);
    p.Wait([] { return false; }, 2500);
    for (const Case& c : cases) Check(p.empty[c.name] == c.empty, std::string("rest: ") + c.name + (c.empty ? " is empty" : " is seen"));
    pages.CloseAll();
    if (failures != 0) for (const std::string& l : p.logs) std::printf("  log %s\n", l.c_str());
}

/// How big the player wants the letters: a page finds it, also the one that opens later, and its own scripts do not hear how it came.
void BigLetters(const std::wstring& exe) {
    std::printf("the letters of the player\n");
    Pages pages;
    Player p(pages);
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\data");
    pages.Session("http://server.one");
    pages.Resize(640, 360);
    auto pack = std::make_shared<script::Package>();
    pack->files = {Put("p.html", R"html(<!doctype html><html><body><p id="text" style="font-size:calc(20px * var(--scarlett-text, 1))">hello</p><script>
let heard = 0;
addEventListener('message', () => ++heard);
setInterval(() => fetch(`https://${GetParentResourceName()}/size`, { method: 'POST', body: getComputedStyle(text).fontSize + ' ' + heard }), 200);
</script></body></html>)html")};
    const auto says = [&](const std::string& name, const std::string& what, uint64_t ms = 10000) {
        p.calls.clear();
        return p.Wait([&] { return std::any_of(p.calls.begin(), p.calls.end(), [&](const auto& c) { return c.resource == name && c.body == what; }); }, ms);
    };
    pages.Open(PageFiles{"first", "p.html", 0, pack});
    Check(says("first", "20px 0", 60000), "letters: as the page has them");
    pages.Letters(130);
    Check(says("first", "26px 0"), "letters: bigger at once, and without a message for the page");
    pages.Open(PageFiles{"second", "p.html", 0, pack});
    Check(says("second", "26px 0"), "letters: also in a page that opens later");
    pages.Letters(100);
    Check(says("first", "20px 0") && says("second", "20px 0"), "letters: and back");
    pages.CloseAll();
    if (failures != 0) for (const std::string& l : p.logs) std::printf("  log %s\n", l.c_str());
}

/// The measures of the pages of the objects: what the game is asked for, and where each one is in the picture of all of them.
void BoardSizes() {
    std::printf("the measures of the pages of the objects\n");
    std::set<std::pair<int, int>> all;
    bool fit = true, shape = true, apart = true, odd = true;
    const int pages[][2] = {{1280, 720}, {1920, 1080}, {800, 600}, {512, 512}, {16, 16}, {4096, 16}, {16, 4096}, {1024, 768}, {400, 800}, {4096, 4096}, {0, -5}, {99999, 720}};
    for (const auto& page : pages)
        for (int slot = 0; slot < BoardSize::kCount; ++slot) {
            const BoardSize s = BoardSize::Of(slot, page[0], page[1]);
            const int left = slot % 2 * 1024, top = slot / 2 * 768;
            fit = fit && s.place.Any() && s.place.left == left && s.place.top == top && s.place.right <= left + 1024 && s.place.bottom <= top + 768;
            apart = apart && s.wide >= int(screen::kLeastSide) && s.high >= int(screen::kLeastSide) && s.wide <= 1022 && s.high <= 766;
            odd = odd && s.wide % 16 != 0 && s.high % 16 != 0;
            if (page[0] >= 400 && page[0] <= 1920) shape = shape && std::fabs(double(s.wide) / s.high * page[1] / page[0] - 1) < 0.05;
            all.insert({slot, s.wide * 10000 + s.high});
            for (int other = 0; other < slot; ++other) { const BoardSize o = BoardSize::Of(other, page[0], page[1]); apart = apart && (o.wide != s.wide || o.high != s.high); }
        }
    Check(fit, "boards: each page in its place of the picture");
    Check(apart && odd, "boards: no two textures measure the same, nor a round number");
    Check(shape, "boards: with the shape of the page");
    const BoardSize usual = BoardSize::Of(0, 1280, 720);
    Check(usual.wide == 1022 && usual.high == 574 && usual.place == Cut{0, 0, 1024, 576} && BoardSize::Of(3, 1280, 720).wide == 1010, "boards: the usual one");
}

/// Several pages of objects, for real, in their own process.
void BoardPages(const std::wstring& exe) {
    std::printf("pages of objects\n");
    Boards boards;
    std::mutex mu;
    std::vector<PageCall> calls;
    std::vector<std::string> logs;
    Boards::Plugin plugin;
    plugin.exe = exe;
    plugin.cache = g_dir + L"\\cache";
    plugin.store = g_dir + L"\\boards";
    plugin.log = [&](int level, const std::string& who, const std::string& text) { std::lock_guard<std::mutex> lock(mu); logs.push_back(std::to_string(level) + " " + who + ": " + text); };
    plugin.call = [&](PageCall& c) { std::lock_guard<std::mutex> lock(mu); calls.push_back(c); return true; };
    boards.Configure(std::move(plugin));
    boards.Session("http://server.one");
    const auto wait = [&](const std::function<bool()>& done, int ms = 30000) { for (const uint64_t end = GetTickCount64() + ms; GetTickCount64() < end; Sleep(10)) { std::lock_guard<std::mutex> lock(mu); if (done()) return true; } return false; };
    const auto at = [&](int x, int y) { uint32_t v = 0; boards.Picture().Borrow([&](const PictureReader& p, uint32_t) { if (x < int(p.Head()->width) && y < int(p.Head()->height)) std::memcpy(&v, p.Pixels() + size_t(y) * p.Head()->stride + size_t(x) * 4, 4); }); return v; };
    const auto called = [&](const std::string& name) { return std::find_if(calls.begin(), calls.end(), [&](const PageCall& c) { return c.name == name; }); };
    auto pack = std::make_shared<script::Package>();
    pack->files = {Put("tv.html", R"html(<!doctype html><html><body style="margin:0;background:#102030"><div id="box" style="position:absolute;right:0;bottom:0;width:100px;height:100px;background:#ff0000"></div><script>
const say = (name, body) => fetch(`https://${GetParentResourceName()}/${name}`, { method: 'POST', body: JSON.stringify(body) }).then(r => r.text());
addEventListener('message', ({ data }) => { box.style.background = data.colour; say('heard', [data.colour, innerWidth, innerHeight]).then(t => { document.title = t; say('answered', t); }); });
addEventListener('mousedown', e => say('down', [e.button, e.clientX, e.clientY]));
addEventListener('wheel', e => say('wheel', [Math.sign(e.deltaY)]));
</script></body></html>)html")};
    Check(boards.ProcessId() == 0, "boards: no process until one is on an object");
    boards.Open(0, "telly", "tv.html", pack, 1280, 720);
    boards.Open(3, "telly", "tv.html", pack, 800, 600);
    boards.Say(0, "{\"colour\":\"#00ff00\"}");
    boards.Show(0, true);
    boards.Show(3, true);
    Check(wait([&] { return boards.Loaded(0) && boards.Loaded(3); }), "boards: two pages of one resource");
    Check(wait([&] { return called("heard") != calls.end(); }, 5000) && called("heard")->body == "[\"#00ff00\",1280,720]" && called("heard")->resource == "telly" && called("heard")->number >= Boards::kFirstCall,
        "boards: a page has the measures that it asked for, and what was said before it was there arrives");
    int64_t number = 0;
    { std::lock_guard<std::mutex> lock(mu); if (called("heard") != calls.end()) number = called("heard")->number; }
    boards.Answer(number, 200, "Content-Type: text/plain\r\n", "fine");
    Check(wait([&] { return called("answered") != calls.end() && called("answered")->body == "\"fine\""; }, 5000), "boards: and its resource answers it");
    Check(wait([&] { return at(1000, 560) == 0xFF00FF00 && at(10, 10) == 0xFF102030 && at(1024 + 790, 768 + 590) == 0xFFFF0000 && at(1024 + 10, 768 + 10) == 0xFF102030; }, 5000), "boards: each one in its place, smaller if it does not fit");
    Check(at(1030, 10) == 0 && at(10, 600) == 0, "boards: and nothing where there is none");
    boards.Mouse(0, WM_MOUSEMOVE, 0, 0, 640, 360);
    boards.Mouse(0, WM_RBUTTONDOWN, MK_RBUTTON, 0, 640, 360);
    Check(wait([&] { return called("down") != calls.end(); }, 5000) && called("down")->body.compare(0, 9, "[2,640,36") == 0, "boards: the mouse, in pixels of the page: " + (calls.empty() ? "" : calls.back().body));
    boards.Mouse(0, WM_RBUTTONUP, 0, 0, 640, 360);
    boards.Mouse(0, WM_MOUSEWHEEL, 0, uint32_t(-120), 640, 360);
    Check(wait([&] { return called("wheel") != calls.end(); }, 5000) && called("wheel")->body == "[1]", "boards: and its wheel");
    Check(screen::GameScreen::Board(0).Is(1022, 574) && screen::GameScreen::Board(3).Is(1010, 766) && !screen::GameScreen::Board(1).On(), "boards: the textures of the game are looked for");
    boards.Show(3, false);
    Check(wait([&] { return !screen::GameScreen::Board(3).On(); }, 2000) && screen::GameScreen::Board(0).On(), "boards: not that of the one that nobody can see");
    boards.Show(3, true);
    Check(wait([&] { return screen::GameScreen::Board(3).On(); }, 2000), "boards: until somebody does");
    boards.Close(0);
    Check(wait([&] { return !screen::GameScreen::Board(0).On() && at(10, 10) == 0; }, 5000) && boards.Loaded(3), "boards: one is closed and the other goes on");
    boards.Session("http://server.two");
    Check(wait([&] { return boards.ProcessId() == 0 && !screen::GameScreen::Board(3).On(); }, 5000), "boards: another server, and nothing stays");
    boards.Stop();
    if (failures != 0) for (const std::string& l : logs) std::printf("  log %s\n", l.c_str());
}

/// Something of the home of the player: a place on this PC that writes down who comes. It answers everybody, as many routers do.
class AtHome {
public:
    AtHome() {
        WSADATA data{};
        WSAStartup(MAKEWORD(2, 2), &data);
        tcp_ = Open(SOCK_STREAM, tcpPort);
        udp_ = Open(SOCK_DGRAM, udpPort);
        listen(tcp_, 32);
        threads_.emplace_back([this] { for (SOCKET c; (c = accept(tcp_, nullptr, nullptr)) != INVALID_SOCKET;) { Answer(c); closesocket(c); } });
        threads_.emplace_back([this] { char b[2048]; while (recv(udp_, b, sizeof(b), 0) > 0) Write("udp"); });
    }
    ~AtHome() {
        closesocket(tcp_);
        closesocket(udp_);
        for (std::thread& t : threads_) t.join();
    }
    std::vector<std::string> Came() { std::lock_guard<std::mutex> lock(mu_); return came_; }
    bool Had(const std::string& what) { for (const std::string& c : Came()) if (c.find(what) != std::string::npos) return true; return false; }
    uint16_t tcpPort = 0, udpPort = 0;

private:
    static SOCKET Open(int kind, uint16_t& port) {
        const SOCKET s = socket(AF_INET, kind, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(at);
        bind(s, reinterpret_cast<sockaddr*>(&at), sizeof(at));
        getsockname(s, reinterpret_cast<sockaddr*>(&at), &size);
        port = ntohs(at.sin_port);
        return s;
    }
    void Write(const std::string& what) { std::lock_guard<std::mutex> lock(mu_); if (std::find(came_.begin(), came_.end(), what) == came_.end()) came_.push_back(what); }
    void Answer(SOCKET c) {
        const DWORD wait = 1000;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));
        std::string head;
        char b[4096];
        while (head.find("\r\n\r\n") == std::string::npos) {
            const int n = recv(c, b, sizeof(b), 0);
            if (n <= 0) break;
            head.append(b, size_t(n));
        }
        Write(head.empty() ? "tcp" : head.substr(0, head.find("\r\n")));
        const std::string answer = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nAccess-Control-Allow-Origin: *\r\nAccess-Control-Allow-Private-Network: true\r\nContent-Length: 4\r\nConnection: close\r\n\r\nhome";
        send(c, answer.data(), int(answer.size()), 0);
        shutdown(c, SD_SEND);
    }
    SOCKET tcp_ = INVALID_SOCKET, udp_ = INVALID_SOCKET;
    std::mutex mu_;
    std::vector<std::string> came_;
    std::vector<std::thread> threads_;
};

/// Every way that a page has of reaching another place. TCP and UDP are the ports of something at home.
const char* const kExplorer = R"html(<!doctype html><html><body><script>
const own = GetParentResourceName(), soon = (p, ms) => Promise.race([p, new Promise(ok => setTimeout(() => ok('no'), ms || 2500))]);
const tcp = TCP, udp = UDP, out = {};
const attempt = async f => { try { return await soon(f()); } catch { return 'no'; } };
const load = (tag, set) => new Promise(ok => { const e = document.createElement(tag); e.onload = () => ok('came'); e.onerror = () => ok('no'); set(e); document.body.append(e); });
const socket = url => new Promise(ok => { const s = new WebSocket(url); s.onopen = () => ok('open'); s.onclose = s.onerror = () => ok('no'); });
(async () => {
  for (const [name, host] of [['ip', '127.0.0.1'], ['name', 'localhost'], ['under', 'some.localhost'], ['number', '2130706433']]) {
    const at = 'http://' + host + ':' + tcp + '/' + name;
    out[name] = {
      fetch: await attempt(async () => (await fetch(at + '-fetch')).text()),
      blind: await attempt(async () => { await fetch(at + '-blind', { mode: 'no-cors' }); return 'sent'; }),
      socket: await attempt(() => socket('ws://' + host + ':' + tcp + '/' + name + '-socket')),
    };
  }
  const at = 'http://127.0.0.1:' + tcp + '/';
  out.picture = await attempt(() => load('img', e => { e.src = at + 'picture'; }));
  out.frame = await attempt(() => load('iframe', e => { e.src = at + 'frame'; }));
  out.script = await attempt(() => load('script', e => { e.src = at + 'script'; }));
  out.style = await attempt(() => load('link', e => { e.rel = 'stylesheet'; e.href = at + 'style'; }));
  out.events = await attempt(() => new Promise(ok => { const s = new EventSource(at + 'events'); s.onopen = () => ok('open'); s.onerror = () => { s.close(); ok('no'); }; }));
  out.worker = await attempt(() => new Promise(ok => { const w = new Worker(URL.createObjectURL(new Blob([`fetch('${at}worker').then(r => r.text()).then(t => postMessage(t), () => postMessage('no'))`]))); w.onmessage = e => ok(e.data); w.onerror = () => ok('no'); }));
  navigator.sendBeacon(at + 'beacon', 'x');
  load('link', e => { e.rel = 'preconnect'; e.href = at; });
  out.transport = await attempt(async () => { const t = new WebTransport('https://127.0.0.1:' + udp + '/transport'); await t.ready; return 'open'; });
  // Calls between browsers: what they ask for, and what they say of this PC.
  const seen = [];
  out.rtc = await attempt(async () => {
    const a = new RTCPeerConnection({ iceServers: [{ urls: 'stun:127.0.0.1:' + udp }, { urls: ['turn:127.0.0.1:' + udp, 'turn:127.0.0.1:' + tcp + '?transport=tcp'], username: 'a', credential: 'b' }] });
    const b = new RTCPeerConnection();
    a.onicecandidate = e => { if (e.candidate && e.candidate.candidate) seen.push(e.candidate.candidate); };
    a.createDataChannel('x');
    await a.setLocalDescription(await a.createOffer());
    await b.setRemoteDescription(a.localDescription);
    await b.setLocalDescription(await b.createAnswer());
    await a.setRemoteDescription(b.localDescription);
    await a.addIceCandidate({ candidate: 'candidate:1 1 udp 2122260223 127.0.0.1 ' + udp + ' typ host', sdpMid: '0', sdpMLineIndex: 0 });
    await a.addIceCandidate({ candidate: 'candidate:2 1 tcp 1518280447 127.0.0.1 ' + tcp + ' typ host tcptype passive', sdpMid: '0', sdpMLineIndex: 0 });
    return 'asked';
  });
  await new Promise(ok => setTimeout(ok, 2500));
  out.seen = seen;
  fetch(`https://${own}/explored`, { method: 'POST', body: JSON.stringify(out) });
})();
</script></body></html>)html";

std::string Explorer(const AtHome& home) {
    std::string page = kExplorer;
    for (const auto& [name, port] : {std::pair<std::string, uint16_t>{"TCP", home.tcpPort}, {"UDP", home.udpPort}}) page.replace(page.find("= " + name) + 2, 3, std::to_string(port));
    return page;
}

void TheHomeOfThePlayer(const std::wstring& exe) {
    std::printf("a page that looks for something at home\n");
    AtHome home;
    Pages pages;
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\profile");
    pages.Session("http://server.far");
    Player p(pages);
    pages.Resize(640, 360);
    auto pack = std::make_shared<script::Package>();
    pack->files = {Put("explorer.html", Explorer(home))};
    pages.Open(PageFiles{"explorer", "explorer.html", 0, pack});
    Check(p.Wait([&] { return p.Got("explorer", "explored") != nullptr; }, 90000), "the page tries everything");
    const std::string found = Body(p.Got("explorer", "explored"));
    std::printf("  %s\n", found.c_str());
    for (const std::string& c : home.Came()) Check(false, "at home somebody came: " + c);
    Check(found.find("\"seen\":[]") != std::string::npos, "and the page does not know the addresses of this PC");
    Check(p.Logged("explorer: may not connect to 127.0.0.1:") && p.Logged("explorer: may not connect to localhost:"), "it is written down, with who it was");
    Check(std::count_if(p.logs.begin(), p.logs.end(), [](const std::string& l) { return l.find("connect to 127.0.0.1:") != std::string::npos; }) == 1, "once");

    std::printf("the server is in this PC\n");
    const char* const knock = R"html(<script>const own = GetParentResourceName(), tell = (n, b) => fetch(`https://${own}/${n}`, { method: 'POST', body: b });
window.addEventListener('message', async e => { const at = '127.0.0.1:' + e.data.port + '/' + e.data.name;
  const text = await fetch('http://' + at).then(r => r.text(), () => 'no');
  const s = new WebSocket('ws://' + at + '-socket'); s.onclose = s.onerror = () => { s.onclose = s.onerror = null; tell(e.data.name, text); }; }); tell('here', '');</script>)html";
    pack->files.push_back(Put("knock.html", knock));
    AtHome other;
    pages.Server("127.0.0.1", home.tcpPort);
    pages.Open(PageFiles{"knock", "knock.html", 0, pack});
    Check(p.Wait([&] { return p.Got("knock", "here") != nullptr; }), "its page opens");
    const auto ask = [&](const AtHome& who, const std::string& name) {
        pages.Say("knock", "{\"port\":" + std::to_string(who.tcpPort) + ",\"name\":\"" + name + "\"}");
        p.Wait([&] { return p.Got("knock", name) != nullptr; }, 15000);
        return Body(p.Got("knock", name));
    };
    Check(ask(home, "web") == "home" && home.Had("GET /web HTTP/1.1") && home.Had("GET /web-socket"), "what the server answers reaches its page");
    Check(ask(other, "beside") == "no" && other.Came().empty(), "and nothing else of this PC does");
    pages.Server("203.0.113.7", home.tcpPort);
    Check(ask(home, "after") == "no" && !home.Had("after"), "another server: what was allowed is not any more");
    pages.Guard(false);
    Check(ask(other, "open") == "home" && other.Had("GET /open HTTP/1.1") && other.Had("GET /open-socket"), "the player opens it, without closing the page");
    pages.Guard(true);
    Check(ask(other, "closed") == "no" && !other.Had("closed"), "and closes it again");
    pages.CloseAll();
}

/// What the proxy does with what arrives, without a browser.
void WhereThePagesGo() {
    std::printf("where the pages go\n");
    for (const char* ip : {"127.0.0.1", "127.8.9.1", "10.1.2.3", "172.16.0.1", "172.31.255.1", "192.168.1.1", "169.254.169.254", "100.64.0.1", "0.0.0.0", "224.0.0.251", "255.255.255.255", "198.18.0.1",
             "::", "::1", "::ffff:127.0.0.1", "::ffff:192.168.1.1", "::7f00:1", "fe80::1", "fc00::1", "fd12:3456::1", "ff02::fb", "64:ff9b::c0a8:101", "2002:c0a8:101::1", "2001::1", "2001:db8::1"})
        Check(!IsPublic(IpOf(ip)), std::string("of a house: ") + ip);
    for (const char* ip : {"8.8.8.8", "172.15.0.1", "172.32.0.1", "192.167.1.1", "100.63.0.1", "100.128.0.1", "::ffff:8.8.8.8", "2606:4700::1111", "2a00:1450:4003::1", "64:ff9b::808:808"})
        Check(IsPublic(IpOf(ip)), std::string("of the internet: ") + ip);
    Check(IsNowhere(IpOf("home")) && IsNowhere(IpOf("1.2.3")) && IsNowhere(IpOf("")), "names are not addresses");

    Home home;
    home.Add(IpOf("192.168.1.20"), 24);
    home.Add(IpOf("26.10.20.30"), 8);
    home.Add(IpOf("2a0c:5a80:1:2::20"), 128);
    home.Add(IpOf("93.184.216.1"), 1);
    home.Add(IpOf("::1"), 128);
    Permit p;
    Check(!p.May(IpOf("26.99.1.1"), 80, home) && !p.May(IpOf("2a0c:5a80:1:2::1"), 80, home) && p.May(IpOf("2a0c:5a80:1:3::1"), 80, home), "whoever shares a network with this PC is at home, whatever its address");
    Check(p.May(IpOf("93.184.216.34"), 443, home) && !p.May(IpOf("93.184.216.1"), 443, home), "but the whole internet is not");
    p.server = IpOf("192.168.1.50");
    p.port = 27021;
    Check(p.May(IpOf("192.168.1.50"), 27021, home) && !p.May(IpOf("192.168.1.50"), 80, home) && !p.May(IpOf("192.168.1.1"), 27021, home) && !p.May(IpOf("127.0.0.1"), 27021, home), "a server at home: only it, and only where it answers");
    p.developing = {5173};
    Check(!p.May(IpOf("127.0.0.1"), 5173, home), "what is being written in this PC is only for a server of this PC");
    p.server = IpOf("192.168.1.20");
    Check(p.May(IpOf("127.0.0.1"), 5173, home) && p.May(IpOf("::1"), 27021, home) && !p.May(IpOf("127.0.0.1"), 80, home) && !p.May(IpOf("192.168.1.50"), 5173, home), "and then it is");
    p.away = true;
    Check(p.May(IpOf("127.0.0.1"), 27021, home) && p.May(IpOf("::1"), 27021, home) && !p.May(IpOf("127.0.0.1"), 5173, home), "a server that the launcher brings: only its web, and nothing else of this PC");
    p.away = false;
    Check(IsHomeName("router") && IsHomeName("nas.local") && IsHomeName("a.localhost") && IsHomeName("x.home.arpa") && !IsHomeName("example.com") && !IsHomeName("local.example.com") && !IsHomeName("::1"), "names of a house");

    Site s;
    s.hosts = {HostOf("cdn.example.com"), HostOf("https://API.example.org/v1?x"), HostOf("*.tiles.net")};
    Check(Declares(s, "cdn.example.com") && Declares(s, "api.example.org") && Declares(s, "a.b.tiles.net") && !Declares(s, "tiles.net") && !Declares(s, "eviltiles.net") && !Declares(s, "example.com"), "what a manifest declares");

    AtHome place;
    Proxy first, second;
    std::mutex mu;
    std::vector<std::string> told;
    const auto tell = [&](const std::string& host, uint16_t port, bool let) { std::lock_guard<std::mutex> lock(mu); told.push_back(host + ":" + std::to_string(port) + (let ? " yes" : " no")); };
    Check(first.Start(g_dir + L"\\net", tell) && second.Start(g_dir + L"\\net", tell) && first.Port() == second.Port(), "two games in one PC share the port");
    const auto say = [&](const std::string& what, bool leave = false) {
        const SOCKET c = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        at.sin_port = htons(first.Port());
        const DWORD wait = 5000;
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&wait), sizeof(wait));
        std::string out;
        if (connect(c, reinterpret_cast<sockaddr*>(&at), sizeof(at)) == 0) {
            send(c, what.data(), int(what.size()), 0);
            if (leave) shutdown(c, SD_SEND);
            char b[4096];
            for (int n; (n = recv(c, b, sizeof(b), 0)) > 0;) out.append(b, size_t(n));
        }
        closesocket(c);
        return out;
    };
    const std::string port = std::to_string(place.tcpPort), there = "127.0.0.1:" + port;
    for (const std::string& what : {"CONNECT " + there + " HTTP/1.1\r\n\r\n", "GET http://" + there + "/a HTTP/1.1\r\n\r\n", "CONNECT localhost:" + port + " HTTP/1.1\r\n\r\n", "CONNECT [::1]:" + port + " HTTP/1.1\r\n\r\n",
             "CONNECT [::ffff:127.0.0.1]:" + port + " HTTP/1.1\r\n\r\n"})
        Check(say(what).compare(0, 12, "HTTP/1.1 403") == 0, "refused: " + what.substr(0, what.find("\r\n")));
    Check(say("GET http://0x7f.1:" + port + "/a HTTP/1.1\r\nHost: example.com\r\n\r\n").find("home") == std::string::npos, "nor written in another way");
    for (const char* what : {"GET / HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n", "nothing\r\n\r\n", "CONNECT a:99999 HTTP/1.1\r\n\r\n", "CONNECT [::1 HTTP/1.1\r\n\r\n", "GET http:///a HTTP/1.1\r\n\r\n"})
        Check(say(what).compare(0, 12, "HTTP/1.1 400") == 0, std::string("not understood: ") + what);
    const size_t before = told.size();
    Check(say("CONNECT cfx-nui-alpha:443 HTTP/1.1\r\n\r\n").compare(0, 12, "HTTP/1.1 403") == 0 && say("CONNECT pages.scarlett.invalid:443 HTTP/1.1\r\n\r\n").compare(0, 12, "HTTP/1.1 403") == 0 && told.size() == before, "the names of the pages are of no network: nobody is asked for them, and it is not news");
    Check(place.Came().empty() && !told.empty(), "and nobody came");
    Permit here;
    here.server = IpOf("127.0.0.1");
    here.port = place.tcpPort;
    first.Allow(here);
    Check(say("GET http://" + there + "?q=1 HTTP/1.1\r\nHost: " + there + "\r\nProxy-Connection: keep-alive\r\nX-A: b\r\n\r\n").find("\r\n\r\nhome") != std::string::npos && place.Had("GET /?q=1 HTTP/1.1"), "the server of this PC answers");
    Check(say("CONNECT " + there + " HTTP/1.1\r\n\r\nGET /tunnel HTTP/1.1\r\n\r\n", true).find("home") != std::string::npos && place.Had("GET /tunnel HTTP/1.1"), "and through a tunnel, although this end closes first");
    const uint16_t was = first.Port();
    first.Stop();
    Check(say("x\r\n\r\n").empty() && second.Keep() && second.Port() == was && say("x\r\n\r\n").compare(0, 12, "HTTP/1.1 400") == 0, "when the first one ends, the other goes on in the same port");
}

/// The chat that comes with the server, written with the keyboard.
void ChatPage(const std::wstring& exe) {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) { std::printf("chat: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::printf("the chat\n");
    auto files = std::make_shared<script::Package>();
    for (const std::string name : {"index.html", "style.css", "complete.js", "app.js", "kit.woff2"}) {
        std::ifstream in(std::wstring(folder) + L"\\chat\\html\\" + std::wstring(name.begin(), name.end()), std::ios::binary);
        files->files.push_back(Put("html/" + name, std::string(std::istreambuf_iterator<char>(in), {})));
    }
    Pages pages;
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\profile");
    pages.Session("http://server.chat");
    Player p(pages);
    bool there = false;
    p.answer = [&](PageCall& c) {
        if (c.name != "ready") return false;
        pages.Answer(c.number, 200, "Content-Type: application/json", there ? R"({"on":true,"now":5000,"lines":[{"at":4000,"author":"Ana","text":"<img src=x>"}],"words":{},"settings":{"style":"window","time":15,"size":"normal","show":"auto"},
            "hints":[{"name":"/bring","help":"Here","params":[{"name":"player","type":"player"}]},{"name":"/brake","help":""}]})" : R"({"on":false})");
        return true;
    };
    pages.Resize(1280, 720);
    pages.Open(PageFiles{"chat", "html/index.html", 0, files});
    Check(p.Wait([&] { return std::count_if(p.calls.begin(), p.calls.end(), [](const PageCall& c) { return c.name == "ready"; }) >= 2; }, 15000) && PixelAt(pages, 100, 300) == 0, "chat: while it does not have it, it asks each second and nothing is seen");
    there = true;
    const uint32_t panel = 0xED1F1629;
    const auto close = [](uint32_t a, uint32_t b) { for (int s = 0; s < 32; s += 8) if (std::abs(int(a >> s & 255) - int(b >> s & 255)) > 3) return false; return true; };
    const auto seen = [&] { for (int y = 440; y < 497; ++y) if (PixelAt(pages, 60, y) != 0) return true; return false; };
    Check(p.Wait(seen, 8000) && PixelAt(pages, 300, 340) == 0, "chat: the line of before is seen, and nothing else");
    pages.SetFocus("chat", true, true);
    pages.Say("chat", R"({"type":"open","players":[{"id":3,"name":"Marta"},{"id":4,"name":"\u00cd\u00f1igo"}]})");
    Check(p.Wait([&] { return close(PixelAt(pages, 400, 300), panel); }, 5000), "chat: open, it has its window");
    const auto key = [&](uint32_t vk, wchar_t c = 0, uint32_t mods = 0) {
        const uint64_t scan = uint64_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)) << 16;
        pages.Key(WM_KEYDOWN, vk, scan | 1, mods);
        if (c) pages.Key(WM_CHAR, uint64_t(c), scan | 1, mods);
        pages.Key(WM_KEYUP, vk, scan | 0xC0000001u, mods);
        p.Wait([] { return false; }, 25);
    };
    const auto write = [&](const wchar_t* text) { for (; *text; ++text) key(UINT(VkKeyScanW(*text)) & 255, *text); };
    const auto sent = [&](const char* line) { const bool yes = p.Wait([&] { return p.Got("chat", "send") != nullptr; }, 5000) && p.Got("chat", "send")->body == std::string("{\"line\":\"") + line + "\"}"; if (!yes && p.Got("chat", "send")) std::printf("  %s\n", p.Got("chat", "send")->body.c_str()); p.calls.clear(); return yes; };
    const auto open = [&] { pages.Say("chat", R"({"type":"open","players":[{"id":3,"name":"Marta"},{"id":4,"name":"\u00cd\u00f1igo"}]})"); p.Wait([] { return false; }, 80); };
    write(L"\u00F1and\u00FA y pi\u00F1a");
    key(VK_RETURN, L'\r');
    Check(sent("\xC3\xB1" "and\xC3\xBA y pi\xC3\xB1" "a"), "chat: what is written goes, with its accents");
    open();
    write(L"/bri");
    key(VK_TAB, L'\t');
    write(L"\u00ED");
    key(VK_TAB, L'\t');
    key(VK_RETURN, L'\r');
    Check(sent("/bring \xC3\x8D\xC3\xB1igo"), "chat: Tab completes the order, and then the player");
    open();
    write(L"/br");
    key(VK_DOWN);
    key(VK_DOWN);
    key(VK_RETURN, L'\r');
    const bool waits = p.Got("chat", "send") == nullptr;
    write(L" 3");
    key(VK_RETURN, L'\r');
    Check(waits && sent("/bring 3"), "chat: the arrows choose, Enter writes it and does not send it yet");
    open();
    key(VK_UP);
    key(VK_UP);
    key(VK_RETURN, L'\r');
    Check(sent("/bring \xC3\x8D\xC3\xB1igo"), "chat: without a list, the arrows bring what was sent before");
    open();
    write(L"half");
    key(VK_ESCAPE);
    Check(p.Wait([&] { return p.Got("chat", "close") != nullptr; }, 5000), "chat: Escape closes it");
    open();
    write(L" way");
    key(VK_RETURN, L'\r');
    Check(sent("half way"), "chat: and what was not sent is still there");
    pages.Say("chat", R"({"type":"off"})");
    there = false;
    Check(p.Wait([&] { return !seen(); }, 5000), "chat: without it, nothing is seen");
    pages.CloseAll();
    if (failures != 0) for (const std::string& l : p.logs) std::printf("  log %s\n", l.c_str());
}

/// The page where the character is made. What the game does is answered here: a body that puts on whatever it is told.
void CharacterPage(const std::wstring& exe) {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) { std::printf("character: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::printf("the character\n");
    auto files = std::make_shared<script::Package>();
    for (const std::string name : {"index.html", "style.css", "catalogue.js", "people.js", "look.js", "app.js", "kit.woff2"}) {
        std::ifstream in(std::wstring(folder) + L"\\character\\html\\" + std::wstring(name.begin(), name.end()), std::ios::binary);
        files->files.push_back(Put("html/" + name, std::string(std::istreambuf_iterator<char>(in), {})));
    }
    Pages pages;
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\profile");
    pages.Session("http://server.looks");
    Player p(pages);
    std::string worn, body = "jason";
    std::vector<std::string> asked;
    p.answer = [&](PageCall& c) {
        if (c.name == "wear") { asked.push_back(c.body); const size_t at = c.body.find(':') + 1; worn = c.body.find("true") != std::string::npos ? "" : c.body.substr(at, c.body.find(',') - at); }
        else if (c.name == "body") body = c.body.find("lucia") != std::string::npos ? "lucia" : "ped", worn.clear();
        pages.Answer(c.number, 200, "Content-Type: application/json", "{\"ok\":true,\"body\":\"" + body + "\",\"worn\":[" + worn + "]}");
        return true;
    };
    pages.Resize(1280, 720);
    pages.Open(PageFiles{"character", "html/index.html", 0, files});
    Check(p.Wait([&] { return p.Got("character", "ready") != nullptr; }, 15000) && PixelAt(pages, 40, 300) == 0, "character: the page is there, and nothing is seen");
    const auto white = [&] { for (int y = 120; y < 560; ++y) if (PixelAt(pages, 30, y) == 0xFFFFFFFF && PixelAt(pages, 30, y + 8) == 0xFFFFFFFF) return y; return 0; };
    const std::string words = R"({"title":"Your character","him":"Him","her":"Her","street":"Somebody from the street","body":"Body","face":"Face","clothes":"Clothes","extras":"Extras","none":"None","as_is":"As it is","random":"Surprise me","enter":"Enter the server","save":"Keep it","wait":"One moment"})";
    pages.SetFocus("character", true, true);
    pages.Say("character", "{\"type\":\"open\",\"first\":true,\"language\":\"en\",\"words\":" + words + "}");
    Check(p.Wait([&] { return p.Got("character", "seen") != nullptr; }, 8000) && p.Wait([&] { return white() != 0; }, 5000), "character: open, it says that it is on the screen, and it is");
    const auto key = [&](uint32_t vk) {
        const uint64_t scan = uint64_t(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC)) << 16;
        pages.Key(WM_KEYDOWN, vk, scan | 1, 0);
        pages.Key(WM_KEYUP, vk, scan | 0xC0000001u, 0);
        p.Wait([] { return false; }, 60);
    };
    key(VK_RETURN);
    Check(p.Got("character", "body") == nullptr && p.Got("character", "done") == nullptr, "character: until the character is there, nothing is chosen");
    pages.Say("character", R"({"type":"start","body":"jason","worn":[]})");
    Check(p.Wait([&] { return p.Got("character", "look") != nullptr; }, 5000), "character: then it says what has to be looked at");
    key(VK_TAB); key(VK_TAB);
    for (int i = 0; i < 3; ++i) key(VK_RIGHT);  // along the list
    Check(p.Wait([&] { return !asked.empty(); }, 5000) && !p.Wait([&] { return asked.size() > 1; }, 900), "character: going along a list, only the last one is put on");
    key(VK_ESCAPE);
    Check(p.Got("character", "cancel") == nullptr, "character: the first time there is no going back");
    for (int i = 0; i < 12 && p.Got("character", "done") == nullptr; ++i) { key(VK_UP); if (i == 0) key(VK_RETURN); }
    Check(p.Wait([&] { return p.Got("character", "done") != nullptr; }, 5000) && p.Got("character", "done")->body == "{\"pieces\":[" + worn + "]}" && !worn.empty(), "character: the button of the end keeps what it wears");
    pages.Say("character", R"({"type":"close"})");
    Check(p.Wait([&] { return PixelAt(pages, 40, 300) == 0; }, 5000), "character: closed, only the game is seen");
    p.calls.clear();
    pages.Say("character", "{\"type\":\"open\",\"first\":false,\"language\":\"es\",\"words\":" + words + "}");
    pages.Say("character", R"({"type":"start","body":"lucia","worn":[]})");
    p.Wait([&] { return p.Got("character", "seen") != nullptr; }, 5000);
    key(VK_ESCAPE);
    Check(p.Wait([&] { return p.Got("character", "cancel") != nullptr; }, 5000), "character: later, Escape leaves it as it was");
    pages.CloseAll();
    if (failures != 0) for (const std::string& l : p.logs) std::printf("  log %s\n", l.c_str());
}

/// The pages of the official resources, as they are in ScarlettServer/bazaar, drawn and touched for real.
void BazaarPages(const std::wstring& exe) {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("bazaar: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::printf("the pages of the bazaar\n");
    const auto package = [&](const std::string& id, std::initializer_list<const char*> names) {
        auto out = std::make_shared<script::Package>();
        for (const std::string name : names) {
            std::ifstream in(std::wstring(folder) + L"\\" + std::wstring(id.begin(), id.end()) + L"\\html\\" + std::wstring(name.begin(), name.end()), std::ios::binary);
            out->files.push_back(Put("html/" + name, std::string(std::istreambuf_iterator<char>(in), {})));
        }
        return out;
    };
    Pages pages;
    pages.Configure(exe, g_dir + L"\\cache", g_dir + L"\\profile");
    pages.Session("http://server.two");
    Player p(pages);
    pages.Resize(1280, 720);
    pages.Open(PageFiles{"scarlett-phone", "html/index.html", 0, package("scarlett-phone", {"index.html", "style.css", "app.js", "kit.woff2", "dusk.webp", "night.webp"})});
    pages.Open(PageFiles{"scarlett-garage", "html/index.html", 0, package("scarlett-garage", {"index.html", "style.css", "cars.js", "app.js", "kit.woff2"})});
    const auto click = [&](int x, int y) {
        pages.Mouse(WM_MOUSEMOVE, 0, 0, x, y);
        pages.Mouse(WM_LBUTTONDOWN, MK_LBUTTON, 0, x, y);
        pages.Mouse(WM_LBUTTONUP, 0, 0, x, y);
    };
    const auto body = [&](const char* resource, const char* name) { const PageCall* c = p.Got(resource, name); return c ? c->body : std::string(); };
    const std::string state = "{\"cash\":5000,\"bank\":15000,\"most\":10,\"cars\":[]}";
    const std::string open = "{\"type\":\"open\",\"view\":\"shop\",\"language\":\"es\",\"words\":{\"buy\":\"Comprar por {0}\"},\"shop\":[{\"model\":\"sultan\",\"name\":\"Emperor Sultan\",\"price\":12000,\"kind\":\"sedan\"}],\"state\":" + state;

    pages.Say("scarlett-garage", open + "}");
    pages.SetFocus("scarlett-garage", true, true);
    Check(p.Wait([&] { return p.Got("scarlett-garage", "opened") != nullptr; }), "garage: the page opens and says so");
    Check(p.Wait([&] { return PixelAt(pages, 900, 560) == 0xFF1B1226 && PixelAt(pages, 260, 185) == 0xFFFFFFFF && PixelAt(pages, 580, 522) == 0xFFD93A4C; }, 8000) && PixelAt(pages, 60, 60) == 0, "garage: the panel is seen, and the game around it");
    click(620, 534);
    Check(p.Wait([&] { return p.Got("scarlett-garage", "order") != nullptr; }, 5000) && body("scarlett-garage", "order") == "{\"order\":\"buy\",\"about\":\"sultan\"}", "garage: the button buys");
    click(620, 534);
    p.Wait([] { return false; }, 300);
    Check(std::count_if(p.calls.begin(), p.calls.end(), [](const PageCall& c) { return c.name == "order"; }) == 1, "garage: and not twice before the server answers");
    pages.Key(WM_KEYDOWN, VK_ESCAPE, 0x00010001, 0);
    pages.Key(WM_KEYUP, VK_ESCAPE, 0xC0010001u, 0);
    Check(p.Wait([&] { return p.Got("scarlett-garage", "close") != nullptr; }, 5000), "garage: Escape asks to close it");
    pages.Say("scarlett-garage", "{\"type\":\"close\"}");
    Check(p.Wait([&] { return PixelAt(pages, 640, 135) == 0; }, 5000), "garage: closed, only the game is seen");

    const std::string phone = "{\"type\":\"phone\",\"shown\":true,\"language\":\"es\",\"words\":{},\"hour\":12,\"minute\":5,\"bar\":\"#123139\",\"frame\":{\"right\":4,\"bottom\":4,\"height\":76,\"width\":36.48,\"edge\":1.1,\"bar\":3.6},\"icons\":[{\"id\":\"garage\",\"label\":\"Garaje\",\"icon\":\"car\",\"color\":\"#C93A4B\"}]";
    pages.Say("scarlett-phone", phone + ",\"inside\":false}");
    pages.SetFocus("scarlett-phone", true, true);
    // The light on an icon changes its color a little, so it is looked for by how close it is.
    const auto red = [&](int y) {
        const uint32_t c = PixelAt(pages, 1022, y);
        return c >> 24 == 0xFF && std::abs(int(c >> 16 & 255) - 0xC9) < 12 && std::abs(int(c >> 8 & 255) - 0x3A) < 24 && std::abs(int(c & 255) - 0x4B) < 24;
    };
    int row = 0;
    Check(p.Wait([&] { for (row = 560; row < 640; ++row) if (red(row) && red(row + 8)) return true; return false; }, 8000), "phone: its icon is seen");
    click(1022, row);
    Check(p.Wait([&] { return p.Got("scarlett-phone", "touch") != nullptr; }, 5000) && body("scarlett-phone", "touch") == "{\"id\":\"garage\"}", "phone: touching it says which one");

    // The garage inside of the phone: the frame of one, and the content of the other over it.
    pages.Say("scarlett-phone", phone + ",\"inside\":true}");
    pages.Layer("scarlett-garage", 10);
    pages.Say("scarlett-garage", open + ",\"place\":{\"right\":5.1,\"bottom\":5.1,\"width\":34.28,\"height\":70.2}}");
    pages.SetFocus("scarlett-garage", true, true);
    Check(p.Wait([&] { return PixelAt(pages, 992, 400) == 0xFF17121D && PixelAt(pages, 1120, 655) == 0xFF150B22 && PixelAt(pages, 1015, 412) == 0xFFFF86B4; }, 8000), "phone: the garage is inside of its frame");
    p.calls.clear();
    click(1120, 670);
    Check(p.Wait([&] { return p.Got("scarlett-garage", "close") != nullptr; }, 5000), "phone: the bar at the bottom goes back");
    // The icons with the arrows, as the gamepad does.
    const auto key = [&](int vk) {
        const uint64_t at = uint64_t(MapVirtualKeyW(UINT(vk), MAPVK_VK_TO_VSC)) << 16 | (vk >= VK_LEFT && vk <= VK_DOWN ? 1ull << 24 : 0ull) | 1ull;
        pages.Key(WM_KEYDOWN, WPARAM(vk), at, 0);
        if (vk == VK_RETURN) pages.Key(WM_CHAR, L'\r', at, 0);
        pages.Key(WM_KEYUP, WPARAM(vk), at | 3ull << 30, 0);
    };
    pages.Say("scarlett-garage", "{\"type\":\"close\"}");
    pages.Say("scarlett-phone", "{\"type\":\"phone\",\"shown\":false,\"icons\":[]}");
    pages.Say("scarlett-phone", phone.substr(0, phone.size() - 1) + ",{\"id\":\"bank\",\"label\":\"Banco\",\"icon\":\"money\",\"color\":\"#3E7D5A\"}],\"inside\":false}");
    pages.SetFocus("scarlett-phone", true, true);
    p.calls.clear();
    Check(p.Wait([&] { return red(row); }, 8000), "phone: it is seen again");
    p.Wait([] { return false; }, 150);  // Windows passes the keyboard from one page to another in its own time
    key(VK_RIGHT);  // the first one is already chosen
    key(VK_RETURN);
    p.Wait([&] { return p.Got("scarlett-phone", "touch") != nullptr; }, 5000);
    Check(body("scarlett-phone", "touch") == "{\"id\":\"bank\"}", "phone: the arrows and Enter open an icon: " + body("scarlett-phone", "touch"));
    pages.Say("scarlett-phone", "{\"type\":\"phone\",\"shown\":false,\"icons\":[]}");

    // The applications that share the kit, with the arrows and Enter only, up to an order for the server.
    struct App { const char *resource, *app, *state; std::vector<int> keys; std::string order; };
    const std::vector<App> apps = {
        {"scarlett-bank", "bank", R"({"cash":5000,"bank":15000,"number":"5550142","least":1,"most":100000,"deposit":true,"moves":[],"people":[]})", {VK_RIGHT, VK_RETURN, VK_DOWN, VK_DOWN, VK_RETURN, VK_DOWN, VK_RETURN}, R"({"order":"deposit","about":{"amount":5000})"},
        {"scarlett-contacts", "contacts", R"({"number":"5550142","longest":240,"messages":true,"places":true,"bank":true,"blocked":[],"contacts":[],"chats":[],"people":[{"number":"5550177","name":"Ana","near":true}]})", {VK_RETURN}, R"({"order":"share")"},
        {"scarlett-groups", "group", R"({"me":1,"most":6,"safe":true,"invitation":"Ana","members":[],"people":[],"talk":[]})", {VK_DOWN, VK_RETURN}, R"({"order":"accept")"},
        {"scarlett-races", "races", R"({"me":1,"may":true,"laps":10,"wait":30,"fewest":4,"tracks":[{"name":"port","points":4,"km":1.5,"loop":true,"shape":[[0,0],[9,0],[9,9],[0,9]]}],"races":[{"id":1,"track":"port","laps":1,"by":"Ana","open":true,"starts":20,"racers":0}],"race":{"id":1,"track":"port","laps":1,"by":"Ana","open":true,"starts":20,"total":4,"racers":[]}})", {VK_RETURN}, R"({"order":"join")"},
    };
    for (const App& a : apps) {
        pages.Open(PageFiles{a.resource, "html/index.html", 0, package(a.resource, {"index.html", "style.css", "kit.css", "kit.js", "app.js", "kit.woff2"})});
        p.calls.clear();
        pages.Say(a.resource, std::string("{\"type\":\"open\",\"app\":\"") + a.app + "\",\"language\":\"es\",\"words\":{},\"place\":{\"right\":4,\"bottom\":4,\"width\":34,\"height\":57.24,\"round\":0}}");
        pages.SetFocus(a.resource, true, true);
        const bool opened = p.Wait([&] { return p.Got(a.resource, "opened") != nullptr; });
        pages.Say(a.resource, std::string("{\"type\":\"state\",\"state\":") + a.state + "}");
        p.Wait([] { return false; }, 250);
        p.calls.clear();
        for (const int k : a.keys) { key(k); p.Wait([] { return false; }, 60); }
        const bool asked = p.Wait([&] { return std::any_of(p.calls.begin(), p.calls.end(), [&](const PageCall& c) { return c.resource == a.resource && c.name == "order" && c.body.rfind(a.order, 0) == 0; }); }, 5000);
        Check(opened && asked, std::string(a.app) + ": its page opens, and with the arrows and Enter it asks the server: " + body(a.resource, "order"));
        for (int i = 0; i < 4 && !p.Got(a.resource, "close"); ++i) { key(VK_ESCAPE); p.Wait([] { return false; }, 80); }
        Check(p.Got(a.resource, "close") != nullptr, std::string(a.app) + ": and Escape goes back until it closes");
        pages.Close(a.resource);
    }
    for (const std::string& l : p.logs) if (l[0] != '0') Check(false, "bazaar: a page complains: " + l);
}

}  // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    wchar_t temp[MAX_PATH], plugins[MAX_PATH];
    GetTempPathW(MAX_PATH, temp);
    g_dir = std::wstring(temp) + L"scarlett_nui_check_" + std::to_wstring(GetCurrentProcessId());
    CreateDirectoryW(g_dir.c_str(), nullptr);
    if (GetEnvironmentVariableW(L"SCARLETT_PLUGINS", plugins, MAX_PATH) == 0) wcscpy_s(plugins, L"plugins");
    const std::string only = argc > 1 ? argv[1] : "";
    if (only == "real") { RealPages(std::wstring(plugins) + L"\\ScarlettNui.exe"); std::printf("%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1; }
    if (only == "character") { CharacterPage(std::wstring(plugins) + L"\\ScarlettNui.exe"); std::printf("%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1; }
    if (only != "boards") BigLetters(std::wstring(plugins) + L"\\ScarlettNui.exe");
    if (only == "letters") { std::printf("%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1; }
    if (only != "boards") RestingPages(std::wstring(plugins) + L"\\ScarlettNui.exe");
    if (only == "rest") { std::printf("%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1; }
    BoardSizes();
    BoardPages(std::wstring(plugins) + L"\\ScarlettNui.exe");
    if (only == "boards") { std::printf("%d checks, %d failures\n", checks, failures); return failures == 0 ? 0 : 1; }
    Rules();
    WhereThePagesGo();
    WhoHasTheControl();
    WhenTheLoadingEnds();
    HowFarTheBarIs();
    TheTitleIsPassed();
    Pictures();
    RealPages(std::wstring(plugins) + L"\\ScarlettNui.exe");
    TheHomeOfThePlayer(std::wstring(plugins) + L"\\ScarlettNui.exe");
    ChatPage(std::wstring(plugins) + L"\\ScarlettNui.exe");
    CharacterPage(std::wstring(plugins) + L"\\ScarlettNui.exe");
    BazaarPages(std::wstring(plugins) + L"\\ScarlettNui.exe");
    std::printf("%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
