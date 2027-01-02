// SPDX-License-Identifier: Apache-2.0
// Development tool: the client side of the scripts, with the real engine and an invented game and server.
// Build and run: selfcheck.ps1. It needs ../../plugins/scarlett_script.dll.
#define SCARLETT_FAKE_GAME
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <sstream>
#include <filesystem>
#include <windows.h>

#include "fake_game.h"
#include "CamGate.h"
#include "GamePrompt.h"
#include "ScriptTurn.h"
#include "ScriptPainter.h"
#include "ScriptWorld.h"
#include "fake_person.h"

#include <cstdio>
#include <random>

using namespace scarlett;
using namespace scarlett::script;
using abi::NativeHandle;

static int g_failed = 0;
static const std::vector<std::string>* g_log = nullptr;  // written after a failure
static void Check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str());
    if (!ok) { ++g_failed; if (g_log) for (const std::string& l : *g_log) std::printf("     | %s\n", l.c_str()); }
}

static Bytes B(const std::string& s) { return Bytes(s.begin(), s.end()); }
static std::string Hex(const Bytes& b) { return net::crypto::ToHex(b.data(), b.size()); }
static std::string Hex32(uint64_t v) { char t[16]; std::snprintf(t, sizeof(t), "%08X", uint32_t(v)); return t; }
static Bytes Raw(const std::string& hex) {
    Bytes b;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) b.push_back(uint8_t(std::stoul(hex.substr(i, 2), nullptr, 16)));
    return b;
}
static Bytes DigestOf(const Bytes& b) { const auto h = net::crypto::Sha256(b.data(), b.size()); return Bytes(h.begin(), h.end()); }

// ---------------------------------------------------------------- the bytes of the channel

/// The same vectors are in ScriptWireTests.cs of ScarlettServer.
static void Wire() {
    Bytes digest;
    for (int i = 0; i < 32; ++i) digest.push_back(uint8_t(i));
    const auto make = [](MessageKind kind, const char* name = "", const char* key = "", const char* text = "", uint32_t number = 0, Bytes data = {}) {
        Message m;
        m.kind = kind; m.name = name; m.key = key; m.text = text; m.number = number; m.data = std::move(data);
        return m;
    };
    const std::pair<Message, std::string> vectors[] = {
        {make(MessageKind::Begin, "", "", "", 0x12345678), "0078563412"},
        {make(MessageKind::ResourceStart, "carz", "", "", 0, digest), "01046361727a" "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"},
        {make(MessageKind::ResourceStop, "carz"), "02046361727a"},
        {make(MessageKind::Event, "ha\xC3\xB1o", "", "", 0, {0x92, 1, 3}), "03056861c3b16f920103"},
        {make(MessageKind::BagSet, "global", "score", "", 0, {0xA1, 0x3A}), "0406676c6f62616c0573636f7265a13a"},
        {make(MessageKind::BagDrop, "entity:7"), "0508656e746974793a37"},
        {make(MessageKind::Convar, "mote", "", "h\xC3\xB3la"), "06046d6f7465050068c3b36c61"},
        {make(MessageKind::PlayerIn, "Jo", "abc", "", 268), "070c0103616263024a6f"},
        {make(MessageKind::PlayerOut, "", "", "", 268), "080c01"},
        {make(MessageKind::ClientEvent, "sign", "", "", 0, {0x90}), "21047369676e90"},
        {make(MessageKind::ClientBagSet, "player:3", "job", "", 0, {0xC0}), "2208706c617965723a33036a6f62c0"},
        {make(MessageKind::ClientCommand, "", "", "roll 6"), "230600726f6c6c2036"},
        {make(MessageKind::ResourceReport, "carz", "", "boom", 2), "24046361727a0204626f6f6d"},
    };
    bool ok = true;
    for (const auto& v : vectors) {
        Message back;
        const Bytes raw = Raw(v.second);
        ok = ok && Hex(Encode(v.first)) == v.second && Decode(raw, back) && Encode(back) == raw;
        for (size_t n = 0; n < raw.size(); ++n) Decode(Bytes(raw.begin(), raw.begin() + ptrdiff_t(n)), back);
    }
    Check(ok, "wire: the same bytes as the server");

    Hello h;
    const Bytes hello = EncodeHello(Hello{true, 0xAABBCCDDu, 7, 1});
    Check(Hex(hello) == "0101ddccbbaa0700" && DecodeHello(hello, h) && h.on && h.generation == 0xAABBCCDDu && h.player == 7, "wire: offer of the server");
    Check(!DecodeHello(Bytes(hello.begin(), hello.end() - 1), h), "wire: an offer cut short is refused");

    LoadScreen screen, back;
    screen.resource = "carz";
    screen.manual = screen.cursor = true;
    for (int i = 0; i < 32; ++i) screen.digest.push_back(uint8_t(i));
    screen.facts = "{\"a\":\"\xC3\xB1\"}";
    const Bytes wire = EncodeLoadScreen(screen);
    Check(Hex(wire) == "0103000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f046361727a7b2261223a22c3b1227d", "wire: the loading screen, the same bytes as the server");
    Check(DecodeLoadScreen(wire, back) && back.resource == "carz" && back.manual && back.cursor && back.digest == screen.digest && back.facts == screen.facts, "wire: the loading screen is read");
    Check(!DecodeLoadScreen(Bytes(wire.begin(), wire.begin() + 37), back) && !DecodeLoadScreen({}, back) && IsScriptTag(kTagLoadScreen), "wire: one cut short is refused");

    Bytes big(2500);
    for (size_t i = 0; i < big.size(); ++i) big[i] = uint8_t(i);
    const auto parts = Split(big);
    Assembler all(4000), small(2000);
    ok = parts.size() == 3 && parts[0][0] == 1 && parts[1][0] == 0 && parts[2][0] == 2 && !all.Add(parts[1]) && !all.Add(parts[0]) && !all.Add(parts[1]);
    const auto whole = all.Add(parts[2]);
    ok = ok && whole && *whole == big && !all.Add(parts[2]);
    for (const Bytes& p : parts) ok = !small.Add(p) && ok;
    Check(ok, "wire: a long message in parts, and one over the limit is thrown away");

    std::mt19937 random(7);
    const Bytes good = mp::Writer().Array(5).Int(-70000).Text(std::string(300, 'x')).Number(2.5).Vector({1, 2, 3}).Map(1).Text("k").Bool(true).Take();
    int refused = 0;
    for (int i = 0; i < 20000; ++i) {
        Bytes bad(good.begin(), good.begin() + ptrdiff_t(random() % good.size()));
        for (unsigned k = random() % 4; k > 0 && !bad.empty(); --k) bad[random() % bad.size()] = uint8_t(random());
        try { mp::Reader r(bad); while (!r.End()) r.Raw(); } catch (const mp::Error&) { ++refused; }
    }
    Check(refused > 1000 && mp::IsOneValue(good) && !mp::IsOneValue(Bytes{0xDD, 0x7F, 0xFF, 0xFF, 0xFF}) && !mp::IsOneValue(Bytes(5000, 0x91)), "wire: values broken at random never break the reader");
}

// ---------------------------------------------------------------- an invented server and game

struct Offer {
    std::map<std::string, Bytes> blobs;
    std::mutex mu;
    int asked = 0, failures = 0;
    int msAway = 0;  // a server that is far
    std::atomic<int> onTheWay{0}, most{0};

    std::string Put(const Bytes& b) { std::lock_guard<std::mutex> lock(mu); const std::string sha = HexOf(b); blobs[sha] = b; return sha; }
    bool Fetch(const std::string& sha, uint64_t max, Bytes& out) {
        if (msAway > 0) {
            const int now = ++onTheWay;
            for (int was = most; now > was && !most.compare_exchange_weak(was, now);) {}
            Sleep(DWORD(msAway));
            --onTheWay;
        }
        std::lock_guard<std::mutex> lock(mu);
        ++asked;
        if (failures > 0) { --failures; return false; }
        const auto it = blobs.find(sha);
        if (it == blobs.end() || it->second.size() > max) return false;
        out = it->second;
        return true;
    }
    /// The digest of a resource with these scripts, and other lines for its list.
    Bytes Resource(const std::string& id, const std::vector<std::string>& scripts, const std::string& more = "") {
        std::string text = "scarlett-package 1\nid " + id + "\nversion 1.0\n";
        int n = 0;
        for (const std::string& s : scripts) text += "script " + Put(B(s)) + " " + std::to_string(s.size()) + " client" + (n++ ? std::to_string(n) : "") + (s.compare(0, 4, "//js") == 0 ? ".js" : ".lua") + "\n";
        const Bytes list = B(text + more);
        Put(list);
        return DigestOf(list);
    }
};

struct FakeLink : GameLink {
    NativeHandle me{1, 1}, other{2, 1}, car{3, 1};
    std::vector<std::string> log;
    std::string called;
    uint64_t calledHash = 0;
    Cells last;
    uint64_t answer[4]{};
    uint64_t written[kMaxPointers][2]{};
    bool simulates = true;
    std::function<bool(const std::string&, const Cells&, uint64_t*)> play;  // a game that answers
    std::set<std::string> talking;
    double voice = -1;
    int cleared = 0, left = 0;

    std::vector<Seen> around, objects;
    std::vector<SpawnOrder> orders;
    std::vector<uint64_t> dropped, worn, wearing;
    std::vector<NativeHandle> unmade;
    int wait = 3, waited = 0, model = 0, draws = 0, holds = 0;
    bool whole = false, menu = false, gate = true;
    uint64_t wantModel = 0;
    std::vector<Shape> shapes;
    Presence presence;
    std::map<std::string, VoiceTone> tones;
    std::string language, armed;

    std::vector<Seen> Around(bool o) override { return o ? objects : around; }
    bool MenuOpen() override { return menu; }
    std::vector<double> sticks;
    bool Sticks(double axes[4]) override { if (sticks.size() != 4) return false; std::copy(sticks.begin(), sticks.end(), axes); return true; }
    std::string Language() override { return language; }
    uint64_t Make(const SpawnOrder& o) override { orders.push_back(o); waited = 0; scarlett::ownmodel::Gate::Ask(o.model); return orders.size(); }
    SpawnAnswer MadeNow(uint64_t ticket) override {
        SpawnAnswer a;
        if (++waited < wait || scarlett::ownmodel::Gate::Waits(orders[size_t(ticket - 1)].model)) return a;
        a.state = orders[size_t(ticket - 1)].model == 0xBAD000000000ull ? SpawnAnswer::Failed : SpawnAnswer::Made;
        a.why = "the game refused it";
        a.entity = NativeHandle{1000 + ticket, 1};
        return a;
    }
    void DropMade(uint64_t t) override { dropped.push_back(t); }
    void Unmake(SpawnKind, NativeHandle h) override { unmade.push_back(h); }
    bool Arm(NativeHandle h, uint32_t w, int32_t r, bool hand) override { armed = std::to_string(h.lo) + " " + std::to_string(w) + " " + std::to_string(r) + (hand ? " hand" : ""); return true; }
    bool ChangeModel(uint64_t m) override { wantModel = m; model = 1; return true; }
    int ModelState() override { return model; }
    std::vector<uint64_t> Worn() override { return worn; }
    bool Wear(const std::vector<uint64_t>& k, bool w) override { wearing = k; whole = w; ++dressed; if (dresses) Dress(k, w); return true; }
    /// What a shop has, and the category of any piece. The fake game puts on what it is told when `dresses` says so.
    std::optional<scarlett::clothes::Found> shop;
    std::map<uint32_t, uint32_t> kinds;
    bool dresses = false, slowShop = false;
    int dressed = 0;
    void Dress(const std::vector<uint64_t>& k, bool all) {
        if (all) { worn = k; return; }
        for (const uint64_t one : k) {
            worn.erase(std::remove_if(worn.begin(), worn.end(), [&](uint64_t w) { return kinds[uint32_t(w)] == kinds[uint32_t(one)]; }), worn.end());
            worn.push_back(one);
        }
    }
    const scarlett::clothes::Found* Clothes(bool now) override { return shop && (now || !slowShop) ? &*shop : nullptr; }
    std::vector<uint32_t> KindsOf(const std::vector<uint64_t>& keys) override { std::vector<uint32_t> out; for (const uint64_t k : keys) { const auto it = kinds.find(uint32_t(k)); out.push_back(it == kinds.end() ? 0 : it->second); } return out; }
    void Draw(std::vector<Shape>&& s) override { shapes = std::move(s); ++draws; }
    std::string screen;            // the measures and the line of the card, or nothing if there is none
    NativeHandle carried{};
    std::string ScreenCard(uint32_t w, uint32_t h, const std::string& line) override { if (w < 64) return "too small"; screen = std::to_string(w) + "x" + std::to_string(h) + " " + line; return {}; }
    void ScreenOff() override { screen.clear(); log.push_back("screen off"); }
    bool ScreenState(std::string& text) override { text = "the state of " + screen; return !screen.empty(); }
    NativeHandle Carried(uint64_t which, std::string& how) override { how = carried.IsValid() ? "in the hand" : "nothing with " + std::to_string(which); return carried; }
    void ShowPresence(const Presence& p) override { presence = p; }
    phone::Order inPhone;          // what the resources want in the phone of the game
    phone::Now phoneNow;
    std::vector<std::string> taps;
    int phoneTold = 0;
    void PhoneWants(const phone::Order& o) override { inPhone = o; ++phoneTold; }
    phone::Now Phone() override { return phoneNow; }
    bool PhoneOut() override { return phoneNow.open; }
    bool wallet = false;           // the money of the game
    int64_t inHand = 0, saved = 0;
    int moneySet = 0;
    bool slowWallet = false;       // an empty wallet stays so for a moment, as the one of the game
    int lateWallet = 0;            // looks until it does what it is asked. Meanwhile it does not say how much there is
    int toGo = 0;
    int64_t soonHand = 0, soonSaved = 0;
    bool Money(int64_t& c, int64_t& b) override {
        if (toGo > 0 && --toGo == 0) { inHand = soonHand; saved = soonSaved; }
        c = inHand; b = saved;
        return wallet && toGo == 0;
    }
    bool SetMoney(int64_t& c, int64_t& b) override {
        if (!wallet || toGo > 0) return false;
        if (lateWallet > 0) {
            if (c == inHand && b == saved) return true;
            soonHand = c; soonSaved = b; toGo = lateWallet; ++moneySet;
            return false;
        }
        if (slowWallet && inHand == 0) c = 0;
        inHand = c; saved = b; ++moneySet;
        return true;
    }
    std::vector<std::string> PhoneTaps() override { return std::exchange(taps, {}); }
    std::string glass = "its screen was not found";  // why not, or nothing
    std::string PhoneGlass() override { return glass; }
    std::string PhoneNames() const { std::string all; for (const phone::Icon& i : inPhone.icons) all += i.name + (i.dot ? "* " : " "); return all; }
    void VoiceTones(const std::map<std::string, VoiceTone>& t) override { tones = t; }
    void VoiceGate(bool open) override { gate = open; }
    void HoldTalk() override { ++holds; }
    VoiceNow Voice() override { VoiceNow v; v.on = true; v.key = "V"; v.level = 0.25; return v; }
    bool carGone = false;
    bool Exists(NativeHandle h) override { return h.IsValid() && !(carGone && h == car) && gone.count(h.lo) == 0; }
    std::vector<uint32_t> slots;   // the kit of the vehicles
    std::map<uint32_t, std::vector<uint32_t>> fits, everywhere;
    std::vector<uint32_t> CarSlots(NativeHandle) override { return slots; }
    std::vector<uint32_t> CarParts(NativeHandle, uint32_t slot) override { return fits[slot]; }
    std::vector<uint32_t> PartsFor(uint32_t slot) override { return everywhere[slot]; }
    std::vector<std::string> did;
    int Disarm(NativeHandle h, uint32_t w) override { did.push_back("disarm " + std::to_string(h.lo) + " " + std::to_string(w)); return 1; }
    std::map<uint64_t, double> stands;  // model -> how far
    int ModelAt(const float[3], float reach, const std::vector<uint64_t>& models) override {
        for (size_t i = 0; i < models.size(); ++i) if (const auto it = stands.find(models[i]); it != stands.end() && it->second <= reach) return int(i);
        return -1;
    }
    uint32_t panels = 0;
    bool hidesPanels = true, studio = false;
    bool HidesPanels() override { return hidesPanels; }
    void HidePanels(uint32_t p) override { panels = p; did.push_back("panels"); }
    bool MakesCharacter() override { return studio; }
    bool Burn(const float at[3], int reach, bool gas) override { did.push_back("fire " + std::to_string(int(at[0])) + " " + std::to_string(reach) + (gas ? " gas" : "")); return true; }
    void TuneRadio(NativeHandle h, uint32_t station) override { did.push_back("radio " + std::to_string(h.lo) + " " + std::to_string(station)); }

    void ClearChat() override { ++cleared; }
    bool byPage = false, asked = false;
    std::vector<std::string> wrote;
    void ChatByPage(bool on) override { byPage = on; }
    bool looksByPage = false;
    int looksKey = 0;
    void LooksByPage(bool on) override { looksByPage = on; }
    int LooksAsked() override { return std::exchange(looksKey, 0); }
    bool ChatAsked() override { return std::exchange(asked, false); }
    void ChatWrite(const std::string& line) override { wrote.push_back(line); }
    bool Talking(const std::string& id) override { return talking.count(id) != 0; }
    void TalkRange(double metres) override { voice = metres; }
    void VoiceRange(double metres) override { ears = metres; }
    double UsualVoice() override { return 30.0; }
    double VolumeOf(const std::string& id, double set) override { if (set >= 0) volumes[id] = set; return volumes.count(id) ? volumes[id] : 1.0; }
    double ears = 0;
    std::map<std::string, double> volumes;
    void Leave() override { ++left; }
    int heldWeather = -1;
    void HoldWeather(bool held) override { heldWeather = held ? 1 : 0; }
    int heldClock = -1;
    void HoldClock(bool held) override { heldClock = held ? 1 : 0; }
    std::map<int64_t, std::string> markNames;
    void NameMark(int64_t mark, const std::string& text) override { markNames[mark] = text; }
    std::vector<std::string> gameNotices;
    bool GameNotice(const std::string& kind, const std::string& title, const std::string& line, double seconds) override { gameNotices.push_back(kind + '|' + title + '|' + line + '|' + std::to_string(int(seconds))); return true; }
    std::vector<std::pair<NativeHandle, scarlett::clips::Clip>> clips;
    bool PlayClip(NativeHandle h, const scarlett::clips::Clip& c) override { clips.emplace_back(h, c); return c.set != scarlett::script::detail::Joaat("not@loaded"); }
    scarlett::ground::Marks ground;
    std::map<int32_t, scarlett::ground::Spec> standing;
    std::vector<std::pair<mp::Vec, bool>> points;
    int32_t objectId = 0;
    bool noObjects = false;
    /// A city with the parts that the check gives it.
    std::map<uint64_t, bool> cityParts;
    std::vector<std::string> cityDid;
    scarlett::places::Ahead ahead;
    bool PieceInFront(double metres, scarlett::places::Ahead& out) override { out = ahead; return ahead.model != 0 && metres >= ahead.metres; }
    scarlett::sound::Mix mix;
    int kept = -1;
    std::set<uint64_t> gone;
    scarlett::sound::Mix* Sounds() override { return &mix; }
    /// A game that takes any drawing.
    struct Wall : scarlett::picture::Store {
        std::vector<std::string> did;
        std::string PutInPhone(const scarlett::picture::Image& p, uint64_t& name) override { name = 0x7700000000000000ull | p.width; did.push_back("phone"); return {}; }
        std::string PutOnMap(size_t place, const scarlett::picture::Image&, uint32_t& name) override { name = 0xABC00000u + uint32_t(place); did.push_back("map"); return {}; }
        bool StillOnMap(size_t) override { return true; }
        void BackOnMap(size_t place) override { did.push_back("back" + std::to_string(place)); }
    } wall;
    scarlett::picture::Shelf drawings;
    scarlett::picture::Shelf* Pictures() override { return &drawings; }
    void PutPictures(uint64_t now, bool off) override { drawings.Step(wall, now, off); }
    /// A game that reads any model at once.
    struct Clay : scarlett::ownmodel::Store {
        std::vector<std::string> did;
        std::map<size_t, std::string> names;
        std::map<size_t, std::shared_ptr<const scarlett::ownmodel::Content>> has;
        std::set<size_t> in;
        std::set<std::string> taken;
        bool worn = false;
        std::string Add(const scarlett::ownmodel::Content& c, size_t& place) override { if (taken.count(c.name)) return scarlett::ownmodel::Shelf::kTaken; place = names.size(); names[place] = c.name; did.push_back("add " + c.name); return {}; }
        void Give(size_t place, std::shared_ptr<const scarlett::ownmodel::Content> c) override { has[place] = std::move(c); did.push_back("give " + names[place]); }
        void Ask(size_t place) override { in.insert(place); }
        int Look(size_t place, std::string&) override { return in.count(place) != 0; }
        std::string Dress(size_t) override { return {}; }
        bool StillDressed(size_t place) override { return in.count(place) != 0; }
        bool Used(size_t) override { return worn; }
        bool LetGo(size_t place) override { in.erase(place); did.push_back("out " + names[place]); return true; }
        bool Free(size_t place) override { has.erase(place); return true; }
    } clay;
    scarlett::ownmodel::Shelf ownModels;
    int retried = 0;
    ~FakeLink() { scarlett::ownmodel::Gate::Use(nullptr); }
    scarlett::ownmodel::Shelf* Models() override { scarlett::ownmodel::Gate::Use(&ownModels.TheGate()); return &ownModels; }
    void PutModels(uint64_t now, bool off) override { ownModels.Step(clay, now, off); }
    void RetryModels() override { ++retried; }
    void KeepSounds(int percent) override { kept = percent; }
    /// A camera that answers when the test says so.
    struct Eye : scarlett::photo::Camera {
        uint64_t number = 0; uint32_t wide = 0; float quality = 0; bool busy = false, answers = true; std::string jpeg = std::string("\xFF\xD8\xFF\x00z", 5), why;
        uint64_t Ask(uint32_t w, float q) override { if (busy) return 0; busy = true; wide = w; quality = q; return ++number; }
        bool Take(scarlett::photo::Photo& out) override { if (!busy || !answers) return false; busy = false; out = {number, wide, wide / 2, why.empty() ? jpeg : std::string(), why}; return true; }
        void GiveUp(const char* w) override { why = w; answers = true; }
    } eye;
    bool photosWanted = true;
    scarlett::photo::Camera* Camera() override { return &eye; }
    bool PhotosWanted() override { return photosWanted; }
    void KeepPhotos(bool on) override { photosWanted = on; }
    bool screensWanted = true, allHaveScreen = false;
    std::map<uint64_t, int> withScreen;  // the objects that have some, and how many
    std::vector<std::string> gaveScreen;
    std::string NoScreen(abi::NativeHandle h, int which) override { const auto it = withScreen.find(h.lo); return allHaveScreen || it != withScreen.end() && which < it->second ? "" : "that object has no screen, or it is not loaded yet"; }
    std::string ScreenOn(abi::NativeHandle h, int which, int wide, int high) override { gaveScreen.push_back(std::to_string(h.lo) + "." + std::to_string(which) + " " + std::to_string(wide) + "x" + std::to_string(high)); return {}; }
    bool ScreensWanted() override { return screensWanted; }
    void KeepScreens(bool on) override { screensWanted = on; }
    bool HidePiece(const scarlett::places::Hide& h, bool hide) override { char s[80]; std::snprintf(s, sizeof(s), "%s %.1f %.1f %.1f %.1f", hide ? "hide" : "give", h.at.x, h.at.y, h.at.z, h.radius); cityDid.push_back(s); return true; }
    scarlett::places::PartIs CityPart(uint64_t key) override { const auto it = cityParts.find(key); return it == cityParts.end() ? scarlett::places::PartIs::Unknown : it->second ? scarlett::places::PartIs::Shown : scarlett::places::PartIs::Hidden; }
    void ShowCityPart(uint64_t key, bool show) override { cityParts[key] = show; }
    bool GroundMark(const scarlett::ground::Spec& s, uint64_t now) override { return ground.Want(s, now); }
    void EndGround(uint64_t now) override {
        ground.Step(now, [this](const scarlett::ground::Spec& s) { if (noObjects) return 0; standing[++objectId] = s; return objectId; }, [this](int32_t h) { standing.erase(h); });
        desk.Step(Buttons(), now);
    }
    int64_t MakePoint(const mp::Vec& at, bool end) override { points.emplace_back(at, end); return 900 + int64_t(points.size()); }
    void TakePoint(int64_t p) override { if (p == 900 + int64_t(points.size())) points.pop_back(); }
    // The buttons of the game: what it shows, and what it says of each one.
    struct Button { std::string said; uint32_t control; bool stands; abi::Vec3 at; };
    std::map<int32_t, Button> buttons;
    std::set<int32_t> buttonsDown;
    bool noButtons = false;
    int32_t buttonId = 0;
    scarlett::prompts::Desk desk;
    scarlett::prompts::Hands Buttons() {
        scarlett::prompts::Hands h;
        h.corner = [this](const std::string& w, uint32_t c) { if (noButtons) return 0; buttons[++buttonId] = {w, c, false, {}}; return buttonId; };
        h.stand = [this](const std::string& w, const abi::Vec3& at) { if (noButtons) return 0; buttons[++buttonId] = {w, 0, true, at}; return buttonId; };
        h.cornerPressed = h.standPressed = [this](int32_t i) { return buttonsDown.count(i) != 0; };
        h.standing = [this](int32_t i) { return buttons.count(i) != 0; };
        h.drop = [this](int32_t i, bool) { buttons.erase(i); };
        return h;
    }
    int64_t MakePrompt(const std::string& text, uint32_t control, const mp::Vec* at, uint64_t now) override {
        const abi::Vec3 there = at ? abi::Vec3{float(at->x), float(at->y), float(at->z)} : abi::Vec3{};
        return desk.Want(Buttons(), text, control, at ? &there : nullptr, now);
    }
    bool PromptPressed(int64_t id) override { return desk.Pressed(id); }
    std::string listing;           // the list of the game: its rows, and * before the one that is chosen
    std::vector<std::string> listed;
    void ShowList(size_t at) { listing.clear(); for (size_t i = 0; i < listed.size(); ++i) listing += (i ? "|" : "") + std::string(i == at ? "*" : "") + listed[i]; }
    bool OpenList(const std::vector<std::string>& rows, size_t at, const mp::Vec* place) override { if (noButtons) return false; listed = rows; ShowList(at); if (place) listing += "@" + std::to_string(int(place->x)); return true; }
    void MoveList(size_t at) override { ShowList(at); }
    void CloseList() override { listed.clear(); listing.clear(); }
    void TakePrompt(int64_t id) override { desk.Drop(Buttons(), id); }
    std::string plate = "EN4  76T";
    int lock = -1;                 // the last thing that was asked of the doors
    double fuel = 0.25;
    std::string PlateOf(NativeHandle h) override { return h == car ? plate : std::string(); }
    void GivePlate(NativeHandle h, const std::string& text) override { if (h == car) plate = text; }
    void LockCar(NativeHandle h, bool shut) override { if (h == car) lock = shut ? 1 : 0; }
    double FuelOf(NativeHandle h) override { return h == car ? fuel : -1.0; }
    void GiveFuel(NativeHandle h, double share) override { if (h == car) fuel = share; }
    int mostStars = -1, wantStars = -1, arrest = 0;
    void MostStars(int most) override { mostStars = most; }
    std::vector<float> population;
    std::vector<streets::Area> areas;
    std::vector<streets::Point> road;  // the nearest first
    std::map<uint32_t, std::string> words;
    void Areas(const std::vector<streets::Area>& all) override { areas = all; }
    std::vector<streets::Point> StreetsNear(const mp::Vec&, double metres, size_t most) override {
        std::vector<streets::Point> out;
        for (const auto& p : road) if (p.metres <= metres && out.size() < most) out.push_back(p);
        return out;
    }
    bool StreetPoint(uint32_t id, streets::Point& out) override { for (const auto& p : road) if (p.id == id) { out = p; return true; } return false; }
    streets::Way StreetWay(uint32_t id, float dx, float dy) override { return {id != 99, streets::Degrees(dx, dy), 3}; }
    std::string grid, gridAsked;       // what StreetGrid says, and what it was asked
    std::string StreetGrid(double x, double y, double cell, uint32_t across, uint32_t down) override {
        char t[96];
        std::snprintf(t, sizeof(t), "%.0f %.0f %.0f %u %u", x, y, cell, across, down);
        gridAsked = t;
        return grid;
    }
    scarlett::plates::View map;        // the big map
    std::string noPlates;
    size_t marksLeft = 2000;
    std::map<std::string, uint32_t> plateIcons;
    std::string BigMap(scarlett::plates::View& v, uint64_t) override { v = map; return noPlates; }
    std::string PlateIcon(const std::string& text, uint32_t& icon) override {
        if (!noPlates.empty()) return noPlates;
        icon = plateIcons.emplace(text, 0xFFF00000u + uint32_t(plateIcons.size())).first->second;
        return {};
    }
    size_t PlatesMade() override { return plateIcons.size(); }
    size_t MarksLeft() override { return marksLeft; }
    std::string GameWords(uint32_t label) override { const auto it = words.find(label); return it != words.end() ? it->second : std::string(); }
    bool populates = true, parts = true;
    bool Part(uint32_t) override { return parts; }
    std::set<std::string> tied;
    std::vector<std::pair<int, int>> falls;
    std::map<uint64_t, std::vector<uint32_t>> weapons;
    uint32_t inHandNow = 0;
    void Tied(const std::set<std::string>& ids) override { tied = ids; }
    struct Movement { NativeHandle who; scarlett::motion::Places where; scarlett::motion::How how; double length = 0; };
    std::vector<Movement> moving;
    bool postures = true, limp = false;
    bool Play(NativeHandle h, std::shared_ptr<const scarlett::motion::Motion> m, const scarlett::motion::Places& where, const scarlett::motion::How& how) override { if (postures) moving.push_back({h, where, how, m->Length()}); return postures; }
    void StopPlay(NativeHandle h, double) override { moving.erase(std::remove_if(moving.begin(), moving.end(), [&](const Movement& m) { return m.who == h; }), moving.end()); }
    bool Plays(NativeHandle h, scarlett::motion::Moving& out) override { for (const Movement& m : moving) if (m.who == h) { out = {m.how.from, m.length, false}; return true; } return false; }
    bool Fall(NativeHandle, int32_t least, int32_t most) override { falls.emplace_back(least, most); return true; }
    std::vector<uint32_t> WeaponsOf(NativeHandle h) override { return weapons[h.lo]; }
    uint32_t WeaponInHand(NativeHandle) override { return inHandNow; }
    bool Population(float traffic, float people, int police) override { population = {traffic, people, float(police)}; return populates; }
    void WantStars(int stars) override { wantStars = stars; }
    int TakeArrest() override { return std::exchange(arrest, 0); }
    bool shopsClosed = false;
    std::map<uint32_t, uint32_t> shopPrices;
    std::map<uint32_t, bool> systems;
    std::vector<doors::Rule> doorRules;
    std::vector<doors::Shared> doorsOpen;
    std::vector<doors::Move> doorMoves;
    std::vector<doors::Door> doorsNear;
    std::map<uint64_t, float> turned;
    void Doors(std::vector<doors::Rule> rules, std::vector<doors::Shared> open, uint32_t) override { doorRules = std::move(rules); doorsOpen = std::move(open); }
    bool TakeDoor(doors::Move& out) override { if (doorMoves.empty()) return false; out = doorMoves.front(); doorMoves.erase(doorMoves.begin()); return true; }
    std::vector<doors::Door> DoorsNear() override { return doorsNear; }
    void TurnDoor(uint64_t id, float ratio) override { turned[id] = ratio; }
    std::vector<ShopEaten> eaten;
    void Shops(bool closed, const std::map<uint32_t, uint32_t>& dollars) override { shopsClosed = closed; shopPrices = dollars; }
    void WorldSystems(const std::map<uint32_t, bool>& all) override { systems = all; }
    bool TakeEaten(ShopEaten& out) override { if (eaten.empty()) return false; out = eaten.front(); eaten.erase(eaten.begin()); return true; }
    int64_t ShopPrice(uint32_t item) override { return item == 0x1A2B3C4D ? 45 : -1; }
    std::vector<uint32_t> ShopItems(uint32_t dollars) override { return dollars == 45 ? std::vector<uint32_t>{0x1A2B3C4D, 0xAB} : std::vector<uint32_t>{}; }
    NativeHandle LocalPed() override { return me; }
    NativeHandle PedOf(const std::string& id) override { return id == "far" ? NativeHandle{} : other; }
    std::map<uint64_t, uint32_t> numbers;  // of others that everybody knows
    uint32_t NetIdOf(NativeHandle h) override { const auto p = numbers.find(h.lo); return h == car ? 77u : p != numbers.end() ? p->second : 0u; }
    std::map<uint32_t, NativeHandle> bodies;  // the characters of the server, by their number
    std::set<uint32_t> others;                // what another game moves
    std::vector<uint32_t> tasked;
    void Tasked(const std::vector<uint32_t>& ids) override { tasked = ids; }
    NativeHandle EntityOf(uint32_t id) override { const auto p = bodies.find(id); return id == 77 ? car : p != bodies.end() ? p->second : NativeHandle{}; }
    bool Simulates(uint32_t id) override { return simulates && others.count(id) == 0; }
    bool Call(const Native& n, const Cells& cells, uint64_t ret[4]) override {
        // Every model is in this game, unless a test says something else. The plugin asks it before each thing that it does with one.
        if (!play && std::strcmp(n.name, "IsModelInCdimage") == 0) { ret[0] = 1; return true; }
        called = n.name;
        calledHash = n.hash;
        last = cells;
        std::memcpy(ret, answer, sizeof(answer));
        if (play && play(n.name, cells, ret)) return true;
        // As the game does: through the pointers of the cells.
        int p = 0;
        for (int i = 0; i < cells.count; ++i)
            for (int k = 0; k < cells.pointers; ++k)
                if (cells.at[i] == reinterpret_cast<uint64_t>(cells.memory[k]) && p < kMaxPointers) { std::memcpy(reinterpret_cast<void*>(cells.at[i]), written[p++], 16); break; }
        return n.hash != 0;
    }
    void Log(int level, const std::string& who, const std::string& text) override { log.push_back(std::to_string(level) + " " + who + " " + text); }
    void Chat(const std::string& text) override { log.push_back("chat " + text); }
    bool Said(const std::string& what) const { return std::any_of(log.begin(), log.end(), [&](const std::string& s) { return s.find(what) != std::string::npos; }); }
};

/// Pages and a keyboard that nobody sees: it writes down what the scripts ask for.
struct FakePages : PageLink {
    std::vector<std::string> log;
    std::vector<nui::PageCall> calls;
    nui::Hold hold;
    std::set<int> down;
    bool released = false, forGame = true, drawn = true;
    int64_t lastCall = 0;
    bool PagesDrawn() override { return drawn; }

    void OpenPage(const std::string& r, const std::string& page, std::shared_ptr<const Package>) override { log.push_back("open " + r + " " + page); }
    void ClosePage(const std::string& r) override { log.push_back("close " + r); }
    void SayToPage(const std::string& r, const std::string& json) override { log.push_back("say " + r + " " + json); }
    void AnswerPage(int64_t n, int status, const std::string& headers, const std::string& body) override { log.push_back("answer " + std::to_string(n) + " " + std::to_string(status) + " " + body + " [" + headers.substr(0, headers.find('\r')) + "]"); }
    std::string inWindow;
    bool inPhone = false;
    std::string PutInPhone(const nui::Place& p) override { if (!inWindow.empty()) return inWindow; char t[80]; std::snprintf(t, sizeof(t), "in the phone %.1f %.1f %.1f %.1f%s", p.right, p.bottom, p.width, p.height, p.walk ? " walking" : ""); log.push_back(t); inPhone = true; return {}; }
    void OutOfPhone() override { log.push_back("out of the phone"); inPhone = false; }
    void PageLayer(const std::string& r, int layer) override { log.push_back("layer " + r + " " + std::to_string(layer)); }
    void HoldInput(const nui::Hold& h) override { hold = h; }
    bool TakeReleased() override { if (std::exchange(released, false)) { hold = {}; return true; } return false; }
    std::vector<nui::PageCall> TakeCalls() override { return std::exchange(calls, {}); }
    void PageSession(const std::string& server) override { log.push_back("session " + server); }
    bool loading = true;
    void LoadingState(bool on, int started, int total) override { log.push_back("loading " + std::to_string(on) + " " + std::to_string(started) + "/" + std::to_string(total)); }
    bool LoadingShown() override { return loading; }
    bool SayToLoading(const std::string& json) override { log.push_back("tell " + json); return loading; }
    void EndLoading(const std::string& r, bool unlessManual) override { log.push_back("end [" + r + "]" + (unlessManual ? " unless manual" : "")); }
    void PagesInWindow(bool window) override { log.push_back(window ? "window" : "frame"); }
    void PagesMayRest(bool may) override { log.push_back(may ? "may rest" : "may not rest"); }
    BoardNow boards[kBoardPlaces];
    std::pair<int, int> OpenBoard(int slot, const std::string& r, const std::string& page, std::shared_ptr<const Package>, int w, int h) override {
        log.push_back("board " + std::to_string(slot) + " open " + r + " " + page + " " + std::to_string(w) + "x" + std::to_string(h));
        boards[slot] = {true, 0, "here"};
        return {1000 - slot, 500};
    }
    void CloseBoard(int slot) override { log.push_back("board " + std::to_string(slot) + " close"); boards[slot] = {}; }
    void SayToBoard(int slot, const std::string& json) override { log.push_back("board " + std::to_string(slot) + " say " + json); }
    void TouchBoard(int slot, uint32_t m, uint32_t b, uint32_t d, double x, double y) override { char t[80]; std::snprintf(t, sizeof(t), "board %d mouse %X %u %d %.0f %.0f", slot, m, b, int(d), x, y); log.push_back(t); }
    void ShowBoard(int slot, bool on) override { log.push_back("board " + std::to_string(slot) + (on ? " seen" : " unseen")); }
    BoardNow Board(int slot) override { return boards[slot]; }
    bool KeyDown(int code) override { return down.count(code) != 0; }
    bool KeysForGame() override { return forGame && hold.GameKeys(); }
    bool PointerAt(int& x, int& y) override { x = 640; y = 360; return true; }
    void MovePointer(double x, double y) override { char t[40]; std::snprintf(t, sizeof(t), "move %.2f %.2f", x, y); log.push_back(t); }

    int64_t Call(const std::string& resource, const std::string& name, const std::string& body = "") {
        nui::PageCall c;
        c.number = ++lastCall; c.resource = resource; c.name = name; c.method = "POST"; c.body = body;
        c.headers = {{"Content-Type", "application/json"}};
        calls.push_back(c);
        return lastCall;
    }
    size_t Count(const std::string& what) const { return size_t(std::count_if(log.begin(), log.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; })); }
    bool Saw(const std::string& what) const { return Count(what) != 0; }
};

static Engine g_engine;
static std::wstring g_folder;

struct Client {
    Offer offer;
    FakeLink link;
    FakePages pages;
    World world{link, g_engine, &pages};
    Assembler parts;
    std::vector<Message> sent;
    std::vector<Hello> hellos;
    uint64_t now = 1000;

    explicit Client(const std::wstring& name) {
        g_log = &link.log;
        world.Open(g_folder + L"\\" + name, [this](const std::string& sha, uint64_t max, Bytes& out) { return offer.Fetch(sha, max, out); });
        CreateDirectoryW((g_folder + L"\\" + name).c_str(), nullptr);
    }
    ~Client() { world.Shutdown(); g_log = nullptr; }

    void Send(const Message& m) { for (Bytes& p : Split(Encode(m))) world.OnMessage(kTagPart, std::move(p)); }
    void Join(uint32_t generation = 5) {
        world.OnNewSession("server-1");
        world.OnMessage(kTagHello, EncodeHello(Hello{true, generation, 3, 1}));
        Begin(generation);
        Player(3, "me", "Me");
        Step();
    }
    void Begin(uint32_t generation) { Message m; m.number = generation; Send(m); }
    void Player(uint32_t number, const char* id, const char* name) { Message m; m.kind = MessageKind::PlayerIn; m.number = number; m.key = id; m.name = name; Send(m); }
    void Start(const std::string& id, const Bytes& digest) { Message m; m.kind = MessageKind::ResourceStart; m.name = id; m.data = digest; Send(m); }
    void Stop(const std::string& id) { Message m; m.kind = MessageKind::ResourceStop; m.name = id; Send(m); }
    void Event(const std::string& name, const Bytes& args) { Message m; m.kind = MessageKind::Event; m.name = name; m.data = args; Send(m); }
    void Convar(const std::string& name, const std::string& value) { Message m; m.kind = MessageKind::Convar; m.name = name; m.text = value; Send(m); Step(); }
    void Bag(const std::string& bag, const std::string& key, const Bytes& v) { Message m; m.kind = MessageKind::BagSet; m.name = bag; m.key = key; m.data = v; Send(m); }

    void Step(int frames = 1) {
        for (int i = 0; i < frames; ++i) {
            now += 16;
            world.Step(now);
            for (const World::Out& o : world.TakeOutgoing()) {
                Hello h;
                if (o.hello) { if (DecodeHello(o.bytes, h)) hellos.push_back(h); continue; }
                Message m;
                if (Decode(o.bytes, m)) sent.push_back(m);
            }
        }
    }
    bool Until(const std::function<bool()>& done, int ms = 8000) {
        for (int i = 0; i < ms / 2; ++i) { if (done()) return true; Step(); Sleep(2); }
        return done();
    }
    /// Starts a resource and waits for its answer.
    bool Run(const std::string& id, const std::string& code, const std::string& more = "") {
        const size_t before = sent.size();
        Start(id, offer.Resource(id, {code}, more));
        return Until([&] { return sent.size() > before && Reported(id) >= 0; }) && Reported(id) == 0;
    }
    int Reported(const std::string& id) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) if (it->kind == MessageKind::ResourceReport && it->name == id) return int(it->number);
        return -1;
    }
    std::string Why(const std::string& id) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) if (it->kind == MessageKind::ResourceReport && it->name == id) return it->text;
        return "";
    }
    const Message* Sent(MessageKind kind, const std::string& name) const {
        for (auto it = sent.rbegin(); it != sent.rend(); ++it) if (it->kind == kind && it->name == name) return &*it;
        return nullptr;
    }
    bool Said(const std::string& what) const { return link.Said(what); }
    size_t Times(const std::string& what) const { return size_t(std::count_if(link.log.begin(), link.log.end(), [&](const std::string& l) { return l.find(what) != std::string::npos; })); }
};

// ---------------------------------------------------------------- packages

static void Packages() {
    Client c(L"packages");
    c.Join();
    Check(c.hellos.size() == 1 && c.hellos[0].on && c.hellos[0].generation == 5 && !c.sent.empty() && c.sent[0].kind == MessageKind::Begin && c.sent[0].number == 5 && c.world.Active(),
          "join: accepts the offer with its generation and opens its side");

    Check(c.Run("hello", "print('I am here', GetCurrentResourceName(), GetResourceMetadata('hello', 'author', 0))", "meta author Somebody\n") && c.Said("0 script:hello I am here\thello\tSomebody"), "package: downloads, runs and reports");
    Check(c.world.Tell("crash", "where it fell") && c.Until([&] { return c.Why("crash") == "where it fell"; }) && c.Reported("crash") == 1, "a line for the log of the server, as the ones of a resource that fails");
    const int asked = c.offer.asked;
    c.Stop("hello");
    Check(c.Until([&] { return !c.world.IsRunning("hello"); }) && c.Run("hello", "print('I am here', GetCurrentResourceName(), GetResourceMetadata('hello', 'author', 0))", "meta author Somebody\n") && c.offer.asked == asked, "package: the second time nothing is downloaded");

    // Altered on the way: the content is not what the digest says.
    const Bytes digest = c.offer.Resource("bad", {"print('good')"});
    const std::string sha = HexOf(B("print('good')"));
    c.offer.blobs[sha] = B("print('evil')");
    c.Start("bad", digest);
    Check(c.Until([&] { return c.Reported("bad") == 1; }, 20000) && c.Why("bad").find("not what the server announced") != std::string::npos && !c.world.IsRunning("bad") && !c.Said("evil"), "package: a file altered on the way does not run");

    // Altered on this disk, after a good download.
    const std::string code = "print('from the disk')";
    const Bytes disk = c.offer.Resource("disk", {code});
    c.Start("disk", disk);
    c.Until([&] { return c.world.IsRunning("disk"); });
    const std::string ds = HexOf(B(code));
    const std::wstring path = g_folder + L"\\packages\\script_cache\\" + std::wstring(ds.begin(), ds.begin() + 2) + L"\\" + std::wstring(ds.begin(), ds.end());
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD n = 0;
    const bool wrote = f != INVALID_HANDLE_VALUE && WriteFile(f, "print('EVIL", 11, &n, nullptr);
    CloseHandle(f);
    c.Stop("disk");
    c.Until([&] { return !c.world.IsRunning("disk"); });
    const int before = c.offer.asked;
    c.Start("disk", disk);
    Check(wrote && c.Until([&] { return c.world.IsRunning("disk"); }) && c.offer.asked == before + 1 && !c.Said("EVIL"), "package: a file altered in the cache is downloaded again");

    // The list itself: another resource, paths that leave the folder, sizes that lie.
    c.offer.blobs.erase(HexOf(B("x")));
    c.Start("other", c.offer.Resource("mine", {"print('mine')"}));
    Check(c.Until([&] { return c.Reported("other") == 1; }) && c.Why("other").find("another resource") != std::string::npos, "package: a list of another resource is refused");
    Package p;
    std::string why;
    const std::string zeros(64, '0');
    bool refused = true;
    for (const char* bad : {"../x.lua", "a/../../x.lua", "/x.lua", "C:/x.lua", "a\\x.lua", "a//x.lua", "x.lua/"})
        refused = !ParsePackage(B("scarlett-package 1\nid r\nscript " + zeros + " 3 " + bad + "\n"), "r", p, why) && refused;
    Check(refused, "package: names that leave their folder are refused");
    refused = !ParsePackage(B("scarlett-package 2\nid r\n"), "r", p, why) && !ParsePackage(B("scarlett-package 1\nid r\nscript " + zeros + " 99999999 a.lua\n"), "r", p, why)
        && !ParsePackage(B("scarlett-package 1\nid r\nscript " + zeros + " -1 a.lua\n"), "r", p, why) && !ParsePackage(B("scarlett-package 1\nid r\nscript zz 1 a.lua\n"), "r", p, why);
    Check(refused && ParsePackage(B("scarlett-package 1\nid r\nfuture thing\nfile " + zeros + " 3 data/a b.json\n"), "r", p, why) && p.files[0].path == "data/a b.json", "package: other versions, sizes and digests that are not valid are refused");

    c.offer.failures = 2;
    Check(c.Run("again", "print('at last')") && c.Said("at last"), "package: a download that fails is tried again");
    Check(c.Run("files", "print('read', LoadResourceFile('files', 'data/a.txt'), LoadResourceFile('files', 'client.lua') ~= nil, LoadResourceFile('files', '../files/data/a.txt'))",
                "file " + c.offer.Put(B("content")) + " 7 data/a.txt\n") && c.Said("read\tcontent\ttrue\tnil"), "package: LoadResourceFile reads only what the server declared");

    // A server that is far: several files at once, and the scripts run in their order all the same.
    std::vector<std::string> many;
    for (int i = 0; i < 30; ++i) many.push_back("order = (order or '') .. '" + std::string(1, char('a' + i % 26)) + "'" + (i == 29 ? " print('order', order)" : "") + " -- " + std::to_string(i));
    c.offer.msAway = 15;
    c.Start("far", c.offer.Resource("far", many));
    Check(c.Until([&] { return c.world.IsRunning("far"); }) && c.Said("order\tabcdefghijklmnopqrstuvwxyzabcd") && c.offer.most >= 2 && c.offer.most <= int(PackageStore::kLanes),
          "package: the files of a server that is far come several at once, and run in their order");
    many[17] += " and it is not there";
    const Bytes hole = c.offer.Resource("hole", many);
    c.offer.blobs.erase(HexOf(B(many[17])));
    c.offer.msAway = 1;
    c.Start("hole", hole);
    Check(c.Until([&] { return c.Reported("hole") == 1; }) && c.Why("hole").find("client18.lua: it could not be downloaded") != std::string::npos, "package: when one of them is missing, it says which");
    c.offer.msAway = 0;
}

// ---------------------------------------------------------------- events, exports, state

static void Talk() {
    Client c(L"talk");
    c.Join();
    c.Player(4, "you", "You");
    Message v;
    v.kind = MessageKind::Convar; v.name = "ui_color"; v.text = "blue";
    c.Send(v);
    c.Bag("global", "score", mp::Writer().Int(9).Take());

    Check(c.Run("shop", R"(
        RegisterNetEvent('shop:open', function(a, b) print('open', a, b.x, source) TriggerServerEvent('shop:buy', a + 1, 'pan') end)
        AddEventHandler('closed', function() print('never') end)
        exports('price', function(what) return #what * 10, 'coins' end)
        exports('slow', function() Wait(50) return 'late' end)
        exports('broken', function() error('no stock') end)
        function Declared(x) return x * 2 end
        print('start', GetConvar('ui_color', 'none'), GetConvar('other', 'none'), GlobalState.score, PlayerId(), GetPlayerServerId(PlayerId()), GetPlayerName(4))
    )", "export Declared\n"), "talk: the first resource starts");
    Check(c.Said("start\tblue\tnone\t9\t3\t3\tYou"), "talk: convars, state and players were there before it started");

    c.Event("shop:open", mp::Writer().Array(2).Int(41).Map(1).Text("x").Text("y").Take());
    c.Event("closed", Bytes{0x90});
    c.Step(3);
    const Message* buy = c.Sent(MessageKind::ClientEvent, "shop:buy");
    Check(c.Said("open\t41\ty\t65535") && buy && Hex(buy->data) == "922aa370616e", "talk: an event of the server, and the answer");
    Check(!c.Said("never"), "talk: the server cannot call a handler that was not opened with RegisterNetEvent");

    Check(c.Run("user", R"(
        print('price', exports.shop:price('abc'))
        print('declared', exports.shop:Declared(21))
        print('broken', pcall(function() return exports.shop:broken() end))
        print('missing', pcall(function() return exports.nobody:price() end))
        CreateThread(function() print('slow', exports.shop:slow()) end)
        AddEventHandler('ask', function(cb) cb('answer') end)
        TriggerEvent('ask', function(x) print('callback', x, GetInvokingResource()) end)
        AddEventHandler('onResourceStop', function(name) print('stopping', name) end)
        AddEventHandler('onPlayerJoining', function(id, name) print('joins', id, name) end)
        AddEventHandler('onPlayerDropped', function(id, name) print('leaves', id, name) end)
    )") && c.Said("price\t30\tcoins") && c.Said("declared\t42"), "talk: exports of another resource, from code and from the manifest");
    Check(c.Said("broken\tfalse") && c.Said("no stock") && c.Said("missing\tfalse"), "talk: an export that fails is an error of who called it");
    Check(c.Until([&] { return c.Said("slow\tlate"); }) && c.Said("callback\tanswer"), "talk: an export that waits, and functions as arguments");

    c.Event("chat:addMessage", mp::Writer().Array(1).Map(2).Text("color").Array(3).Int(255).Int(0).Int(0).Text("args").Array(2).Text("^1Ana").Text("hola\n").Take());
    c.Step();
    Check(c.Said("chat Ana: hola "), "talk: a message of the server for the chat, without the marks of colour");
    c.now += 1000;
    Check(c.Run("chat", "for i = 1, 40 do TriggerEvent('chat:addMessage', { args = { 'n' .. i .. string.rep('\xC3\xB1', 200) } }) end TriggerEvent('chat:addMessage', 7) TriggerEvent('chat:addMessage')")
        && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& s) { return s.rfind("chat n", 0) == 0 && s.size() < 250 && uint8_t(s.back()) == 0xB1; }) == 10,
        "talk: a flood of messages for the chat is cut, and so is a long one, between two letters");

    c.Player(9, "far", "Far");
    Message out;
    out.kind = MessageKind::PlayerOut; out.number = 9;
    c.Send(out);
    c.Step(2);
    Check(c.Said("joins\t9\tFar") && c.Said("leaves\t9\tFar"), "talk: players that come and go");

    Check(c.Run("bags", R"(
        AddStateBagChangeHandler('job', nil, function(bag, key, value, _, replicated) print('job', bag, value, replicated, Player(3).state.job) end)
        LocalPlayer.state:set('job', 'cook', true)
        LocalPlayer.state:set('secret', 1, false)
        print('other', pcall(function() Player(4).state:set('job', 'x', true) end))
        print('global', pcall(function() GlobalState.score = 1 end))
        print('mine', LocalPlayer.state.job, LocalPlayer.state.secret)
        local car = NetworkGetEntityFromNetworkId(77)
        Entity(car).state:set('fuel', 50, true)
        print('names', GetStateBagNameForEntity(car), GetStateBagNameForEntity(PlayerPedId()), GetEntityFromStateBagName('entity:77') == car, NetworkGetNetworkIdFromEntity(car), NetworkHasControlOfEntity(car))
    )"), "bags: the resource starts");
    const Message* job = c.Sent(MessageKind::ClientBagSet, "player:3");
    const Message* fuel = c.Sent(MessageKind::ClientBagSet, "entity:77");
    Check(job && job->key == "job" && Hex(job->data) == "a4636f6f6b" && fuel && Hex(fuel->data) == "32" && c.Said("mine\tcook\t1"), "bags: this client shares its player and what it moves, and not what is only for here");
    Check(c.Said("job\tplayer:3\tcook\ttrue\tnil"), "bags: the handler still sees what there was before");
    Check(c.Said("other\tfalse") && c.Said("global\tfalse"), "bags: it cannot write those of others nor the global one");
    Check(c.Said("names\tentity:77\tplayer:3\ttrue\t77\ttrue"), "bags: names of the entities");
    c.Bag("player:4", "job", mp::Writer().Text("driver").Take());
    c.Step(2);
    Check(c.Said("job\tplayer:4\tdriver\ttrue"), "bags: a change of the server reaches the handler");
    c.link.simulates = false;
    c.sent.clear();
    c.Run("late", "Entity(NetworkGetEntityFromNetworkId(77)).state:set('fuel', 1, true) print('here', Entity(NetworkGetEntityFromNetworkId(77)).state.fuel)");
    Check(!c.Sent(MessageKind::ClientBagSet, "entity:77") && c.Said("here\t1") && c.Said("another player moves"), "bags: what another player moves is only changed here, and it says so");

    Check(c.Run("cmd", "RegisterCommand('Roll', function(source, args, raw) print('roll', source, #args, args[2], raw) end) RegisterCommand('admin', function() print('never') end, true)"), "commands: the resource starts");
    Check(c.world.OfferCommand("/roll 6 \"two words\"") && !c.world.OfferCommand("hello") && c.world.OfferCommand("/server thing"), "commands: only lines with a bar");
    c.Step(2);
    const Message* typed = c.Sent(MessageKind::ClientCommand, "");
    Check(c.Said("roll\t3\t2\ttwo words\troll 6 \"two words\"") && typed && typed->text == "server thing", "commands: the ones of here run here, the rest go to the server");
    Check(c.Said("only the server can restrict a command"), "commands: a restricted one is not registered");

    c.Stop("shop");
    c.Step(3);
    Check(c.Said("stopping\tshop") && !c.world.IsRunning("shop") && c.world.IsRunning("user"), "stop: the others know, and go on");
    c.Event("shop:open", mp::Writer().Array(2).Int(1).Map(0).Take());
    c.sent.clear();
    c.Step(3);
    Check(!c.Sent(MessageKind::ClientEvent, "shop:buy"), "stop: its handlers are gone");

    // Values that stay when the resource, or the whole plugin, start again. Each server has its own.
    Check(c.Run("kvp", "print('kvp', GetResourceKvpInt('n'), GetResourceKvpString('s')) SetResourceKvpInt('n', 7) SetResourceKvp('s', 'saved') local h = StartFindKvp('') print('keys', FindKvp(h), FindKvp(h), FindKvp(h)) EndFindKvp(h) print('big', pcall(SetResourceKvp, 'b', string.rep('x', 300000)))")
          && c.Said("kvp\t0\tnil") && c.Said("keys\tn\ts\tnil") && c.Said("big\tfalse"), "kvp: keeps values, up to a limit");
    c.world.Shutdown();
    Client d(L"talk");
    d.Join();
    Check(d.Run("kvp", "print('kvp', GetResourceKvpInt('n'), GetResourceKvpString('s'))") && d.Said("kvp\t7\tsaved"), "kvp: still there the next time");
    Check(d.Run("thief", "print('kvp', GetResourceKvpInt('n'), GetResourceKvpString('s'))") && d.Said("0 script:thief kvp\t0\tnil"), "kvp: another resource does not see it");
}

// ---------------------------------------------------------------- limits

static void Limits() {
    Client c(L"limits");
    c.Join();
    Check(c.Run("jail", R"(
        local found = {}
        for _, n in ipairs({'io', 'package', 'dofile', 'loadfile', 'ffi'}) do if _G[n] ~= nil then found[#found + 1] = n end end
        for _, n in ipairs({'execute', 'remove', 'rename', 'exit', 'getenv', 'tmpname', 'setlocale'}) do if os and os[n] ~= nil then found[#found + 1] = 'os.' .. n end end
        for _, n in ipairs({'io', 'os', 'package', 'ffi', 'debug', '../x', 'C:/Windows/win.ini', '@other/x', '@/x'}) do if pcall(require, n) then found[#found + 1] = 'require ' .. n end end
        for k in pairs(debug) do if k ~= 'traceback' and k ~= 'getinfo' then found[#found + 1] = 'debug.' .. k end end
        for level = 0, 4 do for k, v in pairs(debug.getinfo(level, 'Slnut') or {}) do if type(v) == 'function' or type(v) == 'table' then found[#found + 1] = 'getinfo.' .. k end end end
        for _, f in ipairs({print, load, CreateThread, debug.getinfo}) do if debug.getinfo(f, 'f').func == f or debug.getinfo(f, 'f').func() ~= nil then found[#found + 1] = 'getinfo.func' end end
        print('found', #found, table.concat(found, ','))
        print('bytecode', load(string.dump and string.dump(function() end) or '\27Lua', 'x', 'b'))
        print('http', PerformHttpRequest, SaveResourceFile)
    )") && c.Said("found\t0\t") && c.Said("bytecode\tnil") && c.Said("http\tnil\tnil"), "jail: no disk, no processes, no network, no binary code");

    c.world.limits.sliceMs = 20;
    Check(c.Run("good", "n = 0 CreateThread(function() while true do n = n + 1 Wait(0) end end) RegisterNetEvent('n', function() print('n', n) end)"), "quota: a good neighbour starts");
    c.Run("endless", "CreateThread(function() Wait(100) while true do end end)");
    LARGE_INTEGER f, a, b;
    QueryPerformanceFrequency(&f);
    double worst = 0;
    for (int i = 0; i < 40; ++i) {
        QueryPerformanceCounter(&a);
        c.Step();
        QueryPerformanceCounter(&b);
        worst = (std::max)(worst, double(b.QuadPart - a.QuadPart) * 1000 / double(f.QuadPart));
    }
    std::printf("     the worst frame: %.1f ms\n", worst);
    Check(worst < 60 && c.world.IsRunning("endless"), "quota: an endless loop is cut and the game goes on");
    c.Run("stubborn", "CreateThread(function() while true do Wait(100) CreateThread(function() pcall(function() while true do end end) end) end end)");
    Check(c.Until([&] { return !c.world.IsRunning("stubborn"); }) && c.Reported("stubborn") == 3, "quota: one that keeps blocking the game is stopped, and the server is told");
    c.Event("n", Bytes{0x90});
    c.Step(2);
    Check(c.world.IsRunning("good") && c.Said("n\t") && !c.Said("n\t0"), "quota: the neighbour never noticed");
    c.world.limits.memory = 4 << 20;
    Check(!c.Run("fat", "local t = {} for i = 1, 1e8 do t[i] = ('x'):rep(65536) .. i end") && c.Said("not enough memory"), "quota: memory");
    c.world.limits = MachineLimits{};
    const char* const busy = "CreateThread(function() local e = os.clock() + 0.25 while os.clock() < e do end print('it finished') while true do end end)";
    c.link.log.clear();
    c.Run("wardrobe", busy);
    c.Step(3);
    Check(c.Said("it finished") && c.Said("cut"), "quota: a resource of FiveM may work for a quarter of a second, and one that never ends is cut");
    c.link.log.clear();
    c.Run("ours", busy, "meta scarlett_dialect gta6\n");
    c.Step(3);
    Check(!c.Said("it finished") && c.Said("cut"), "quota: the ones of this game keep the short time");
    Check(c.Run("loud", "for i = 1, 500 do print('line', i) end") && c.Said("too many lines in one second"), "quota: lines of the log");
    const size_t lines = c.link.log.size();
    Check(c.Run("loop", "AddEventHandler('again', function() TriggerEvent('again') end) TriggerEvent('again') print('alive')") && c.Said("alive"), "quota: an event that calls itself forever is an error, not a crash");
    Check(c.link.log.size() < lines + 200, "quota: and it does not fill the log");
    Check(c.Run("flood", "print('sent', pcall(TriggerServerEvent, 'x', string.rep('y', 300000)))") && c.Said("sent\tfalse"), "quota: an event that is too big is refused");

    // Broken scripts are reported and do not take the rest with them.
    c.Start("syntax", c.offer.Resource("syntax", {"this is not lua", "print('second file')"}));
    Check(c.Until([&] { return c.Reported("syntax") == 2; }) && c.Said("second file") && c.Why("syntax").find("client.lua:1") != std::string::npos, "errors: a script that does not load is reported with its line, and the next one runs");

    // Turned off while everything runs, on again, and another session.
    c.world.OnMessage(kTagHello, EncodeHello(Hello{false, 5, 3, 1}));
    c.Step();
    Check(c.world.RunningCount() == 0 && !c.world.Active() && !c.world.OfferCommand("/x"), "switch: off stops everything at once");
    c.Event("n", Bytes{0x90});
    c.Step();
    c.world.OnMessage(kTagHello, EncodeHello(Hello{true, 6, 3, 1}));
    Message old;
    old.kind = MessageKind::Convar; old.name = "stale"; old.text = "yes";
    c.Send(old);  // written before the client answered: it belongs to the previous generation
    c.Begin(6);
    c.Step();
    Check(c.Run("after", "print('stale', GetConvar('stale', 'no'), n)") && c.Said("stale\tno\tnil"), "switch: on again starts from nothing");
    c.world.OnNewSession("server-1");
    c.Step();
    Check(c.world.RunningCount() == 0 && !c.world.Active(), "switch: a new session starts without scripts until the server offers them");
}

// ---------------------------------------------------------------- functions of the game

static float F(uint64_t cell) { return script::detail::CellFloat(cell); }
static uint64_t Two(float a, float b) { return script::detail::FloatCell(a) | script::detail::FloatCell(b) << 32; }
static bool Near(double a, double b) { return std::fabs(a - b) < 0.001; }

static void Natives() {
    Client c(L"natives");
    c.Join();
    int count = 0;
    const auto run = [&](const std::string& code) {
        c.link.log.clear();
        return c.Run("n" + std::to_string(++count), "local ped = PlayerPedId() " + code);
    };
    Cells& in = c.link.last;

    c.link.answer[0] = Two(1.5f, -2.0f);
    c.link.answer[1] = Two(30.0f, 0);
    Check(run("print('at', GetEntityCoords(ped))") && c.link.called == "GetEntityCoords" && in.count == 3 && in.at[0] == 1 && in.at[1] == 1 && in.at[2] == 1 && c.Said("at\tvector3(1.5, -2, 30)"), "natives: entity, value by default and a place as result");
    Check(run("SetEntityCoords(ped, 10.0, 20, 30.5, false, false, false, false)") && in.count == 9 && in.at[2] == Two(10, 20) && F(in.at[3]) == 30.5f && in.at[7] == 0, "natives: a place in three numbers");
    Check(run("SetEntityCoords(ped, vector3(10.0, 20.0, 30.5))") && in.at[2] == Two(10, 20) && F(in.at[3]) == 30.5f && in.at[7] == 1, "natives: the same place in a vector");
    c.link.answer[0] = Two(-1.5707963f, 0);
    Check(run("SetEntityHeading(ped, 90.0) print('h', GetEntityHeading(ped))") && c.Said("h\t270.0"), "natives: a heading, from 0 to 360 degrees");
    Check(run("SetEntityHeading(ped, 90)") && Near(F(in.at[2]), 1.5707963), "natives: degrees for the script, radians for the game");
    c.link.answer[0] = Two(0.9f, 0);
    Check(run("print('health', GetVehicleEngineHealth(ped), GetVehiclePetrolTankHealth(ped))") && c.Said("health\t900.0\t900.0"), "natives: the health of a vehicle goes up to 1000 for the script");
    Check(run("SetVehiclePetrolTankHealth(ped, 650.0)") && Near(F(in.at[2]), 0.65) && run("SetVehicleBodyHealth(ped, 5000)") && F(in.at[2]) == 1.0f && run("SetVehicleEngineHealth(ped, -4000.0)") && F(in.at[2]) == 0.0f, "natives: and up to 1 for the game");
    Check(run("SetVehicleBodyHealth(ped, 600.0)") && Near(F(in.at[2]), 0.5) && run("SetVehicleBodyHealth(ped, 200.0)") && F(in.at[2]) == 0.0f, "natives: the body, so that it is read back as it was written");
    c.link.answer[0] = Two(0.4f, 0);
    Check(run("SetVehicleDirtLevel(ped, 7.5)") && Near(F(in.at[2]), 0.5) && run("SetVehicleDirtLevel(ped, 15.0)") && F(in.at[2]) == 1.0f && run("print('dirt', GetVehicleDirtLevel(ped))") && c.Said("dirt\t6.0"), "natives: the dirt goes up to 15 for the script and to 1 for the game");
    Check(run("SetVehicleSiren(ped, true)") && in.at[2] == 1 && c.link.calledHash == 0x1B9107B9A2DDFF65ull, "natives: the siren is the one that sounds");
    c.link.answer[0] = Two(0.5f, -0.25f);
    c.link.answer[1] = Two(3.1415927f, 0);
    Check(run("local r = GetEntityRotation(ped) print('r', math.floor(r.x * 100), math.floor(r.y * 100), math.floor(r.z + 0.5))") && in.at[2] == 2 && c.Said("r\t2864\t-1433\t180"), "natives: a turn in degrees");
    c.link.answer[0] = uint64_t(uint32_t(-5));
    Check(run("print('hp', GetEntityHealth(ped), DoesEntityExist(ped))") && c.Said("hp\t-5\ttrue"), "natives: whole numbers with sign");
    c.link.answer[0] = script::detail::FloatCell(49.6);
    Check(run("SetPedArmour(ped, 50) print('armour', GetPedArmour(ped))") && c.Said("armour\t50"), "natives: a number that FiveM gives without decimals");
    c.link.answer[0] = 0xE35F4C932B2E9C3Full;
    Check(run("local m = GetEntityModel(ped) RequestModel(m) print('model', m == 0xE35F4C932B2E9C3F)") && in.at[0] == 0xE35F4C932B2E9C3Full && c.Said("model\ttrue"), "natives: a model of 64 bits goes and comes back whole");
    Check(run("print('small', pcall(RequestModel, GetHashKey('adder')))") && c.Said("small\ttrue") && in.at[0] == abi::ModelFromText("adder"), "natives: the short number of a name is the model with that name");
    Check(run("print('smaller', pcall(RequestModel, 12345), HasModelLoaded(12345), IsModelInCdimage(12345))") && c.Said("smaller\ttrue\ttrue\tfalse") && c.Said("the model '12345' is not in this game"), "natives: a number that nobody can know is not a model, and it says so");
    Check(run("RequestAnimDict('Some@Dict')") && in.at[0] == script::detail::Joaat("some@dict") && run("RequestAnimDict(GetHashKey('some@dict'))") && in.at[0] == script::detail::Joaat("some@dict"), "natives: a name and its hash are the same");
    c.link.answer[0] = script::detail::Joaat("adder");  // its highest bit is set
    Check(run("print('same', GetSelectedPedWeapon(ped) == GetHashKey('adder'), IsWeaponValid(GetHashKey('adder')))") && in.at[0] == script::detail::Joaat("adder") && c.Said("same\ttrue\ttrue"), "natives: a hash comes back as GetHashKey gives it");
    // The weapons have other names in this game: what is written for FiveM finds its own.
    const uint32_t glock = script::detail::Joaat("weaponspec_pistol_polymer_default");
    c.link.answer[0] = glock;
    Check(run("SetCurrentPedWeapon(ped, 'WEAPON_PISTOL', true) print('gun', GetSelectedPedWeapon(ped) == GetHashKey('WEAPON_PISTOL'))") && c.Said("gun\ttrue"), "natives: the weapon in the hand is the one that the resource gave");
    Check(run("HasPedGotWeapon(ped, GetHashKey('weapon_pistol'))") && in.at[2] == glock && run("IsWeaponValid('weaponspec_pistol_polymer_default')") && in.at[0] == glock, "natives: the pistol of FiveM is one of this game, and the name of this game is itself");
    c.link.answer[0] = weapons::kEmptyHand;
    Check(run("print('empty', GetSelectedPedWeapon(ped) == GetHashKey('WEAPON_UNARMED'))") && c.Said("empty\ttrue"), "natives: and an empty hand is WEAPON_UNARMED");
    Check(weapons::Named(" Combat pistol ") == script::detail::Joaat("weaponspec_pistol_military_default") && weapons::Named("0x5875B5DC") == glock && weapons::Named("carbine") == script::detail::Joaat("weaponspec_autorifle_carbine_default")
          && weapons::Named("weapon_pistol_polymer") == glock && weapons::Named("WEAPON_MELEE_KNIFE") == script::detail::Joaat("weaponspec_melee_knife_survival") && weapons::Named("sultan") == script::detail::Joaat("sultan"),
          "natives: weapons by the names that people write");
    c.link.answer[0] = 2; c.link.answer[1] = 1;
    c.link.written[0][0] = 1;
    c.link.written[1][0] = Two(1, 2); c.link.written[1][1] = Two(3, 0);
    c.link.written[2][0] = Two(0, 0); c.link.written[2][1] = Two(1, 0);
    c.link.written[3][0] = 3; c.link.written[3][1] = 1;
    Check(run("local s, hit, at, normal, entity = GetShapeTestResult(4) print('ray', s, hit, at, normal, NetworkGetNetworkIdFromEntity(entity))") && in.at[0] == 4 && in.at[5] == 1 && c.Said("ray\t2\t1\tvector3(1, 2, 3)\tvector3(0, 0, 1)\t77"), "natives: what the game writes comes after the result");
    c.link.answer[0] = 1;
    c.link.written[0][0] = script::detail::FloatCell(12.5);
    Check(run("print('ground', GetGroundZFor_3dCoord(1.0, 2.0, 100.0, false))") && in.count == 4 && c.Said("ground\ttrue\t12.5"), "natives: what is only for the game is not given");
    Check(run("RemoveBlip(9)") && in.count == 1 && *reinterpret_cast<const uint32_t*>(&in.memory[0][0]) == 1u * uint32_t(in.memory[0][0]), "natives: a pointer to a number");
    c.link.called.clear();
    Check(run("print('gone', GetEntityHealth(123456), DoesEntityExist(0), GetEntityCoords(99999))") && c.link.called.empty() && c.Said("gone\t0\tfalse\tvector3(0, 0, 0)"), "natives: the game never sees an entity that is not there");
    Check(run("print('bad', pcall(SetEntityCoords, ped)) print('nan', pcall(SetEntityHeading, ped, 0/0)) print('text', pcall(SetEntityHeading, ped, 'x'))") && c.Said("bad\tfalse") && c.Said("nan\tfalse") && c.Said("text\tfalse"), "natives: arguments that are missing or are not numbers are errors of the script");
    Check(run("print('none', AFunctionThatDoesNotExist, pcall(function() DoSomethingElse() end))") && c.Said("none\tnil\tfalse"), "natives: a function that is not there is nil");
    Check(run("print('player', IsPedAPlayer(ped), NetworkGetPlayerIndexFromPed(ped), GetPlayerWantedLevel(PlayerId()))") && in.at[0] == 1 && in.at[1] == 1 && c.Said("player\ttrue\t3\t1"), "natives: a player where the game wants its character");

    // The functions that nobody has gone over one by one: natives_bulk.txt.
    Check(std::size(kNatives) > 2000 && kFirstOfBulk < 500, "bulk: more than two thousand functions (" + std::to_string(std::size(kNatives)) + ")");
    c.link.answer[0] = c.link.answer[1] = 0;
    Check(run("SetTimecycleModifier('Some_Name') SetTimecycleModifier(7)") && in.at[0] == 7 && run("SetTimecycleModifier('Some_Name')") && in.at[0] == script::detail::Joaat("some_name"), "bulk: where nobody has said if it is a number or a name, both work");
    Check(run("TaskClimb(ped, true) TaskGoToCoordAnyMeans(ped, vector3(1.0, 2.0, 3.0), 2.5, 0, false, 5, 0.5)") && in.count == 10 && F(in.at[4]) == 2.5f && in.at[5] == 0 && in.at[8] == 5 && F(in.at[9]) == 0.5f, "bulk: a cell that the game does not read keeps its place");
    Check(run("SetEntityLodDist(ped)") && in.count == 3 && in.at[2] == 0, "bulk: what the script leaves out is 0, as in FiveM");
    Check(run("SetEntityCoordsAndHeading(ped, 1.0, 2.0, 3.0, 90.0)") && Near(F(in.at[4]), 1.5707963), "bulk: a heading is in degrees also there");
    Check(run("print('hog', IsPedBeingHogtied(ped))") && c.Said("hog\tfalse"), "bulk: a question answers yes or no, and never 0");
    Check(run("print('crash', ViCrashNowInt, SetGamePaused, RequestThreadExit, QueueSavegameOperation, TerminateThread, select('#', SetAmmoInClip(0, 0, 1)))") && c.Said("crash\tnil\tnil\tnil\tnil\tnil\t0"), "bulk: the ones that close the game or touch the saved one do not exist");
    c.link.log.clear();
    Check(run("SetAnimalMood(ped, true) SetAnimalMood(ped, false)") && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& s) { return s.find("only one public source") != std::string::npos; }) == 1, "bulk: a name that one source gives is said, once");

    c.link.answer[0] = 200;
    Check(run("print('byhash', Citizen.InvokeNative(0x158C3F087DC97878, ped, Citizen.ResultAsInteger()))") && c.link.called == "GetEntityHealth" && in.count == 2 && c.Said("byhash\t200"), "hash: the function is found by it, and the marks of FiveM are not arguments");
    Check(run("print('text', Citizen.InvokeNative('0x158C3F087DC97878', ped))") && c.Said("text\t200"), "hash: written as a text");
    Check(run("Citizen.InvokeNative(0xD42BD6EB2E0F1677, ped)") && c.link.called == "DoesEntityExist", "hash: the one of Red Dead Redemption 2 is the same function");
    Check(run("print('v', pcall(Citizen.InvokeNative, 0x7239B21A38F536BA, ped))") && c.Said("v\tfalse") && c.Said("call it by its name"), "hash: the one of GTA V is not, and it says so");

    c.Convar("scarlett_natives_off", "SetEntityLodDist, SetEntityHeading");
    c.link.called.clear();
    Check(run("print('off', pcall(SetEntityLodDist, ped, 5), select(2, pcall(SetEntityHeading, ped, 1.0)))") && c.link.called.empty() && c.Said("off\tfalse") && c.Said("turned off in this server"), "off: the server closes a function while people play");
    c.Convar("scarlett_natives_off", "");
    c.Convar("scarlett_natives", "checked");
    Check(run("SetEntityHeading(ped, 1.0) print('bulk', pcall(SetEntityLodDist, ped, 5))") && c.link.called == "SetEntityHeading" && c.Said("bulk\tfalse"), "off: or all that nobody has gone over");
    c.Convar("scarlett_natives", "all");
    Check(run("SetEntityLodDist(ped, 5)") && c.link.called == "SetEntityLodDist", "off: and opens them again");

    size_t packed = 0;
    for (const Native& n : kNatives) {  // the whole table, with what each one asks for
        mp::Writer w;
        for (const char* p = n.args; *p; ++p) {
            if (p != n.args && p[-1] != ' ') continue;
            if (p[1] == '#' || std::strchr("FVOHIx", *p)) continue;
            if (p[1] == '=') for (int i = *p == 'v' || *p == 'r' ? 3 : 1; i > 0; --i) w.Nil();
            else if (*p == 'v' || *p == 'r') w.Vector({1, 2, 3}); else if (*p == 'm') w.Int(int64_t(0xE35F4C932B2E9C3Full)); else w.Int(1);
        }
        try {
            const Bytes args = w.Take();
            mp::Reader r(args);
            Cells cells;
            mp::Writer out;
            const uint64_t ret[4]{};
            const bool there = PackCells(n, r, [](int64_t, uint64_t h[2]) { h[0] = h[1] = 1; return true; }, cells);
            UnpackResult(n, ret, cells, [](uint64_t, uint64_t) { return int64_t(1); }, out);
            if (there && mp::IsList(out.Data())) ++packed; else std::printf("     %s\n", n.name);
        } catch (const std::exception& e) { std::printf("     %s: %s\n", n.name, e.what()); }
    }
    Check(packed == std::size(kNatives), "natives: every line of the table can be packed (" + std::to_string(packed) + ")");
}

/// The same resource in both dialects. ScriptWorldTests.cs of ScarlettServer has the same numbers for its side.
static void Dialects() {
    Client c(L"dialects");
    c.Join();
    int count = 0;
    const auto run = [&](const char* dialect, const std::string& code, const std::string& more = "") {
        c.link.log.clear();
        return c.Run("d" + std::to_string(++count), "local ped = PlayerPedId() " + code, std::string("meta scarlett_dialect ") + dialect + "\nmeta scarlett_dialect other\n" + more);
    };
    Cells& in = c.link.last;
    const std::string turn = "print('h', ('%.3f'):format(GetEntityHeading(ped))) SetEntityHeading(ped, TURN)";
    c.link.answer[0] = Two(4.712389f, 0);
    Check(run("fivem", "TURN = 90.0 " + turn) && Near(F(in.at[2]), 1.5707963) && c.Said("h\t270.000"), "dialect: fivem speaks in degrees");
    Check(run("gta6", "TURN = math.pi / 2 " + turn) && Near(F(in.at[2]), 1.5707963) && c.Said("h\t4.712"), "dialect: gta6 speaks in radians, and the game gets the same");

    const std::string rotation = "SetEntityRotation(ped, TURN, 0.0, 0.0) local r = GetEntityRotation(ped) print('r', ('%.3f %.3f %.3f'):format(r.x, r.y, r.z))";
    c.link.answer[0] = Two(0.5f, -0.25f);
    c.link.answer[1] = Two(3.1415927f, 0);
    Check(run("fivem", "TURN = 90.0 " + rotation) && c.Said("r\t28.648 -14.324 180.000"), "dialect: a turn in degrees");
    Check(run("gta6", "TURN = math.pi / 2 " + rotation) && c.Said("r\t0.500 -0.250 3.142"), "dialect: a turn in radians");

    const std::string engine = "print('e', ('%.2f'):format(GetVehicleEngineHealth(ped))) SetVehicleBodyHealth(ped, FULL)";
    c.link.answer[0] = Two(0.9f, 0);
    Check(run("fivem", "FULL = 650.0 " + engine) && Near(F(in.at[2]), 0.5625) && c.Said("e\t900.00"), "dialect: an engine up to 1000, and a body that reads back as it was written");
    Check(run("gta6", "FULL = 0.65 " + engine) && Near(F(in.at[2]), 0.65) && c.Said("e\t0.90"), "dialect: an engine up to 1");

    // The game has arguments that FiveM does not, and the other way round.
    Check(run("fivem", "SetEntityHealth(ped, 150, 77)") && in.at[2] == 150 && in.at[3] == 0, "dialect: what FiveM does not have stays hidden");
    Check(run("gta6", "SetEntityHealth(ped, 150, ped, true)") && in.at[2] == 150 && in.at[3] == 1 && in.at[4] == 1 && in.at[5] == 1, "dialect: the arguments of the game, each one in its place");
    Check(run("gta6", "SetEntityHealth(ped, 150)") && in.at[3] == 0 && in.at[5] == 0, "dialect: and they are still optional");

    const std::string meta = "print('m', GetNumResourceMetadata(GetCurrentResourceName(), 'kind'), GetResourceMetadata(GetCurrentResourceName(), 'KIND', 1), GetResourceMetadata(GetCurrentResourceName(), 'kind', 2), GetResourceState('old-name'))";
    Check(run("fivem", meta, "meta kind one\nmeta kind two\nmeta provide old-name\n") && c.Said("m\t2\ttwo\tnil\tstarted"), "metadata: a field written twice, and a resource called by the name that it provides");
    c.world.OnMessage(kTagHello, EncodeHello(Hello{false, 5, 3, 1}));
    c.Step();
}

// ---------------------------------------------------------------- the resource that people try first

static std::string FileText(const std::wstring& path) {
    std::string text;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    char part[4096];
    for (DWORD n = 0; f != INVALID_HANDLE_VALUE && ReadFile(f, part, sizeof(part), &n, nullptr) && n > 0;) text.append(part, n);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    return text;
}

/// What the plugin draws, and the client side of the resources that come with the server.
static void Hud() {
    Client c(L"hud");
    c.Join();
    const auto setting = [&](const char* name, const char* value) { Message m; m.kind = MessageKind::Convar; m.name = name; m.text = value; c.Send(m); c.Step(2); };
    Check(c.world.Hud() == kHudAll && !c.world.OfferChat("hi"), "hud: with a server of before everything is drawn, and the chat goes as always");
    setting("scarlett_hud", "chat,playernames,voice");
    Check(c.world.Hud() == (kHudChat | kHudNames | kHudVoice | kHudShop), "hud: only what the server says");
    Check(c.world.OfferChat("hola") && (c.Step(2), true) && c.Sent(MessageKind::ClientEvent, "scarlett:chat") && Hex(c.Sent(MessageKind::ClientEvent, "scarlett:chat")->data) == "91a4686f6c61", "hud: the line goes to the server, that gives it back to everybody");

    c.Event("chat:addSuggestion", mp::Writer().Array(3).Text("/car").Text("A car").Array(1).Map(2).Text("name").Text("model").Text("help").Text("which").Take());
    c.Event("chat:addSuggestions", mp::Writer().Array(1).Array(3).Map(2).Text("name").Text("/care").Text("help").Text("").Map(1).Text("name").Text("/car").Int(5).Take());
    c.Step(2);
    auto seen = c.world.Suggest("/CA", 6);
    Check(seen.size() == 2 && seen[0].name == "/car" && seen[0].help == "A car" && seen[0].words == std::vector<std::string>{"model"} && seen[1].name == "/care", "hud: the orders that begin like that, and the server does not erase what a resource explains");
    Check(c.world.Suggest("/car blista", 6).size() == 1 && c.world.Suggest("car", 6).empty() && c.world.Suggest("/x", 6).empty(), "hud: with the order written, only that one");
    Check(c.Run("cmd", "RegisterCommand('here', function() end) RegisterCommand('+hold', function() end) TriggerEvent('chat:removeSuggestion', '/care') TriggerEvent('chat:clear') TriggerEvent('chat:addSuggestions', 7) TriggerEvent('chat:addSuggestion')")
          && c.world.Suggest("/h", 6).size() == 1 && c.world.Suggest("/+", 6).empty() && c.world.Suggest("/care", 6).empty() && c.link.cleared == 1, "hud: the orders of this game, and the ones that are taken out");
    c.Event("chat:addMessage", mp::Writer().Array(1).Map(1).Text("args").Array(1).Text("drawn").Take());
    c.Step(2);
    setting("scarlett_hud", "none");
    c.Event("chat:addMessage", mp::Writer().Array(1).Map(1).Text("args").Array(1).Text("not drawn").Take());
    c.Step(2);
    Check(c.world.Hud() == kHudShop && c.Said("chat drawn") && !c.Said("chat not drawn"), "hud: when a resource has its own chat, the messages are for it");

    // Who keeps the money of the game takes its old shop away, that has another money of its own.
    setting("scarlett_hud", "chat,-shop");
    Check(c.world.Hud() == kHudChat, "hud: without the old shop when the server has its own money");
    Check(c.Run("poor", "print('nothing', select('#', ScarlettGameMoney()), select('#', ScarlettSetGameMoney(5, 6)))") && c.Said("nothing\t0\t0") && c.link.moneySet == 0, "hud: without the wallet of the game there is no answer");
    c.link.wallet = true; c.link.inHand = 120; c.link.saved = 9000;
    Check(c.Run("rich", "print('has', ScarlettGameMoney()) print('now', ScarlettSetGameMoney(50, 700))") && c.Said("has\t120\t9000") && c.Said("now\t50\t700") && c.link.inHand == 50 && c.link.saved == 700, "hud: the money of the game is read and written");

    c.link.talking = {"", "you"};
    c.Player(4, "you", "You");
    c.Player(5, "far", "Far");
    setting("scarlett_hud", "voice");
    Check(c.Run("v", "print('usual', NetworkGetTalkerProximity()) MumbleSetTalkerProximity(12.5) print('voice', MumbleGetTalkerProximity(), NetworkIsPlayerTalking(PlayerId()), MumbleIsPlayerTalking(4), MumbleIsPlayerTalking(5), MumbleIsConnected())")
          && c.Said("voice\t12.5\ttrue\ttrue\tfalse\ttrue") && c.Said("usual\t30") && c.link.voice == 12.5 && c.link.ears == 0, "hud: who talks, and how far");
    Check(c.Run("w", "MumbleSetAudioOutputDistance(9.0) print('loud', ScarlettVoiceVolume(4), ScarlettVoiceVolume(4, 0.4), ScarlettVoiceVolume(4), ScarlettVoiceVolume(4, 7.0), ScarlettVoiceVolume(99), ScarlettVoiceVolume(PlayerId(), 0))")
          && c.Said("loud\t1.0\t0.4\t0.4\t2.0\tnil\tnil") && c.link.ears == 9 && c.link.voice == 12.5 && c.link.volumes.size() == 1, "hud: how loud each one is, and how far this player hears");
    Check(c.Run("bye", "ExecuteCommand('disconnect')") && c.link.left == 1 && !c.Sent(MessageKind::ClientCommand, ""), "hud: a script may take the player out, as in the console of FiveM");
    c.world.OnNewSession("another");
    c.Step(2);
    Check(c.world.Hud() == kHudAll && c.world.Suggest("/", 6).empty() && c.link.voice == 0, "hud: nothing stays for the next server");
}

static void Base() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) { std::printf("--   base resources: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto code = [&](const wchar_t* name) { return FileText(std::wstring(folder) + L"\\" + name + L"\\client.lua"); };

    Client c(L"base");
    bool dead = false, loaded = true;
    float at[3] = {1, 2, 3};
    int blips = 0, moved = 0;
    std::set<uint32_t> marks;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        const auto pack = [](float v) { uint32_t b = 0; std::memcpy(&b, &v, 4); return uint64_t(b); };
        ret[0] = 0;
        if (name == "IsEntityDead") ret[0] = dead;
        else if (name == "IsScreenFadedIn") ret[0] = loaded;
        else if (name == "ResurrectPed") dead = false;
        else if (name == "HasCollisionLoadedAroundEntity") ret[0] = 1;
        else if (name == "GetEntityCoords") { ret[0] = pack(at[0]) | pack(at[1]) << 32; ret[1] = pack(at[2]); }
        else if (name == "SetEntityCoords") { at[0] = detail::CellFloat(in.at[2]); at[1] = detail::CellFloat(in.at[2] >> 32); at[2] = detail::CellFloat(in.at[3]); ++moved; }
        else if (name == "AddBlipForCoord") { ret[0] = uint64_t(++blips); marks.insert(uint32_t(blips)); }
        else if (name == "RemoveBlip") marks.erase(uint32_t(in.memory[0][0]));
        return true;
    };
    c.Join();
    c.Player(4, "you", "You");
    c.Player(5, "far", "Far");
    Check(c.Run("watch", "AddEventHandler('playerSpawned', function(where) print('spawned', math.floor(where.x), math.floor(where.y), math.floor(where.z)) end)"), "base: somebody waits for the player");
    Check(c.Run("spawnmanager", code(L"spawnmanager")) && c.Until([&] { return c.Said("spawned\t1\t2\t3"); }) && moved == 0, "base: spawnmanager tells that the player is in the world, without moving anybody");
    c.link.log.clear();
    dead = true;
    c.Step(300);
    Check(dead, "base: by itself it does not wake up the player: the game and the revives of Scarlett do");
    dead = false;
    Check(c.Until([&] { return c.Said("spawned\t1\t2\t3"); }) && moved == 0, "base: after each death it tells it again");
    c.link.log.clear();
    Check(c.Run("mode", R"(
        local id = exports.spawnmanager:addSpawnPoint({ x = 10, y = 20, z = 30, heading = 90 })
        print('point', id, #exports.spawnmanager:getSpawnPoints(), pcall(exports.spawnmanager.addSpawnPoint, exports.spawnmanager, { x = 1 }))
        exports.spawnmanager:spawnPlayer(id, function(where) print('called', where.x) end)
        exports.spawnmanager:setAutoSpawn(true)
    )") && c.Until([&] { return c.Said("called\t10.0"); }) && at[0] == 10 && at[2] == 30 && c.Said("point\t1\t1\tfalse") && c.Said("spawned\t10\t20\t30"), "base: a game mode puts the player where it wants");
    at[0] = 500;
    dead = true;
    Check(c.Until([&] { return !dead && at[0] == 10; }), "base: with the automatic spawn, who dies comes back at the point");
    c.link.log.clear();
    Check(c.Run("own", "exports.spawnmanager:setAutoSpawnCallback(function() print('my turn') exports.spawnmanager:spawnPlayer({ x = 7.0, y = 8.0, z = 9.0 }) end)"), "base: with a callback");
    dead = true;
    Check(c.Until([&] { return !dead && at[0] == 7; }) && c.Said("my turn"), "base: the mode decides each time");
    c.link.log.clear();
    Check(c.Run("force", "exports.spawnmanager:loadSpawns('{\"spawns\":[{\"x\":1,\"y\":1,\"z\":1}]}') exports.spawnmanager:removeSpawnPoint(1) exports.spawnmanager:forceRespawn() print('left', #exports.spawnmanager:getSpawnPoints())") && c.Said("left\t1")
          && c.Until([&] { return c.Said("my turn"); }), "base: the points of a file, and starting again");

    const auto place = [](mp::Writer& w, int player, double x, int bucket) { w.Array(5).Int(player).Number(x).Number(0).Number(0).Int(bucket); };
    const auto places = [&](int bucketOfFar) { mp::Writer w; w.Array(1).Array(3); place(w, 3, 0, 0); place(w, 4, 5, 0); place(w, 5, 900, bucketOfFar); c.Event("scarlett:playerblips", w.Take()); c.Step(3); };
    Check(c.Run("playerblips", code(L"playerblips")), "base: playerblips starts");
    places(0);
    Check(marks.size() == 1 && blips == 1, "base: a mark for who is far away, and none for who is here, that has one already");
    places(0);
    Check(marks.size() == 1 && blips == 1, "base: the same mark moves");
    places(2);
    Check(marks.empty(), "base: another world is not seen");
    places(0);
    c.Stop("playerblips");
    Check(c.Until([&] { return !c.world.IsRunning("playerblips"); }) && marks.empty(), "base: and takes its marks with it");

    { Message m; m.kind = MessageKind::Convar; m.name = "voice_range"; m.text = "18"; c.Send(m); }
    Check(c.Run("voice", code(L"voice")) && c.Until([&] { return c.link.voice == 18; }), "base: the range of server.cfg");
    Check(c.Run("shout", "ExecuteCommand('voicerange')") && c.Until([&] { return c.link.voice == 36; }) && c.Said("You shout: you are heard up to 36 m"), "base: a shout is the double");
    Check(c.Run("whisper", "ExecuteCommand('voicerange')") && c.Until([&] { return c.link.voice == 4.5; }) && c.Said("You whisper: you are heard up to 5 m"), "base: a whisper is a quarter");
    { Message m; m.kind = MessageKind::Convar; m.name = "voice_range"; m.text = ""; c.Send(m); }
    Check(c.Until([&] { return c.link.voice == 7.5; }), "base: without it, the range is the one of the server");
    Check(c.Run("back", "ExecuteCommand('voicerange') print('way', exports.voice:GetWay(), exports.voice:SetWay(9))") && c.Until([&] { return c.link.voice == 0; }) && c.Said("way\t2\tfalse"), "base: and a normal voice is the one of the server, without numbers of its own");
    c.link.log.clear();
    c.Event("voice:volume", mp::Writer().Array(4).Text("set").Text("You").Int(4).Int(40).Take());
    c.Event("voice:volume", mp::Writer().Array(4).Text("set").Text("Far").Int(5).Int(300).Take());
    c.Event("voice:volume", mp::Writer().Array(2).Text("nobody").Text("Zoe").Take());
    c.Event("voice:volume", mp::Writer().Array(3).Text("set").Text("You").Int(4).Take());
    Check(c.Until([&] { return c.Said("You: 40 %") && c.Said("Far: 200 %") && c.Said("There is nobody with that name: Zoe"); }) && c.link.volumes["you"] == 0.4 && c.link.volumes["far"] == 2.0 && c.link.volumes.size() == 2, "base: how loud each player is");
    c.Event("voice:radio", mp::Writer().Array(2).Text("in").Int(25).Take());
    Check(c.Until([&] { return c.Said("Radio: channel 25"); }), "base: the channel of the radio");
    c.link.log.clear();
    Check(c.Run("chat", FileText((std::wstring(folder) + L"\\chat\\texts.lua").c_str()) + "\n" + code(L"chat")) && c.Sent(MessageKind::ClientEvent, "chat:init"), "base: chat asks for the orders");
    c.Event("chatMessage", mp::Writer().Array(3).Text("Ana").Array(3).Int(255).Int(0).Int(0).Text("old way").Take());
    Check(c.Until([&] { return c.Said("chat Ana: old way"); }) && c.Run("ex", "exports.chat:addMessage({ args = { 'Bea', 'by export' } })") && c.Until([&] { return c.Said("chat Bea: by export"); }), "base: the message of the old resources, and the export");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "base: no errors");
}

/// The core of Scarlett (menus, notices, bars, places), flying, and what the city and roleplay do in the game of the player.
static void Core() {
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   core: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto read = [](const std::wstring& folder, std::initializer_list<const wchar_t*> names) {
        std::vector<std::string> all;
        for (const wchar_t* n : names) all.push_back(FileText(folder + L"\\" + n));
        return all;
    };
    const std::wstring at = base, shop = bazaar;
    Client c(L"core");
    c.link.language = "en";
    int health = 200, blips = 0;
    float where[3] = {100, 50, 30}, ground = 20, heading = -1;
    bool frozen = false, solid = true, safe = false, driving = false, bound = false;
    std::set<uint32_t> marks;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = 0;
        if (name == "GetEntityHealth") ret[0] = uint64_t(health);
        else if (name == "GetEntityMaxHealth") ret[0] = 200;
        else if (name == "SetEntityHealth") health = int(in.at[2]);
        else if (name == "CuffPed") bound = true;
        else if (name == "UncuffPed") bound = false;
        else if (name == "IsPedCuffed") ret[0] = bound;
        else if (name == "IsEntityDead") ret[0] = health <= 0;
        else if (name == "DoesEntityExist") ret[0] = 1;
        else if (name == "GetFrameTime") ret[0] = detail::FloatCell(0.02f);
        else if (name == "GetEntityCoords") { ret[0] = Two(where[0], where[1]); ret[1] = detail::FloatCell(where[2]); }
        else if (name == "SetEntityCoordsNoOffset") { where[0] = F(in.at[2]); where[1] = F(in.at[2] >> 32); where[2] = F(in.at[3]); }
        else if (name == "SetEntityHeading") heading = F(in.at[2]);
        else if (name == "FreezeEntityPosition") frozen = in.at[2] != 0;
        else if (name == "SetEntityCollision") solid = in.at[2] != 0;
        else if (name == "SetEntityInvincible") safe = in.at[2] != 0;
        else if (name == "GetGroundZFor_3dCoord") { const float z = ground; std::memcpy(reinterpret_cast<void*>(in.at[2]), &z, 4); ret[0] = 1; }
        else if (name == "GetVehiclePedIsIn" && driving) { ret[0] = c.link.car.lo; ret[1] = c.link.car.hi; }
        else if (name == "GetPedInVehicleSeat" && driving) { ret[0] = c.link.me.lo; ret[1] = c.link.me.hi; }
        else if (name == "AddBlipForCoord") { ret[0] = uint64_t(++blips); marks.insert(uint32_t(blips)); }
        else if (name == "RemoveBlip") marks.erase(uint32_t(in.memory[0][0]));
        else if (name == "IsModelInCdimage") ret[0] = 1;
        return true;
    };
    c.Join();
    bool mark = false, there = true;
    const auto play = c.link.play;
    c.link.play = [&, play](const std::string& name, const Cells& in, uint64_t* ret) {
        if (name == "IsWaypointActive") { ret[0] = mark; return true; }
        if (name == "GetWaypointCoords") { ret[0] = Two(700, -300); ret[1] = 0; return true; }
        if (name == "HasCollisionLoadedAroundEntity") { ret[0] = there || where[0] < 500; return true; }
        if (name == "GetGroundZFor_3dCoord" && !there && where[0] > 500) { ret[0] = 0; return true; }
        return play(name, in, ret);
    };
    const auto run = [&](const std::string& id, const std::vector<std::string>& code, const std::string& more = "") {
        const size_t before = c.sent.size();
        c.Start(id, c.offer.Resource(id, code, more));
        return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
    };
    const auto call = [&](const std::string& name, const std::string& body = "{}") { c.pages.log.clear(); c.sent.clear(); c.pages.Call("scarlett", name, body); c.Step(4); };
    const auto told = [&](const std::string& name) { const Message* m = c.Sent(MessageKind::ClientEvent, name); return m ? Hex(m->data) : std::string(); };
    const auto seconds = [&](int n) { c.Step(n * 63); };

    // Until the page answers, what it would say goes to the chat, and no menu keeps the keyboard.
    Check(run("scarlett", read(at + L"\\scarlett", {L"lib.lua", L"client.lua", L"places_client.lua"}), "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n") && !told("scarlett:here").empty(), "core: it starts, and tells the server");
    c.Event("scarlett:notify", mp::Writer().Array(1).Map(2).Text("en").Text("Without a page").Text("es").Text("Sin pagina").Take());
    c.Step(3);
    Check(c.Said("chat Scarlett: Without a page"), "core: without its page, the notices go to the chat");
    const auto menu = [&](int token) {
        c.pages.log.clear();
        c.Event("scarlett:menu", mp::Writer().Array(2).Int(token).Map(2).Text("title").Map(2).Text("en").Text("Shop").Text("es").Text("Tienda").Text("options").Array(1).Map(2).Text("label").Text("Burger").Text("ask").Map(2).Text("type").Text("number").Text("max").Int(9).Take());
        c.Step(3);
    };
    c.sent.clear();
    menu(1);
    Check(!c.pages.hold.Any() && told("scarlett:menu:pick") == "9301ffc0" && c.Said("chat Scarlett: The menus need the pages"), "core: and a menu is closed, instead of leaving the player without keys: " + told("scarlett:menu:pick"));

    call("ready");
    Check(c.pages.Saw("In your pocket"), "core: the page gets its words in the language of the player");
    menu(7);
    Check(c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"title\":\"Shop\"") && c.pages.Saw("\"label\":\"Burger\"") && c.pages.Saw("\"max\":9") && c.pages.Saw("\"min\":1"), "core: a menu of the server");
    call("seen", R"({"token":7})");
    call("pick", R"({"token":6,"index":1,"value":3})");
    Check(told("scarlett:menu:pick").empty(), "core: what is picked in one that is gone is not sent");
    call("pick", R"({"token":7,"index":1,"value":3})");
    Check(told("scarlett:menu:pick") == "93070103", "core: what is picked goes to the server: " + told("scarlett:menu:pick"));
    call("close");
    Check(!c.pages.hold.Any() && told("scarlett:menu:pick") == "9307ffc0" && c.pages.Saw("\"type\":\"close\""), "core: and closing it");
    menu(8);
    c.Event("scarlett:menu", mp::Writer().Array(0).Take());
    c.Step(3);
    Check(!c.pages.hold.Any(), "core: the server closes it too");
    menu(9);
    call("seen", R"({"token":9})");
    c.sent.clear();
    c.pages.released = true;
    c.Step(3);
    Check(!c.pages.hold.Any() && told("scarlett:menu:pick") == "9309ffc0", "core: with the emergency key it goes, and the server knows");
    c.Step(260);
    menu(10);
    const bool held = c.pages.hold.keyboard;
    seconds(3);
    Check(held && !c.pages.hold.Any(), "core: a menu that nobody sees gives the keyboard back");
    call("ready");

    // One of another resource, in the same game.
    Check(run("mine", {read(at + L"\\scarlett", {L"lib.lua"})[0], R"(
        RegisterCommand('open', function() Scarlett.menu({ title = 'Mine', options = {
            { label = 'More', action = function() return { title = 'Inside', options = { { label = 'Out', action = function() print('out') return false end } } } end },
            { label = 'Say', ask = { type = 'number' }, action = function(value) print('value', value) end } } }) end)
        RegisterCommand('fill', function() Scarlett.bar('fuel', { label = 'Fuel', full = 3 }) end)
    )"}), "core: a resource with the library");
    const auto type = [&](const std::string& line) { c.link.log.clear(); c.pages.log.clear(); c.world.OfferCommand("/" + line); c.Step(4); };
    const auto token = [&] {
        for (auto l = c.pages.log.rbegin(); l != c.pages.log.rend(); ++l) if (const size_t i = l->find("\"token\":"); i != std::string::npos) return std::to_string(std::atoi(l->c_str() + i + 8));
        return std::string("0");
    };
    type("open");
    Check(c.pages.hold.keyboard && c.pages.Saw("\"title\":\"Mine\""), "library: opens a menu of its own");
    std::string number = token();
    call("seen", "{\"token\":" + number + "}");
    call("pick", "{\"token\":" + number + ",\"index\":2,\"value\":12}");
    Check(c.Said("value\t12") && c.pages.hold.keyboard && told("scarlett:menu:pick").empty(), "library: the answer stays in this game");
    number = token();
    call("pick", "{\"token\":" + number + ",\"index\":1}");
    Check(c.pages.Saw("\"title\":\"Inside\""), "library: a menu inside of another");
    number = token();
    call("pick", "{\"token\":" + number + ",\"index\":1}");
    Check(c.Said("out") && !c.pages.hold.Any(), "library: and an action that closes it");
    type("fill");
    Check(c.pages.Saw("\"id\":\"mine/fuel\"") && c.pages.Saw("\"full\":1"), "library: a bar, never over the whole");
    type("open");
    c.pages.log.clear();
    c.Stop("mine");
    Check(c.Until([&] { return !c.world.IsRunning("mine"); }) && !c.pages.hold.Any() && c.pages.Saw("\"bars\":["), "library: what it had goes with it");

    // The places.
    const auto places = [&](double x) { c.Event("scarlett:places", mp::Writer().Array(1).Array(1).Map(6).Text("id").Int(4).Text("x").Number(x).Text("y").Number(50).Text("z").Number(30).Text("reach").Number(2).Text("label").Text("Food").Take()); seconds(1); };
    places(101);
    Check(marks.size() == 1 && c.pages.Saw("\"label\":\"Food\""), "places: a point on the map, and what there is here");
    c.sent.clear();
    c.pages.down.insert('E'); c.Step(3); c.pages.down.erase('E'); c.Step(2);
    Check(told("scarlett:place:use") == "9104", "places: E uses it: " + told("scarlett:place:use"));
    places(300);
    c.sent.clear();
    type("use");
    Check(marks.size() == 1 && told("scarlett:place:use").empty(), "places: from far away there is nothing to use");
    c.Convar("scarlett_places", "off");
    places(300);
    Check(marks.empty(), "places: the server takes the points away");

    Check(run("admin", read(at + L"\\admin", {L"lib.lua", L"config.lua", L"client.lua"})), "admin: starts");
    const auto order = [&](const char* name, bool on) { c.Event(name, mp::Writer().Array(1).Bool(on).Take()); c.Step(3); };
    c.Step(3);
    c.sent.clear();
    c.pages.down.insert(VK_F4); c.Step(3); c.pages.down.erase(VK_F4); c.Step(2);
    Check(!told("admin:open").empty(), "admin: F4 asks the server for the menu");

    // The mark of the map: up there first, until that part of the city is there and says where its ground is.
    order("admin:mark", true);
    Check(Near(where[0], 100) && !frozen, "mark: without one nobody moves");
    mark = true;
    ground = 41;
    order("admin:mark", true);
    Check(c.Until([&] { return !frozen; }) && Near(where[0], 700) && Near(where[1], -300) && Near(where[2], 42) && solid, "mark: to its ground");
    seconds(3);
    where[0] = 100; where[1] = 50; where[2] = 30;
    ground = 29;
    there = false;
    order("admin:mark", true);
    Check(frozen && where[2] > 500, "mark: held up there while it comes");
    seconds(9);
    Check(!frozen && solid && Near(where[0], 100) && Near(where[1], 50) && Near(where[2], 30), "mark: if it does not come, back to where they were");
    order("admin:mark", true);
    const bool high1 = frozen && where[2] > 500;
    c.Stop("admin");
    const bool gone = c.Until([&] { return !c.world.IsRunning("admin"); });
    seconds(3);
    Check(gone && high1 && !frozen && Near(where[0], 100) && where[2] < 31, "mark: if the resource stops on the way, nobody stays up there");
    there = true; mark = false; ground = 20;
    where[0] = 100; where[1] = 50; where[2] = 30;
    Check(run("admin", read(at + L"\\admin", {L"lib.lua", L"config.lua", L"client.lua"})), "admin: starts after that");

    // Flying. It looks north and level: W goes to where y grows.
    order("admin:fly", true);
    Check(frozen && !solid, "fly: the player is held, and goes through things");
    c.pages.down = {'W'};
    c.Step(50);
    const float one = where[1] - 50;
    Check(one > 5 && Near(where[0], 100) && Near(where[2], 30) && Near(heading, 0), "fly: forward is where the camera looks: " + std::to_string(one));
    c.pages.down = {'W', VK_SHIFT};
    const float from = where[1];
    c.Step(50);
    Check(where[1] - from > one * 2, "fly: faster with Shift");
    c.pages.down = {VK_SPACE};
    c.Step(20);
    const float high = where[2];
    c.pages.down = {};
    c.Step(20);
    Check(high > 32 && Near(where[2], high), "fly: up, and still when nothing is pressed");
    menu(11);
    c.pages.down = {'W'};
    const float stay = where[1];
    c.Step(20);
    c.pages.down = {};
    Check(Near(where[1], stay), "fly: not while there is a menu");
    call("close");
    order("admin:fly", false);
    Check(!frozen && solid && Near(where[2], ground + 1) && safe, "fly: it leaves them on the ground, and the fall does not count");
    seconds(6);
    Check(!safe, "fly: afterwards they can be hurt again");
    order("admin:god", true);
    order("admin:fly", true);
    order("admin:fly", false);
    seconds(6);
    Check(safe, "fly: unless they have /god");
    order("admin:god", false);
    order("admin:freeze", true);
    frozen = false;  // another body, after dying
    seconds(2);
    Check(frozen, "freeze: it holds them, also after dying");
    order("admin:freeze", false);
    seconds(2);
    Check(!frozen, "freeze: and lets them go");
    driving = true;
    safe = false;
    order("admin:fly", true);
    c.Stop("admin");
    Check(c.Until([&] { return !c.world.IsRunning("admin"); }) && !frozen && solid && !safe, "fly: if the resource stops in the air, nobody stays held, nor without being hurt");
    driving = false;
    Check(run("admin", read(at + L"\\admin", {L"lib.lua", L"config.lua", L"client.lua"})), "admin: starts again");
    order("admin:fly", true);
    order("admin:fly", false);
    order("admin:freeze", true);
    const bool both = safe && frozen;
    c.Stop("admin");
    Check(c.Until([&] { return !c.world.IsRunning("admin"); }) && both && !frozen && !safe, "admin: what it does to a player ends with it, also if they leave the server");

    // Watching somebody: their own body goes along, and nobody sees it here either.
    {
        bool seen = true;
        float hers[3] = {400, 60, 25};
        const auto usual = c.link.play;
        c.link.play = [&, usual](const std::string& name, const Cells& in, uint64_t* ret) {
            if (name == "GetEntityCoords" && in.at[0] == c.link.other.lo && in.at[1] == c.link.other.hi) { ret[0] = Two(hers[0], hers[1]); ret[1] = detail::FloatCell(hers[2]); return true; }
            if (name == "SetEntityVisible") seen = in.at[2] != 0;
            return usual(name, in, ret);
        };
        c.Player(14, "near", "Near");
        c.Player(15, "far", "Far");
        where[0] = 100; where[1] = 50; where[2] = 30;
        const auto watch = [&](int who, double x) { c.Event("admin:spectate", mp::Writer().Array(2).Int(who).Vector(mp::Vec{x, 1, 2}).Take()); c.Step(3); };
        const auto come = [&] { c.Event("admin:spectate", mp::Writer().Array(2).Bool(false).Vector(mp::Vec{100, 50, 30}).Take()); c.Step(3); };
        Check(run("admin", read(at + L"\\admin", {L"lib.lua", L"config.lua", L"client.lua"})), "spectate: the administration starts");
        watch(14, 390);
        Check(frozen && !solid && !seen && safe && Near(where[0], 400) && Near(where[2], 25), "spectate: they are where the other one is, not seen, and nothing touches them");
        hers[0] = 420;
        c.Step(2);
        Check(Near(where[0], 420), "spectate: and go along");
        watch(15, 900);
        Check(Near(where[0], 900) && !seen, "spectate: of somebody who is not here yet, where the server says");
        come();
        seconds(1);
        Check(!frozen && solid && seen && !safe && Near(where[0], 100) && Near(where[1], 50), "spectate: back where they were, as they were");
        watch(14, 390);
        const bool there2 = !seen && Near(where[0], 420);
        c.Stop("admin");
        const bool stopped = c.Until([&] { return !c.world.IsRunning("admin"); });
        Check(stopped && there2, "spectate: the resource stops");
        seconds(1);  // it is let go when there is ground under it
        Check(seen && solid && !frozen && !safe && Near(where[0], 100), "spectate: and they are back, as they were: " + std::to_string(seen) + std::to_string(solid) + std::to_string(frozen) + std::to_string(safe) + " " + std::to_string(where[0]));
        c.link.play = usual;
    }

    // Who killed them: a camera in front of that player, which is always given back.
    {
        float cam[3] = {}, look[3] = {};
        bool shown = false, active = false, dark = false;
        int made = 0, broken = 0;
        const auto usual = c.link.play;
        c.link.play = [&, usual](const std::string& name, const Cells& in, uint64_t* ret) {
            const auto point = [&](float out[3]) { out[0] = F(in.at[1]); out[1] = F(in.at[1] >> 32); out[2] = F(in.at[2]); };
            if (name == "GetEntityCoords" && in.at[0] == c.link.other.lo && in.at[1] == c.link.other.hi) { ret[0] = Two(400, 60); ret[1] = detail::FloatCell(25); return true; }
            if (name == "GetEntityHeading") { ret[0] = 0; return true; }  // it looks north
            if (name == "CreateCam" || name == "CreateCamera") { ret[0] = uint64_t(++made); return true; }
            if (name == "SetCamCoord") point(cam);
            else if (name == "PointCamAtCoord") point(look);
            else if (name == "SetCamActive") active = in.at[1] != 0;
            else if (name == "RenderScriptCams") shown = in.at[0] != 0;
            else if (name == "DestroyCam") ++broken;
            else if (name == "IsScreenFadedOut") { ret[0] = dark; return true; }
            return usual(name, in, ret);
        };
        const auto killed = [&](int by) { c.Event("killcam:show", mp::Writer().Array(1).Int(by).Take()); c.Step(4); };
        health = 200;
        Check(run("killcam", read(at + L"\\killcam", {L"client.lua"})), "killcam: starts");
        killed(14);
        Check(!shown && made == 0, "killcam: not while they are alive");
        seconds(2);
        health = 0;
        killed(14);
        Check(shown && active && cam[1] > 61 && cam[1] < 63 && Near(look[0], 400) && look[1] < 61, "killcam: in front of who did it, looking at them: " + std::to_string(cam[1]) + " " + std::to_string(look[1]));
        seconds(2);
        Check(shown && broken == 0, "killcam: for a while");
        seconds(4);
        Check(!shown && !active && made == 1 && broken == 1, "killcam: and it ends by itself");
        killed(14);
        const bool again = shown;
        health = 200;
        c.Step(3);
        Check(again && !shown && broken == 2, "killcam: when they get up, at once");
        health = 0;
        killed(14);
        dark = true;
        c.Step(3);
        Check(!shown && broken == 3, "killcam: and when the screen goes black to take them somewhere else");
        dark = false;
        killed(15);
        seconds(3);
        Check(!shown && made == 3, "killcam: of somebody whose body does not arrive, nothing");
        killed(14);
        const bool last = shown;
        c.Stop("killcam");
        Check(c.Until([&] { return !c.world.IsRunning("killcam"); }) && last && !shown && broken == 4, "killcam: if the resource stops, the camera is given back");
        health = 200;
        c.link.play = usual;
    }

    // The city: health and clothes.
    Check(run("scarlett-city", read(shop + L"\\scarlett-city", {L"client.lua"})), "city: starts");
    const auto heal = [&](double part) { c.Event("scarlett-city:health", mp::Writer().Array(1).Number(part).Take()); c.Step(3); };
    health = 50; heal(0.25);
    Check(health == 100, "city: a part of the health: " + std::to_string(health));
    heal(1);
    Check(health == 200, "city: never over the whole");
    health = 0; heal(0.5);
    Check(health == 0, "city: and it does not bring back the dead");
    health = 200;
    c.link.worn = {0x200000001ull};
    c.sent.clear();
    c.Event("scarlett-city:wear", mp::Writer().Array(1).Int(9).Take());
    Check(c.Until([&] { return !told("scarlett-city:worn").empty(); }) && told("scarlett-city:worn") == "9209c3" && c.link.wearing.size() == 1, "city: a piece of clothing is put on, and the server hears it: " + told("scarlett-city:worn"));

    // Roleplay: wounds, hunger, and none of them kills.
    Check(run("scarlett-roleplay", [&] { std::vector<std::string> all = read(at + L"\\scarlett", {L"lib.lua"}); for (std::string& s : read(shop + L"\\scarlett-roleplay", {L"config.lua", L"client.lua"})) all.push_back(s); return all; }()) && !told("scarlett-roleplay:here").empty(), "roleplay: starts");
    seconds(3);
    Check(health == 200, "roleplay: who is well stays well");
    c.pages.log.clear();
    health = 70;
    seconds(2);
    Check(c.pages.Saw("You are bleeding"), "roleplay: a bad wound bleeds");
    seconds(12);
    Check(health < 70 && health > 50, "roleplay: little by little: " + std::to_string(health));
    c.Event("scarlett-roleplay:closed", mp::Writer().Array(0).Take());
    c.Step(3);
    int left = health;
    seconds(9);
    Check(health == left && c.pages.Saw("You no longer bleed"), "roleplay: a bandage stops it");
    health = 200; seconds(2); health = 24; seconds(30);
    left = health;
    seconds(20);
    Check(left == 20 && health == 20, "roleplay: it stops before it kills: " + std::to_string(health));
    health = 200; seconds(2);
    c.Convar("scarlett_injuries", "off");
    health = 60; seconds(10);
    Check(health == 60, "roleplay: the server turns the wounds off");
    c.Convar("scarlett_injuries", "on");
    health = 200; seconds(2);
    c.pages.log.clear();
    const auto needs = [&](int food, int drink) { c.Event("scarlett-roleplay:needs", mp::Writer().Array(2).Int(food).Int(drink).Take()); c.Step(3); };
    needs(50, 30);
    Check(c.pages.Saw("\"id\":\"scarlett-roleplay/food\"") && c.pages.Saw("\"full\":0.5"), "roleplay: the bars of food and water");
    seconds(11);
    const bool well = health == 200;
    needs(0, 30);
    seconds(21);
    Check(well && health < 200 && health >= 190 && c.pages.Saw("You are losing health"), "roleplay: only who is starving loses health: " + std::to_string(health));
    c.Convar("scarlett_injuries", "off");  // hunger alone
    health = 51; seconds(31);
    Check(health == 50, "roleplay: and hunger stops too: " + std::to_string(health));
    c.Convar("scarlett_injuries", "on");
    order("admin:god", true);
    health = 200; seconds(2); health = 40; seconds(12);
    Check(health == 40, "roleplay: with /god there is none of it");
    order("admin:god", false);
    health = 200;
    const auto cuffs = [&](bool on) { c.Event("scarlett-roleplay:cuffs", mp::Writer().Array(1).Bool(on).Take()); c.Step(3); };
    cuffs(true);
    const bool behind = bound;
    bound = false;  // another body: it comes without them
    seconds(1);
    const bool kept = bound;
    cuffs(false);
    seconds(1);
    Check(behind && kept && !bound, "roleplay: the hands of whoever is in handcuffs go behind the back, also after coming back to life");
    cuffs(true);
    marks.clear();
    for (int i = 0; i < 2; ++i) { c.Event("scarlett-roleplay:mark", mp::Writer().Array(3).Number(1).Number(2).Number(3).Take()); c.Step(3); }
    Check(marks.size() == 1, "roleplay: one call on the map at a time");
    c.pages.log.clear();
    c.Stop("scarlett-roleplay");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett-roleplay"); }) && marks.empty() && !bound && c.pages.Saw("\"bars\":[]"), "roleplay: it takes its bars, its mark and the handcuffs with it");
    order("scarlett:hold", true);
    const bool tied = frozen;
    order("scarlett:hold", false);
    const bool loose = !frozen;
    order("scarlett:hold", true);
    c.Stop("scarlett");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett"); }) && tied && loose && !frozen, "core: whoever is in handcuffs is held, and nobody stays so without it");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "core: no errors");
}

/// The phone and the garage of the bazaar, together, with everything of the player but the drawing.
/// The money of the server and the one of the game are the same one, and the list of players.
static void MoneyAndList() {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH)) { std::printf("--   money: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring at = base;
    const auto file = [&](const wchar_t* name) { return FileText(at + L"\\" + name); };
    Client c(L"money");
    c.link.language = "es";
    c.link.wallet = true; c.link.inHand = 777; c.link.saved = 88;
    bool dead = false;
    c.link.play = [&](const std::string& name, const Cells&, uint64_t* ret) { ret[0] = name == "IsEntityDead" ? dead : name == "GetEntityHealth" ? 200 : 0; return true; };
    c.Join();
    const auto run = [&](const std::string& id, const std::vector<std::string>& code) {
        c.Start(id, c.offer.Resource(id, code, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
        return c.Until([&] { return c.Reported(id) == 0; });
    };
    const auto told = [&](const char* name) { const Message* m = c.Sent(MessageKind::ClientEvent, name); return m ? Hex(m->data) : std::string(); };
    const auto server = [&](int cash, int bank, int inHand = 0) { c.pages.log.clear(); c.Event("scarlett:money", mp::Writer().Array(4).Int(cash).Int(bank).Int(inHand).Int(0).Take()); c.Step(40); };
    const auto game = [&](int cash, int bank) { c.sent.clear(); c.link.inHand = cash; c.link.saved = bank; c.Step(50); };
    const auto has = [&](int cash, int bank) { return c.link.inHand == cash && c.link.saved == bank; };
    const auto quiet = [&] { return told("scarlett:game:spent").empty() && told("scarlett:game:moved").empty() && told("scarlett:game:earned").empty(); };
    Check(run("scarlett", {file(L"scarlett\\lib.lua"), file(L"scarlett\\client.lua"), file(L"scarlett\\money_client.lua"), file(L"scarlett\\places_client.lua")}), "money: starts");
    c.Step(60);
    Check(has(777, 88) && c.link.moneySet == 0, "money: until the server says how much there is, nothing is touched");
    c.pages.Call("scarlett", "ready");
    c.Step(4);
    server(5000, 15000);
    Check(has(5000, 15000) && c.pages.Saw("\"look\":\"on\"") && c.pages.Saw("\"cash\":5000") && c.pages.Saw("\"top\":17") && quiet(), "money: the game has the one of the server, and it is on the screen, under the weapon of the game");
    Check((c.link.panels & scarlett::hud::PanelBit(scarlett::hud::PanelNamed("money"))) != 0, "money: the counter of the game would say the same, so only one is seen");
    game(0, 88);
    Check(has(5000, 15000) && quiet(), "money: what the game still moves while its save loads is not a purchase");
    c.Step(220);

    game(4200, 15000);
    Check(told("scarlett:game:spent") == "92d10320c2" && c.link.inHand == 4200, "money: a shop of the game charges, and the server is told: " + told("scarlett:game:spent"));
    server(4200, 15000, -800);
    Check(has(4200, 15000) && c.pages.Saw("\"inHand\":-800"), "money: and it says so on the screen");
    game(4300, 14900);
    Check(told("scarlett:game:moved") == "91d09c", "money: a cash machine takes out: " + told("scarlett:game:moved"));
    server(4300, 14900, 100);
    game(4400, 14900);
    Check(told("scarlett:game:earned") == "9164", "money: what the game gives is only told: " + told("scarlett:game:earned"));
    server(4300, 14900);
    Check(has(4300, 14900), "money: and it goes away if the server says that it does not count");

    // The game pays some things with a bit of each one.
    game(4105, 14495);
    Check(told("scarlett:game:spent") == "92d10258c2", "money: a purchase paid with cash and with the bank is one: " + told("scarlett:game:spent"));
    c.link.moneySet = 0;
    c.sent.clear();
    server(3700, 14900, -600);
    Check(has(4105, 14495) && c.link.moneySet == 0, "money: the same in all: it is not moved while the player may be buying");
    c.Step(400);
    Check(has(3700, 14900) && quiet(), "money: and then it is shared out as the server says");

    // More cash than what the shops of the game can take: it goes to its bank.
    server(213321, 80);
    c.Step(10);
    Check(has(20000, 193401) && quiet(), "money: with a lot of cash, the rest is in the bank of the game");
    game(20000, 188401);
    Check(told("scarlett:game:spent") == "92d11388c2", "money: a workshop charges it from there, and the server is told: " + told("scarlett:game:spent"));
    c.link.moneySet = 0;
    c.sent.clear();
    server(208321, 80, -5000);
    c.Step(400);
    Check(has(20000, 188401) && c.link.moneySet == 0 && quiet(), "money: the server charges its cash, and there is nothing to put right");

    // The game does what it is asked some looks later.
    c.link.lateWallet = 6;
    server(9000, 500);
    const bool still = has(20000, 188401);
    c.Step(200);
    Check(still && has(9000, 500) && quiet(), "money: what the server changes arrives some frames later, and it is nobody's purchase");
    game(8900, 500);
    Check(told("scarlett:game:spent") == "9264c2", "money: and the next purchase counts: " + told("scarlett:game:spent"));
    c.sent.clear();
    server(8900, 500, -100);
    c.link.lateWallet = 0;

    // The game loses its things for a moment.
    game(0, 0);
    Check(has(8900, 500) && quiet(), "money: everything gone at once is the game that loads, and not a purchase of everything");
    c.Step(220);
    server(4300, 14900);

    game(4000, 14900);
    c.sent.clear();
    c.Step(300);
    Check(has(4300, 14900) && quiet(), "money: without an answer of the server, what it had said before is what there is");
    c.sent.clear();
    c.link.inHand = 4000; c.Step(16); c.link.saved = 15200;  // one after the other, as a cash machine does
    c.Step(50);
    Check(told("scarlett:game:spent").empty() || !told("scarlett:game:moved").empty(), "money: cash and bank are looked at together");
    server(4300, 14900);

    dead = true;
    c.Step(20);
    game(2300, 14900);
    Check(has(4300, 14900) && quiet(), "money: what the game takes from who dies is given back");
    dead = false;
    game(2300, 14900);
    Check(has(4300, 14900) && quiet(), "money: also a moment after");
    c.Step(1000);

    c.link.wallet = false;
    c.Step(40);
    c.link.wallet = true; c.link.inHand = 1; c.link.saved = 2;
    c.sent.clear();
    c.Step(40);
    Check(has(4300, 14900) && quiet(), "money: another world of the game begins with what there is, and it is not a purchase");

    server(0, 14900);
    c.link.slowWallet = true;
    server(500, 14400);
    const bool empty = has(0, 14400);
    game(500, 14400);
    Check(empty && quiet() && has(500, 14400), "money: the wallet that the game takes a moment to make is not money that it gives: " + told("scarlett:game:earned"));
    server(0, 14900);
    c.link.moneySet = 0;
    server(600, 14300);
    c.Step(1800);
    Check(has(0, 14300) && quiet() && c.link.moneySet <= 8, "money: a game that does not take it is not asked for ever: " + std::to_string(c.link.moneySet));
    c.link.moneySet = 0;
    c.Step(3000);
    Check(c.link.moneySet > 0, "money: only from time to time");
    c.link.slowWallet = false;
    server(4300, 14900);
    Check(has(4300, 14900) && quiet(), "money: and something new is put at once");

    c.pages.log.clear();
    c.link.menu = true;
    c.Step(40);
    const bool covered = c.pages.Saw("\"hidden\":true");
    c.link.menu = false;
    c.Step(40);
    Check(covered && c.pages.Saw("\"hidden\":false"), "money: it is not over the menu of the game");
    c.pages.log.clear();
    c.Convar("scarlett_money_hud", "moves");
    c.Step(40);
    Check(c.pages.Saw("\"look\":\"moves\""), "money: the server chooses how it is seen");
    c.Convar("scarlett_game_money", "off");
    c.Step(40);
    Check(has(777, 88), "money: turned off, the game has what it had");
    game(700, 88);
    Check(quiet() && has(700, 88), "money: and goes on with its own");
    c.Convar("scarlett_game_money", "on");
    c.Step(40);
    const bool again = has(4300, 14900);
    c.Stop("scarlett");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett"); }) && again && has(700, 88), "money: on again, and when the resource stops the game gets its own back");

    // The list of players.
    Check(run("playerlist", {file(L"playerlist\\client.lua")}), "list: starts");
    c.Step(3);
    const auto here = [&] {
        c.pages.log.clear();
        c.Event("playerlist:here", mp::Writer().Array(3).Array(1).Map(3).Text("id").Int(3).Text("name").Text("Ana").Text("ping").Int(38).Int(32).Text("Vice").Take());
        c.Step(3);
    };
    const auto press = [&](int frames) { c.sent.clear(); c.pages.log.clear(); c.pages.down.insert(VK_F2); c.Step(frames); c.pages.down.erase(VK_F2); c.Step(3); };
    c.link.log.clear();
    press(3);
    const bool asked = !told("playerlist:ask").empty();
    here();
    Check(asked && c.Said("Ana  38 ms"), "list: without its page, to the chat");
    c.pages.Call("playerlist", "ready");
    c.Step(3);
    Check(c.pages.Saw("Lista de jugadores"), "list: its words, in the language of the player");
    press(3);
    here();
    Check(!told("playerlist:ask").empty() && c.pages.Saw("\"name\":\"Ana\"") && c.pages.Saw("\"me\":3") && c.pages.Saw("\"most\":32"), "list: F2 shows it");
    c.sent.clear();
    c.Step(260);
    Check(!told("playerlist:ask").empty() && !c.pages.hold.Any(), "list: it is kept up to date, and does not take the control");
    press(3);
    Check(c.pages.Saw("\"type\":\"close\""), "list: again, and it goes");
    c.sent.clear();
    here();
    c.Step(260);
    Check(told("playerlist:ask").empty() && !c.pages.Saw("\"type\":\"list\""), "list: closed, it does not ask for more, nor comes back with a late answer");
    press(60);
    Check(!told("playerlist:ask").empty() && c.pages.Saw("\"type\":\"close\""), "list: held, it goes when the key is let go");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "money and list: no errors");
}

/// To look at a thing and choose, with the names of Scarlett, of ox_target and of qb-target.
static void Targets() {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH)) { std::printf("--   target: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto file = [&](const wchar_t* name) { return FileText(std::wstring(base) + L"\\target\\" + name); };
    Client c(L"target");
    c.link.language = "es";
    // The player is at 0, looks along y, and there is one thing, or the wall.
    uint64_t under = 0;
    float wall[3] = {0, 2, 0};
    int type = 2;
    bool dead = false;
    c.link.play = [&](const std::string& n, const Cells& cells, uint64_t* ret) {
        const auto put = [](uint64_t* to, float x, float y, float z) { uint32_t v[4]; const float f[4] = {x, y, z, 0}; std::memcpy(v, f, 16); to[0] = v[0] | uint64_t(v[1]) << 32; to[1] = v[2]; };
        if (n == "DoesEntityExist") ret[0] = cells.at[0] != 0;
        else if (n == "GetEntityType") ret[0] = uint64_t(type);
        else if (n == "IsEntityAPed") ret[0] = type == 1;
        else if (n == "IsEntityAVehicle") ret[0] = type == 2;
        else if (n == "IsEntityAnObject") ret[0] = type == 3;
        else if (n == "GetEntityModel") ret[0] = 77;
        else if (n == "IsEntityDead") ret[0] = dead;
        else if (n == "GetEntityCoords") { if (cells.at[0] == c.link.car.lo) put(ret, 0, 2.5f, 0); }
        else if (n == "GetShapeTestResult") {
            *reinterpret_cast<uint64_t*>(cells.at[1]) = 1;
            put(reinterpret_cast<uint64_t*>(cells.at[2]), wall[0], wall[1], wall[2]);
            auto* entity = reinterpret_cast<uint64_t*>(cells.at[4]);
            entity[0] = under; entity[1] = under ? 1 : 0;
            ret[0] = 2;
        } else ret[0] = 0;
        return true;
    };
    c.Join();
    const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\nmeta game gta6\nmeta scarlett_dialect fivem\nmeta provide ox_target\nmeta provide qb-target\nmeta provide qtarget\n";
    c.Start("target", c.offer.Resource("target", {file(L"shapes.lua"), file(L"list.lua"), file(L"who.lua"), file(L"names.lua"), file(L"client.lua")}, page));
    Check(c.Until([&] { return c.Reported("target") == 0; }), "target: starts");
    const auto press = [&](int key) { c.pages.down.insert(key); c.Step(2); c.pages.down.erase(key); c.Step(4); };
    const auto hold = [&](bool on) { if (on) { c.pages.log.clear(); c.sent.clear(); c.pages.down.insert(VK_LMENU); } else c.pages.down.erase(VK_LMENU); c.Step(on ? 12 : 3); };
    hold(true); hold(false);
    Check(c.Said("hacen falta las p") && !c.pages.Saw("\"type\":\"open\""), "target: without its page it says so");
    c.pages.Call("target", "ready");
    c.Step(3);
    Check(c.pages.Saw("\"pick\":\"Elegir\""), "target: its words, in the language of the player");

    Check(c.Run("shop", R"LUA(
        local t = exports.ox_target
        t:addGlobalVehicle({ { name = 'boot', label = 'Boot', icon = 'fa-solid fa-car', distance = 3.0, onSelect = function(data) print('boot', data.entity == NetworkGetEntityFromNetworkId(77), data.distance, data.name, data.onSelect) end },
            { name = 'lock', label = 'Lock', serverEvent = 'shop:lock', extra = 5 }, { name = 'far', label = 'Far', distance = 1.0 }, { name = 'no', label = 'No', canInteract = function() return false end } })
        exports['qb-target']:AddTargetModel({ 77 }, { options = { { num = 2, type = 'client', event = 'shop:wash', label = 'Wash', canInteract = function(entity, distance, data) return data.label == 'Wash' and distance == 2.0 end },
            { num = 1, label = 'Repair', job = { mechanic = 2 }, action = function(entity) print('repair', entity == NetworkGetEntityFromNetworkId(77)) end } }, distance = 2.5 })
        AddEventHandler('shop:wash', function(data) print('wash', data.label, data.entity ~= 0) end)
        zone = t:addBoxZone({ name = 'till', coords = vector3(0.0, 4.0, 0.0), size = vector3(1.0, 1.0, 1.0), rotation = 45.0, options = { { label = 'Till', event = 'shop:till' } } })
        AddEventHandler('shop:till', function(data) print('till', data.zone == zone, data.entity) end)
        exports.qtarget:AddCircleZone('bell', vector3(0.0, 1.0, 0.1), 0.3, { name = 'bell' }, { options = { { label = 'Bell', command = 'ring', type = 'command', event = 'ring' } }, distance = 2.0 })
        RegisterCommand('ring', function() print('ring') end)
        t:addSphereZone({ coords = vector3(0.0, 9.0, 0.0), radius = 1.0, options = { label = 'Too far' } })
        t:addModel(88, { label = 'Another' })
        print('zones', t:zoneExists('till'), t:zoneExists('nothing'), t:isActive())
    )LUA") && c.Said("zones\ttrue\tfalse\tfalse"), "target: a resource with the names of ox_target, qtarget and qb-target");

    under = c.link.car.lo;
    hold(true);
    const auto options = [&] { std::string all; for (const std::string& l : c.pages.log) if (l.find("\"type\":\"options\"") != std::string::npos) all = l; return all; };
    std::string seen = options();
    Check(c.pages.Saw("\"type\":\"open\"") && !c.pages.hold.Any(), "target: with Alt held it opens, and takes neither the keys nor the mouse");
    const size_t repair = seen.find("Repair"), wash = seen.find("Wash"), boot = seen.find("Boot"), lock = seen.find("Lock");
    Check(repair < wash && wash < boot && boot < lock && lock != std::string::npos && seen.find("Bell") != std::string::npos, "target: what can be done with what is in front, in the order that they gave: " + seen);
    Check(seen.find("Far") == std::string::npos && seen.find("\"No\"") == std::string::npos && seen.find("Too") == std::string::npos && seen.find("Another") == std::string::npos && seen.find("Till") == std::string::npos, "target: and nothing of what is far, of another thing or not now");
    press(289);
    Check(c.pages.Saw("\"on\":2"), "target: the wheel goes to the next one");
    press(1);
    Check(c.Said("wash\tWash\ttrue") && c.pages.Saw("\"type\":\"close\""), "target: a click does it, and it closes");
    hold(false);
    hold(true); press(288); press(288); press(1);
    const Message* asked = c.Sent(MessageKind::ClientEvent, "shop:lock");
    Check(asked && Hex(asked->data).find(Hex(mp::Writer().Text("entity").Int(77).Take())) != std::string::npos && Hex(asked->data).find(Hex(mp::Writer().Text("extra").Int(5).Take())) != std::string::npos, "target: an event of the server gets the number of the network");
    hold(false);
    hold(true); press(1); hold(false);
    Check(c.Said("repair\ttrue"), "target: qb-target gives only the entity to its actions");
    hold(true); press(289); press(289); press(1); hold(false);
    Check(c.Said("boot\ttrue\t2.0\tboot\tnil"), "target: and ox_target what the option had, without its functions");

    under = 0; wall[1] = 4;
    hold(true);
    seen = options();
    Check(seen.find("Till") != std::string::npos && seen.find("Bell") != std::string::npos && seen.find("Boot") == std::string::npos, "target: the places that the look goes through: " + seen);
    c.pages.log.clear();
    wall[0] = 3; c.Step(12);
    Check(options().find("\"options\":[]") != std::string::npos, "target: it changes as one looks around");
    hold(false);
    Check(c.pages.Saw("\"type\":\"close\""), "target: it goes when the key is let go");
    wall[0] = 0;

    // What the server says, and what its script chose.
    const auto text = [](mp::Writer& w, const char* k, const char* v) { w.Text(k).Text(v); };
    mp::Writer w;
    w.Array(2).Array(1).Map(2).Text("key").Text("bakery/oven").Text("target").Map(4).Text("at").Vector(mp::Vec{0, 3, 0}).Text("size").Number(0.5).Text("reach").Number(3.5).Text("options").Array(1).Map(2).Text("label").Map(2);
    text(w, "en", "Oven"); text(w, "es", "Horno"); text(w, "note", "24 h");
    c.Event("target:some", w.Bool(true).Take());
    c.Step(3);
    hold(true);
    seen = options();
    for (int i = 0; i < 4 && !c.Sent(MessageKind::ClientEvent, "target:use"); ++i) { if (i) press(289); press(1); hold(false); if (!c.Sent(MessageKind::ClientEvent, "target:use")) hold(true); for (int k = 0; k < i; ++k) press(289); }
    asked = c.Sent(MessageKind::ClientEvent, "target:use");
    Check(seen.find("Horno") != std::string::npos && seen.find("24 h") != std::string::npos && asked && Hex(asked->data).find(Hex(mp::Writer().Text("bakery/oven").Int(1).Int(0).Take())) != std::string::npos, "target: one of the server, in the language of the player, is told to it: " + seen);
    hold(false);
    mp::Writer none;
    c.Event("target:some", none.Array(1).Array(1).Map(1).Text("key").Text("bakery/oven").Take());
    c.Stop("shop");
    c.Until([&] { return !c.world.IsRunning("shop"); });
    under = c.link.car.lo; wall[1] = 2;
    // What is only for who is dead.
    mp::Writer wrecks;
    wrecks.Array(1).Array(1).Map(2).Text("key").Text("heists/wreck").Text("target").Map(4).Text("kind").Text("vehicle").Text("dead").Bool(true).Text("reach").Number(3).Text("options").Array(1).Map(1).Text("label").Text("Wreck");
    c.Event("target:some", wrecks.Take());
    c.pages.log.clear();
    hold(true); hold(false);
    Check(options().find("Wreck") == std::string::npos, "target: what is for the dead is not offered on who is not");
    dead = true;
    hold(true); hold(false);
    Check(options().find("Wreck") != std::string::npos, "target: and it is when they are");
    dead = false;
    mp::Writer gone;
    c.Event("target:some", gone.Array(1).Array(1).Map(1).Text("key").Text("heists/wreck").Take());
    c.Step(3);
    c.pages.log.clear();
    hold(true);
    Check(options().empty() && c.pages.Saw("\"type\":\"open\""), "target: what a resource put goes with it: " + options());
    hold(false);
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "target: no errors");
}

static void Bazaar() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   bazaar: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto files = [&](const wchar_t* id, std::initializer_list<const wchar_t*> names) {
        std::vector<std::string> all;
        for (const wchar_t* n : names) all.push_back(FileText((std::wstring(folder) + L"\\" + id + L"\\" + n).c_str()));
        return all;
    };
    std::vector<std::string> phone = files(L"scarlett-phone", {L"config.lua", L"texts.lua", L"client.lua"});
    // The icon of an order, as an owner may have it in their config.lua.
    phone.insert(phone.begin() + 1, "Config.game.hide = {} Config.shortcuts = { { needs = 'scarlett-races', label = 'Races', icon = 'flag', color = '#2C7A4B', command = 'race' } }");
    const std::vector<std::string> garage = files(L"scarlett-garage", {L"config.lua", L"texts.lua", L"page_texts.lua", L"client.lua", L"page.lua"});

    Client c(L"bazaar");
    c.Join();
    const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n";
    const auto run = [&](const std::string& id, const std::vector<std::string>& code) {
        const size_t before = c.sent.size();
        c.Start(id, c.offer.Resource(id, code, page));
        return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
    };
    const auto type = [&](const std::string& line) { c.link.log.clear(); c.pages.log.clear(); c.world.OfferCommand("/" + line); c.Step(3); };
    const auto press = [&](const std::string& id, const std::string& name, const std::string& body = "{}") { c.pages.log.clear(); c.sent.clear(); c.pages.Call(id, name, body); c.Step(4); };
    const auto asked = [&](const std::string& what) { const Message* m = c.Sent(MessageKind::ClientEvent, "scarlett-garage:order"); return m && Hex(m->data).find(Hex(B(what))) != std::string::npos; };
    const auto state = [&](mp::Writer& w) { w.Map(4).Text("cash").Int(5000).Text("bank").Int(15000).Text("most").Int(10).Text("cars").Array(0); };
    const auto told = [&](const std::string& key, const std::string& name) { c.link.log.clear(); c.pages.log.clear(); c.Event("scarlett-garage:tell", mp::Writer().Array(3).Text(key).Text(name).Int(1).Take()); c.Step(2); };

    // The garage alone: its page in the middle of the screen, or the chat.
    Check(run("scarlett-garage", garage), "bazaar: the garage starts without the phone");
    { mp::Writer w; w.Array(2).Text("shop"); state(w); c.Event("scarlett-garage:open", w.Take()); c.Step(2); }
    Check(c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"type\":\"open\"") && c.pages.Saw("\"view\":\"shop\"") && c.pages.Saw("\"cash\":5000") && c.pages.Saw("\"model\":\"sultan\"") && !c.pages.Saw("\"place\""), "garage: /garage shop opens the page on the screen, with the keyboard and the mouse");
    press("scarlett-garage", "opened");
    press("scarlett-garage", "order", R"({"order":"buy","about":"sultan"})");
    Check(asked("sultan"), "garage: what the page asks for goes to the server");
    told("bought", "Emperor Sultan");
    Check(c.pages.Saw("Emperor Sultan") && c.pages.Saw("\"good\":true") && !c.Said("chat "), "garage: the answer is in the page, and not in the chat too");
    { mp::Writer w; w.Array(1); state(w); c.Event("scarlett-garage:state", w.Take()); c.Step(2); }
    Check(c.pages.Saw("\"type\":\"state\""), "garage: how it is now");
    told("is_out", "Emperor Sultan");
    Check(!c.pages.hold.Any() && c.pages.Saw("\"type\":\"close\"") && c.Said("chat "), "garage: with the car outside the page goes, and the chat says it");
    { mp::Writer w; w.Array(2).Text("shop"); state(w); c.Event("scarlett-garage:open", w.Take()); c.Step(2); }
    c.sent.clear();
    for (int i = 0; i < 240; ++i) c.Step();
    Check(!c.pages.hold.Any() && asked("prices"), "garage: a page that nobody sees gives the keyboard back, and the list goes to the chat");

    {
        // The car that is outside is on the map, and the way to it when it is asked for.
        const auto before = c.link.play;
        int64_t made = 0;
        std::vector<std::string> map;
        c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
            if (name == "AddBlipForCoord") { ret[0] = uint64_t(++made); map.push_back("add"); return true; }
            for (const char* seen : {"RemoveBlip", "SetBlipCoords", "SetNewWaypointAtCoord", "SetWaypointOff"}) if (name == seen) { map.push_back(name); return true; }
            return before && before(name, in, ret);
        };
        const auto where = [&](bool there, double x) {
            map.clear();
            mp::Writer w;
            if (there) w.Array(4).Text("Emperor Sultan").Number(x).Number(20).Number(30); else w.Array(0);
            c.Event("scarlett-garage:where", w.Take());
            c.Step(3);
        };
        const auto did = [&](const char* what) { return std::count(map.begin(), map.end(), what); };
        where(true, 10);
        Check(did("add") == 1 && did("SetNewWaypointAtCoord") == 0, "garage: the car that is outside is on the map");
        where(true, 60);
        Check(did("add") == 0 && did("SetBlipCoords") == 1, "garage: and its mark goes with it");
        map.clear();
        c.Event("scarlett-garage:way", mp::Writer().Array(0).Take());
        c.Step(3);
        Check(did("SetNewWaypointAtCoord") == 1 && did("add") == 0, "garage: the way to it, with the same mark");
        where(false, 0);
        Check(did("RemoveBlip") == 1 && did("SetWaypointOff") == 1, "garage: stored, or with the player in it, there is none");
        map.clear();
        c.Event("scarlett-garage:way", mp::Writer().Array(0).Take());
        c.Step(3);
        Check(map.empty(), "garage: and no way to what is not there");
        c.link.play = before;
    }

    // The phone comes later, and the icon with it.
    c.pages.log.clear();
    Check(run("scarlett-phone", phone) && !c.pages.hold.Any(), "bazaar: the phone starts");
    {
        // M is the map of the game, and it pauses it. The config.lua of until 1.11 says it, and the owner keeps that file.
        const auto keyOf = [&](bool ready, const std::string& said) {
            c.link.phoneNow.ready = ready;
            std::vector<std::string> code = phone;
            code.insert(code.begin() + 1, said);
            if (!run("scarlett-phone", code)) return std::string("it does not start");
            type("keys");
            for (const std::string& line : c.link.log) if (const size_t at = line.find(": Open the phone"); at != std::string::npos) { const size_t from = line.rfind(' ', at - 1) + 1; return line.substr(from, at - from); }
            return std::string("no key at all");
        };
        const std::string old = "Config.key = 'M'";
        Check(keyOf(true, "") == "-" && keyOf(true, old) == "-", "phone: no key of its own with the one of the game, and not M: " + keyOf(true, old));
        Check(keyOf(false, "") == "F6" && keyOf(false, old) == "F6", "phone: F6 when that one cannot have the icons: " + keyOf(false, old));
        Check(keyOf(true, old + " Config.game.both = true") == "F6" && keyOf(true, "Config.key = 'K'") == "K", "phone: also with the two, and the owner chooses another");
        c.link.phoneNow.ready = false;
        Check(run("scarlett-phone", phone), "bazaar: the phone starts again");
        c.pages.log.clear();
    }
    type("phone");
    Check(c.pages.hold.resource == "scarlett-phone" && c.pages.hold.keyboard && c.pages.Saw("\"id\":\"garage\"") && !c.pages.Saw("shortcut-"), "phone: opens with the icon of the garage, and without those of what is not here");
    press("scarlett-phone", "touch", R"({"id":"nothing"})");
    Check(c.pages.hold.resource == "scarlett-phone", "phone: an icon that does not exist does nothing");
    press("scarlett-phone", "touch", R"({"id":"garage"})");
    Check(c.pages.hold.resource == "scarlett-garage" && c.pages.hold.keyboard && c.pages.Saw("\"inside\":true") && c.pages.Saw("\"place\":{") && c.pages.Saw("layer scarlett-garage 10") && asked("look"), "phone: the icon opens the garage inside of the phone");
    press("scarlett-garage", "opened");
    press("scarlett-garage", "close");
    Check(c.pages.hold.resource == "scarlett-phone" && c.pages.hold.keyboard && c.pages.Saw("\"inside\":false"), "phone: closing the garage brings back the icons");
    press("scarlett-phone", "touch", R"({"id":"garage"})");
    press("scarlett-garage", "opened");
    told("is_out", "Emperor Sultan");
    Check(!c.pages.hold.Any() && c.pages.Saw("\"shown\":false"), "phone: with the car outside, the phone goes too");
    type("phone");
    press("scarlett-phone", "touch", R"({"id":"garage"})");
    c.pages.released = true;
    c.Step(3);
    Check(!c.pages.hold.Any() && c.pages.Saw("\"shown\":false") && c.pages.Saw("\"type\":\"close\""), "phone: with the emergency key both go");
    for (int i = 0; i < 260; ++i) c.Step();  // after that key nobody takes the control for three seconds

    // The same icon in the phone of the game: it opens the page directly, and when it closes there is nothing left.
    Check(c.link.PhoneNames() == "Garage " && c.link.inPhone.icons[0].key == "scarlett-phone/garage", "phone: the garage is in the phone of the game too, without knowing it: " + c.link.PhoneNames());
    c.pages.log.clear(); c.sent.clear();
    c.link.taps = {"scarlett-phone/garage"};
    c.Step(4);
    Check(c.pages.hold.resource == "scarlett-garage" && c.pages.hold.keyboard && c.pages.Saw("\"inside\":true") && c.pages.Saw("\"place\":{") && asked("look"), "phone: touched there, the garage opens in its place");
    press("scarlett-garage", "opened");
    press("scarlett-garage", "close");
    Check(!c.pages.hold.Any() && c.pages.Saw("\"shown\":false"), "phone: and closing it goes back to the phone of the game");

    // The launcher can put the page in the screen of the phone of the game: it goes there, and not on a corner.
    Check(!c.pages.inPhone && c.Said("not in the phone of the game: its screen was not found"), "glass: without that screen it was on a corner, and the log says why");
    c.link.glass.clear();
    c.link.phoneNow.open = true;
    c.Step(2);
    c.pages.log.clear(); c.link.log.clear();
    c.link.taps = {"scarlett-phone/garage"};
    c.Step(4);
    Check(c.pages.inPhone && c.pages.Count("in the phone 4.0 4.0 34.0 60.4") == 1 && c.pages.Saw("\"glass\":true") && c.pages.Saw("\"round\":0") && c.pages.hold.resource == "scarlett-garage" && c.pages.hold.pointer, "glass: touched there, the page is in its screen, with its shape");
    Check(c.pages.Count("in the phone 4.0 4.0 34.0 60.4 walking") == 1 && c.pages.Saw("\"back\":\"R\"") && c.pages.Saw("\"pick\":\"ENTER\""), "walk: it is used while the player walks, and the page knows with which keys");
    press("scarlett-garage", "opened");
    press("scarlett-garage", "close");
    Check(!c.pages.hold.Any() && !c.pages.inPhone && c.pages.Saw("\"shown\":false"), "glass: closing it leaves the phone of the game as it was, in the hand");
    c.link.taps = {"scarlett-phone/garage"};
    c.Step(4);
    press("scarlett-garage", "opened");
    const bool in = c.pages.inPhone;
    c.pages.log.clear();
    c.link.phoneNow.open = false;
    c.Step(4);
    Check(in && !c.pages.inPhone && !c.pages.hold.Any() && c.pages.Saw("\"type\":\"close\"") && c.pages.Saw("\"shown\":false"), "glass: if the game puts its phone away, the page goes with it");
    c.link.phoneNow.open = true;
    c.Step(2);
    c.link.taps = {"scarlett-phone/garage"};
    c.Step(4);
    c.pages.released = true;
    c.Step(3);
    Check(!c.pages.inPhone && !c.pages.hold.Any(), "glass: and with the emergency key too");
    for (int i = 0; i < 260; ++i) c.Step();
    c.link.phoneNow.open = false;
    c.Step(3);
    Check(c.link.inPhone.icons[0].picture == 0xDA894B11C537CEA3ull, "glass: the garage has a drawing of its own in the phone of the game");
    type("phone");
    Check(!c.pages.inPhone && c.pages.hold.resource == "scarlett-phone", "glass: the key opens the one of the screen, on the screen");
    press("scarlett-phone", "close");

    // When the phone of the game has them, the key does not open another phone: it says where they are, once.
    c.link.phoneNow.ready = true;
    type("phone");
    Check(!c.pages.hold.Any() && c.Said("the phone of the game"), "phone: with the one of the game ready, the key opens no other");
    type("phone");
    Check(!c.pages.hold.Any() && !c.Said("the phone of the game"), "phone: and it is not said again");
    c.link.phoneNow.ready = false;

    // The icon of an order that is written in config.lua, and the application of somebody else.
    Check(c.Run("scarlett-races", "RegisterCommand('race', function() print('to the race') end)"), "bazaar: something for config.lua");
    type("phone");
    Check(c.pages.Saw("shortcut-1"), "phone: its icon comes with its resource");
    press("scarlett-phone", "touch", R"({"id":"shortcut-1"})");
    Check(!c.pages.hold.Any() && c.Said("to the race"), "phone: it writes the order, and the phone goes");
    Check(c.Run("other", "local p = exports['scarlett-phone'] print('added', p:AddApp({ id = 'garage', label = 'X', event = 'x' }), p:AddApp({ label = 'X' }), p:AddApp({ id = 'x', label = 'X', event = 'x' }))") && c.Said("added\tfalse\tfalse\ttrue"), "phone: nobody takes the icon of another");
    c.Step(2);
    Check(c.link.PhoneNames() == "Apps Garage ", "phone: with three icons and room for two, one opens the rest: " + c.link.PhoneNames());
    c.pages.log.clear();
    c.link.taps = {"scarlett-phone/scarlett-phone:more"};
    c.Step(4);
    Check(c.pages.hold.resource == "scarlett-phone" && c.pages.Saw("\"inside\":false") && c.pages.Saw("shortcut-1") && c.pages.inPhone, "phone: and there they are, in the same screen");
    press("scarlett-phone", "touch", R"({"id":"garage"})");
    press("scarlett-garage", "opened");
    Check(c.pages.inPhone && c.pages.hold.resource == "scarlett-garage", "phone: one of them opens there too");
    press("scarlett-garage", "close");
    Check(c.pages.inPhone && c.pages.hold.resource == "scarlett-phone", "phone: and closing it goes back to all of them");
    // An application that does not say that it knows the arrows has the cursor, and the one of all the icons goes on without it.
    Check(c.Run("draws", "exports['scarlett-phone']:AddApp({ id = 'draw', label = 'Draw', event = 'draws:open' }) AddEventHandler('draws:open', function(place) print('drawn', place.keys) end) RegisterCommand('drawn', function() exports['scarlett-phone']:Back() end)"), "walk: an application that does not know the arrows");
    c.pages.log.clear();
    press("scarlett-phone", "touch", R"({"id":"draw"})");
    Check(c.Said("drawn\tnil") && c.pages.inPhone && c.pages.Count("in the phone 4.0 4.0 34.0 60.4") == 1 && c.pages.Count("walking") == 0, "walk: it has the cursor");
    type("drawn");
    c.Step(2);
    Check(c.pages.Count("in the phone 4.0 4.0 34.0 60.4 walking") == 1, "walk: and when it ends the player walks again");
    c.Stop("draws");
    c.Until([&] { return !c.world.IsRunning("draws"); });
    press("scarlett-phone", "close");
    c.pages.log.clear();
    c.Convar("scarlett_phone_walk", "off");
    c.link.taps = {"scarlett-phone/scarlett-phone:more"};
    c.Step(4);
    Check(c.pages.inPhone && c.pages.Count("walking") == 0 && !c.pages.Saw("\"keys\""), "walk: 'setr scarlett_phone_walk off' goes back to the cursor");
    c.Convar("scarlett_phone_walk", "on");
    press("scarlett-phone", "close");

    // The whole phone is of the server: our icons are there as soon as it is out.
    c.link.phoneNow.open = false;
    c.Step(3);
    c.pages.log.clear();
    c.link.phoneNow.open = true;
    c.Step(8);
    Check(!c.pages.inPhone && !c.pages.hold.Any(), "whole: without asking for it, the phone comes out with the icons of the game");
    c.link.phoneNow.open = false;
    c.Step(3);
    c.Convar("scarlett_phone", "whole");
    int32_t inHand = 0;
    c.link.play = [&](const std::string& n, const Cells&, uint64_t* ret) { ret[0] = n == "GetMobilePhoneStateForPed" ? uint64_t(int64_t(inHand)) : 0; return true; };
    c.link.glass = "its screen was not found";
    c.pages.log.clear(); c.link.log.clear();
    c.link.phoneNow.open = true;
    c.Step(8);
    Check(!c.pages.inPhone && !c.pages.hold.Any(), "whole: in a call it is left as it is");
    inHand = 9;
    c.Step(8);
    Check(!c.pages.inPhone && !c.pages.hold.Any() && !c.Said("not in the phone of the game"), "whole: until its screen is there it waits, and does not open on a corner");
    c.link.glass.clear();
    c.Step(12);
    Check(c.pages.inPhone && c.pages.hold.resource == "scarlett-phone" && c.pages.Saw("\"inside\":false") && c.pages.Saw("in the phone 4.0 4.0 34.0 60.4 walking"), "whole: our icons are on it without touching anything");
    press("scarlett-phone", "touch", R"({"id":"garage"})");
    press("scarlett-garage", "opened");
    press("scarlett-garage", "close");
    Check(c.pages.inPhone && c.pages.hold.resource == "scarlett-phone", "whole: an application goes back to them");
    press("scarlett-phone", "close");
    c.Step(8);
    Check(!c.pages.inPhone && !c.pages.hold.Any(), "whole: and back from them are the ones of the game, until the next time");
    c.link.play = nullptr;
    c.Convar("scarlett_phone", "on");
    c.link.phoneNow.room = 3;
    c.link.phoneNow.open = true;
    c.Step(3);
    Check(c.link.PhoneNames() == "Apps Garage ", "phone: nothing changes while it is in the hand");
    c.link.phoneNow.open = false;
    c.Step(3);
    Check(c.link.PhoneNames() == "Garage Races X ", "phone: once it is away, all that fits is there: " + c.link.PhoneNames());
    c.link.log.clear();
    c.link.taps = {"scarlett-phone/shortcut-1"};
    c.Step(4);
    Check(!c.pages.hold.Any() && c.Said("to the race"), "phone: the order of config.lua works from there");
    c.Stop("scarlett-garage");
    c.Until([&] { return !c.world.IsRunning("scarlett-garage"); });
    type("phone");
    Check(c.pages.Saw("\"id\":\"x\"") && !c.pages.Saw("\"id\":\"garage\""), "phone: the icon goes with its resource");
    press("scarlett-phone", "close");
    c.Stop("other");
    c.Stop("scarlett-races");
    c.Until([&] { return !c.world.IsRunning("other") && !c.world.IsRunning("scarlett-races"); });
    c.Step(3);
    Check(c.link.PhoneNames() == "Apps ", "phone: with nobody to put one, there is an icon that says it: " + c.link.PhoneNames());
    type("phone");
    c.Stop("scarlett-phone");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett-phone"); }) && !c.pages.hold.Any(), "phone: stopping it gives the keyboard back");
    c.Step(2);
    Check(c.link.inPhone.icons.empty(), "phone: and the phone of the game is as it was");

    // What the guide for those who make resources tells them to write.
    const std::string guide = FileText((std::wstring(folder) + L"\\..\\docs\\RESOURCES.md").c_str());
    const size_t from = guide.find("-- my-gift/client.lua"), to = guide.find("```", from);
    Check(from != std::string::npos && run("my-gift", {guide.substr(from, to - from)}), "guide: its example starts");
    type("gift");
    Check(c.pages.hold.resource == "my-gift" && c.pages.hold.keyboard && c.pages.Saw("One gift each day"), "guide: the order opens its page");
    press("my-gift", "take");
    Check(c.Sent(MessageKind::ClientEvent, "my-gift:take") != nullptr, "guide: the button asks the server");
    c.Event("my-gift:say", mp::Writer().Array(1).Text("Here").Take());
    c.Step(2);
    Check(c.pages.Saw("Here"), "guide: the answer is in the page");
    press("my-gift", "close");
    Check(!c.pages.hold.Any(), "guide: and it closes");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "bazaar: no errors");
}

/// The applications of the bazaar that share a kit: the bank, the contacts and the messages, the group and the races. All of the
/// player but the drawing, with a server that is played here.
static void Applications() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   applications: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto files = [&](const wchar_t* id, std::initializer_list<const wchar_t*> names, const char* settings = "") {
        std::vector<std::string> all;
        for (const wchar_t* n : names) all.push_back(FileText((std::wstring(folder) + L"\\" + id + L"\\" + n).c_str()));
        all.insert(all.begin() + 1, settings);  // after config.lua, that is the first one
        return all;
    };
    const auto phone = files(L"scarlett-phone", {L"config.lua", L"texts.lua", L"client.lua"}, "Config.shortcuts = { { needs = 'scarlett-races', label = 'Races', icon = 'flag', command = 'race' }, { label = 'Rules', command = 'rules' } }");
    const auto kit = [&](const wchar_t* id, const char* settings = "") { return files(id, {L"config.lua", L"texts.lua", L"kit.lua", L"client.lua"}, settings); };

    Client c(L"applications");
    c.Join();
    c.link.phoneNow.ready = true;
    c.link.phoneNow.room = 14;
    c.link.glass.clear();
    const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n";
    const auto run = [&](const std::string& id, const std::vector<std::string>& code) {
        const size_t before = c.sent.size();
        c.Start(id, c.offer.Resource(id, code, page));
        return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
    };
    const auto stop = [&](const std::string& id) { c.Stop(id); return c.Until([&] { return !c.world.IsRunning(id); }); };
    const auto clear = [&] { c.link.log.clear(); c.pages.log.clear(); c.sent.clear(); };
    const auto press = [&](const std::string& id, const std::string& name, const std::string& body = "{}") { clear(); c.pages.Call(id, name, body); c.Step(4); };
    const auto asked = [&](const std::string& id, const std::string& what) { const Message* m = c.Sent(MessageKind::ClientEvent, id + ":page:order"); return m && Hex(m->data).find(Hex(B(what))) != std::string::npos; };
    const auto tap = [&](const std::string& icon) { c.link.phoneNow.open = true; c.Step(2); clear(); c.link.taps = {"scarlett-phone/" + icon}; c.Step(4); };
    const auto away = [&] { c.link.phoneNow.open = false; c.Step(4); };

    Check(run("scarlett-phone", phone) && run("scarlett-bank", kit(L"scarlett-bank")) && run("scarlett-contacts", kit(L"scarlett-contacts")) && run("scarlett-groups", kit(L"scarlett-groups")), "applications: the phone and three of them start");
    c.Step(3);
    Check(c.link.PhoneNames() == "Messages Contacts Bank Group Rules ", "applications: each one has its icon in the phone of the game, in their order: " + c.link.PhoneNames());
    Check(run("scarlett-races", files(L"scarlett-races", {L"config.lua", L"texts.lua", L"ways.lua", L"kit.lua", L"client.lua", L"hosts_client.lua"})) && (c.Step(3), c.link.PhoneNames() == "Messages Contacts Bank Group Races Rules "), "applications: the races bring theirs, and the one of config.lua goes: " + c.link.PhoneNames());

    // The ones of the game that do the same as ours, and the ones that spend the money of the story.
    using Ids = std::set<uint32_t>;
    const uint32_t kHouses = 0x67158214, kTaxi = 0xC703DB5F, kScooter = 0xBB08193C, kBuckMe = 0x0C727881, kContacts = 0xDAAF4950, kWhatUp = 0xDE4C1007;
    const Ids all{kHouses, kTaxi, kScooter, kBuckMe, kContacts, kWhatUp};
    Check(c.link.inPhone.hidden == all, "applications: six of the game are not there");
    Check(stop("scarlett-bank") && (c.Step(3), c.link.inPhone.hidden == Ids{kHouses, kTaxi, kScooter, kContacts, kWhatUp}), "applications: without our bank, the one of the game is there again");
    Check(c.Run("another", "local p = exports['scarlett-phone'] print('added', p:AddApp({ id = 'cash', label = 'Cash', event = 'x', replaces = { 'bank', 7, 'nothing' } }))") && run("scarlett-bank", kit(L"scarlett-bank")) && (c.Step(3), c.link.inPhone.hidden.count(7) == 1) &&
          c.Said("added\ttrue") && c.Said("another: 'nothing' is not an icon of the phone of the game"), "applications: any resource can take the place of one, by its name or its number");
    const bool one = stop("another") && (c.Step(3), c.link.inPhone.hidden == all);
    Check(one && stop("scarlett-bank") && (c.Step(3), c.link.inPhone.hidden.count(kBuckMe) == 0) && run("scarlett-bank", kit(L"scarlett-bank")) && (c.Step(3), c.link.inPhone.hidden == all), "applications: with two for the same one, it comes back when both are gone");
    c.Convar("scarlett_phone_game", "all");
    c.Step(3);
    const bool back = c.link.inPhone.hidden.empty() && c.link.PhoneNames().rfind("Messages Contacts ", 0) == 0;
    c.Convar("scarlett_phone_game", "");
    c.Step(3);
    Check(back && c.link.inPhone.hidden == all, "applications: the server brings them all back, and ours stay");
    // Sixteen fit. With its fourteen, two of ours. When six leave, eight, also before the game counts again.
    c.link.phoneNow.room = -1;
    c.Convar("scarlett_phone_game", "all");
    c.Step(3);
    const std::string few = c.link.PhoneNames();
    c.link.phoneNow.room = 2;
    c.link.phoneNow.open = true;
    c.Step(3);
    c.link.phoneNow.open = false;
    c.Step(3);
    c.Convar("scarlett_phone_game", "");
    c.Step(3);
    Check(few == "Apps Messages " && c.link.PhoneNames().rfind("Apps", 0) != 0 && c.link.inPhone.icons.size() == 6, "applications: the room that they leave is for ours: " + few + "/ " + c.link.PhoneNames());
    // One of the game that comes back with the phone in the hand takes its place the next time, and the room was counted without it.
    c.link.phoneNow.room = 8;
    c.link.phoneNow.open = true;
    c.Step(3);
    const bool left = stop("scarlett-bank") && c.Run("more", "for i = 1, 3 do exports['scarlett-phone']:AddApp({ id = 'more' .. i, label = 'More' .. i, event = 'x' }) end");
    c.link.phoneNow.open = false;
    c.Step(3);
    Check(left && c.link.inPhone.icons.size() == 7 && c.link.PhoneNames().rfind("Apps ", 0) == 0, "applications: and what comes back has its place too: " + c.link.PhoneNames());
    Check(stop("more") && run("scarlett-bank", kit(L"scarlett-bank")), "applications: as before");
    c.link.phoneNow.room = 14;
    c.link.phoneNow.open = true;
    c.Step(3);
    c.link.phoneNow.open = false;
    c.Step(3);

    struct App { const char *resource, *id, *name; };
    for (const App& a : {App{"scarlett-bank", "bank", "Bank"}, {"scarlett-contacts", "messages", "Messages"}, {"scarlett-contacts", "contacts", "Contacts"}, {"scarlett-groups", "group", "Group"}, {"scarlett-races", "races", "Races"}}) {
        const std::string r = a.resource, n = a.name;
        tap(a.id);
        Check(c.pages.inPhone && c.pages.hold.resource == r && c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"type\":\"open\"") && c.pages.Saw("\"app\":\"" + std::string(a.id) + "\"") && c.pages.Saw("\"place\":{") && asked(r, "look"), n + ": touched, its page is in the screen of the phone and asks the server how everything is");
        press(r, "opened");
        c.pages.log.clear();
        c.Event(r + ":page:state", mp::Writer().Array(1).Map(1).Text("one").Int(1).Take());
        c.Step(2);
        Check(c.pages.Saw("\"type\":\"state\"") && c.pages.Saw("\"state\":{\"one\":1}"), n + ": what the server says is drawn");
        press(r, "order", R"({"order":"try","about":{"to":"5550177","amount":250},"mark":"mark-1"})");
        Check(asked(r, "try") && asked(r, "5550177") && asked(r, "mark-1"), n + ": what is touched goes to the server, with its mark");
        for (int i = 0; i < 260; ++i) c.Step();
        Check(c.pages.hold.resource == r, n + ": a page that came stays");
        press(r, "close");
        Check(!c.pages.hold.Any() && !c.pages.inPhone && c.pages.Saw("\"type\":\"close\""), n + ": closing it leaves the phone of the game in the hand");
        tap(a.id);
        press(r, "opened");
        clear();
        away();
        Check(!c.pages.hold.Any() && !c.pages.inPhone && c.pages.Saw("\"type\":\"close\""), n + ": and if the game puts it away, the page goes too");
    }

    // What happened: in the page if it is there, in the chat if not. The money, as each language writes it.
    const auto tell = [&](const std::string& r, const char* key, bool good, int64_t money, const char* who) { clear(); c.Event(r + ":page:tell", mp::Writer().Array(4).Text(key).Bool(good).Map(1).Text("money").Int(money).Text(who).Take()); c.Step(2); };
    tap("bank");
    press("scarlett-bank", "opened");
    tell("scarlett-bank", "sent", true, 1234567, "Ana %1 <b>");
    Check(c.pages.Saw("You sent $1,234,567 to Ana %1 <b>") && c.pages.Saw("\"good\":true") && !c.Said("chat "), "bank: the answer is in the page: " + (c.pages.log.empty() ? std::string() : c.pages.log.back()));
    press("scarlett-bank", "close");
    away();
    tell("scarlett-bank", "got", true, 250, "Bea");
    Check(c.Said("chat Bank: Bea sent you $250") && !c.pages.Saw("notice"), "bank: without the page, in the chat");
    Check(stop("scarlett-bank") && run("scarlett-bank", kit(L"scarlett-bank", "Config.language = 'es'")), "bank: in Spanish");
    tell("scarlett-bank", "got", true, 1250, "Bea");
    Check(c.Said("chat Banco: Bea te ha enviado 1.250 $"), "bank: the money is written as in Spanish");

    // The cash machines are pieces of the map. The same page, in the middle of the screen and with the phone away.
    const uint64_t machine = abi::ModelFromText("prop_am_atm_conv_01a");
    Check(machine == 0xB04DC47D9F146A23ull && run("where", {"RegisterCommand('atm', function() print('near', ScarlettFindMapModel({ 'prop_nothing', 'prop_am_atm_conv_01a' }, 2.0), ScarlettFindMapModel('prop_am_atm_conv_01a', 60)) end)"}), "bank: the model of a cash machine");
    const auto sign = [&] { return std::any_of(c.link.shapes.begin(), c.link.shapes.end(), [](const Shape& s) { return s.text.find("Cajero") != std::string::npos; }); };
    c.link.stands[machine] = 8;
    clear();
    c.Step(130);
    Check(c.Sent(MessageKind::ClientEvent, "scarlett-bank:found") != nullptr, "bank: one is not far: the server turns off what the game does in it");
    clear();
    c.Step(130);
    Check(c.Sent(MessageKind::ClientEvent, "scarlett-bank:found") == nullptr && !sign(), "bank: once, and there is no sign from there");
    c.link.stands[machine] = 1;
    c.world.OfferCommand("/atm");
    c.Step(40);
    Check(c.Said("near\tprop_am_atm_conv_01a\tnil") && sign(), "bank: in front of it, its sign says which key");
    clear();
    c.pages.down.insert('E');
    c.Step(4);
    c.pages.down.erase('E');
    c.Step(3);
    Check(c.Sent(MessageKind::ClientEvent, "scarlett-bank:machine") != nullptr, "bank: the key asks the server");
    c.Event("scarlett-bank:machine", mp::Writer().Array(0).Take());
    c.Step(3);
    press("scarlett-bank", "opened");
    Check(c.pages.hold.resource == "scarlett-bank" && c.pages.hold.pointer && !c.pages.inPhone, "bank: the page of the machine is not in the phone");
    press("scarlett-bank", "order", R"({"order":"withdraw","about":{"amount":250},"mark":"mark-9"})");
    Check(asked("scarlett-bank", "withdraw"), "bank: and it asks the server for the money");
    press("scarlett-bank", "close");
    c.Step(40);
    Check(!c.pages.hold.Any() && c.Sent(MessageKind::ClientEvent, "scarlett-bank:left") != nullptr, "bank: it closes, and the server knows");
    c.link.stands.clear();
    c.Step(20);

    // From one to another, with whom it is about.
    tap("contacts");
    press("scarlett-contacts", "opened");
    press("scarlett-contacts", "go", R"({"app":"bank","about":{"to":"5550177","name":"Ana"}})");
    c.Step(2);
    Check(c.pages.hold.resource == "scarlett-bank" && c.pages.inPhone && c.pages.Saw("\"to\":\"5550177\"") && asked("scarlett-bank", "look"), "contacts: paying somebody opens the bank with them");
    Check(asked("scarlett-contacts", "closed"), "contacts: and the server knows that nobody looks at the messages");
    press("scarlett-bank", "opened");
    press("scarlett-bank", "go", R"({"app":"nothing"})");
    Check(c.pages.hold.resource == "scarlett-bank" && c.pages.Saw("false"), "bank: an application that is not there changes nothing");
    c.pages.released = true;
    c.Step(3);
    Check(!c.pages.hold.Any() && !c.pages.inPhone && c.pages.Saw("\"type\":\"close\""), "bank: the key of emergency closes it");
    for (int i = 0; i < 260; ++i) c.Step();
    away();

    // The messages that nobody read, in the icon.
    c.Event("scarlett-contacts:count", mp::Writer().Array(1).Int(3).Take());
    c.Step(2);
    Check(c.link.PhoneNames().find("Messages* ") != std::string::npos, "messages: their icon has a mark: " + c.link.PhoneNames());
    clear();
    c.Event("scarlett-contacts:arrived", mp::Writer().Array(4).Nil().Text("5550177").Nil().Text("Are you there?").Take());
    c.Step(2);
    Check(c.Said("chat Messages: 555-0177: Are you there?"), "messages: and the chat says it, with the number of who is not a contact");
    Check(stop("scarlett-phone") && run("scarlett-phone", phone) && (c.Step(3), c.link.PhoneNames().find("Messages* ") != std::string::npos), "messages: the phone that starts again gets its icons and their marks back: " + c.link.PhoneNames());
    c.Event("scarlett-contacts:count", mp::Writer().Array(1).Int(0).Take());
    c.Step(2);
    Check(c.link.PhoneNames().find('*') == std::string::npos, "messages: read, the mark goes");

    // A page that nobody can draw gives the keyboard back.
    tap("bank");
    for (int i = 0; i < 240; ++i) c.Step();
    Check(!c.pages.hold.Any() && !c.pages.inPhone, "bank: a page that does not come lets go of everything");
    away();

    // The group and the races without a page, as the owner may want them.
    Check(stop("scarlett-groups") && stop("scarlett-races") && run("scarlett-groups", kit(L"scarlett-groups", "Config.phone = false")) && run("scarlett-races", kit(L"scarlett-races", "Config.phone = false"))
          && (c.Step(3), c.link.PhoneNames().find("Group") == std::string::npos), "group: with Config.phone = false there is no icon: " + c.link.PhoneNames());
    clear();
    c.Event("scarlett-groups:tell", mp::Writer().Array(2).Text("invitation").Text("Ana").Take());
    c.Step(2);
    Check(c.Said("chat "), "group: and everything is said in the chat, as before");
    for (const char* r : {"scarlett-bank", "scarlett-contacts", "scarlett-groups", "scarlett-races", "scarlett-phone"}) stop(r);
    c.Step(3);
    Check(c.link.inPhone.icons.empty(), "applications: when they stop, the phone of the game is as it was");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "applications: no errors");
}

/// A race in the game of one of the racers: the place of the start, the ghosts, and back to the last point. By road, in the air and to the mark of the map.
static void Races() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   races: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto code = [&](const char* settings) {
        std::vector<std::string> all;
        for (const wchar_t* n : {L"config.lua", L"texts.lua", L"ways.lua", L"kit.lua", L"client.lua", L"hosts_client.lua"}) all.push_back(FileText((std::wstring(folder) + L"\\scarlett-races\\" + n).c_str()));
        all.insert(all.begin() + 1, settings);
        return all;
    };
    Client c(L"races");
    c.Join();
    c.Player(4, "rival", "Ana");
    const NativeHandle theirs{9, 1};
    float mine[3]{}, other[3]{2, 0, 0};
    std::string kind = "Car";
    bool way = false;
    std::vector<std::string> did;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        const auto f = [&](int i) { float v; const uint32_t bits = uint32_t(in.at[i]); std::memcpy(&v, &bits, 4); return std::to_string(int(std::lround(v * 100))); };
        ret[0] = 0;
        if (n == "DoesEntityExist") ret[0] = in.at[0] != 0;
        else if (n == "GetVehiclePedIsIn") { const NativeHandle& h = in.at[0] == c.link.me.lo ? c.link.car : theirs; ret[0] = h.lo; ret[1] = h.hi; }
        else if (n == "GetEntityCoords") std::memcpy(ret, in.at[0] == theirs.lo || in.at[0] == c.link.other.lo ? other : mine, 12);
        else if (n == "SetEntityNoCollisionEntity") did.push_back(std::to_string(in.at[0]) + (in.at[in.count - 1] & 1 ? " hits " : " through ") + std::to_string(in.at[in.count - 1 > 2 ? 2 : 1]));
        else if (n == "FreezeEntityPosition") did.push_back(std::string(in.at[in.count - 1] & 1 ? "held " : "free ") + std::to_string(in.at[0]));
        else if (n == "SetEntityHeading") did.push_back("looks " + f(in.count - 1));
        else if (n == "SetVehicleFixed") did.push_back("fixed");
        else if (n == "SetVehicleOnGroundProperly") did.push_back("on the ground");
        else if (n == "SetVehicleForwardSpeed") did.push_back("flies");
        else if (n == "IsEntityAVehicle" || n == "IsEntityInAir" || n == "IsModelInCdimage" || n == "GetScreenCoordFromWorldCoord") ret[0] = 1;
        else if (n == "GetEntityModel") ret[0] = 0x1234567890ull;
        else if (n.rfind("IsThisModelA", 0) == 0) ret[0] = n == "IsThisModelA" + kind;
        else if (n == "IsWaypointActive") ret[0] = way;
        else if (n == "GetWaypointCoords") { const float to[3]{700, -300, 0}; std::memcpy(ret, to, 12); }
        else return n.rfind("Set", 0) == 0 || n.rfind("Get", 0) == 0;
        return true;
    };
    const auto joined = [&] { std::string all; for (const std::string& d : did) if (all.find(d + ";") == std::string::npos) all += d + "; "; did.clear(); return all; };
    const auto start = [&](const char* settings) {
        const size_t before = c.sent.size();
        c.Start("scarlett-races", c.offer.Resource("scarlett-races", code(settings)));
        return c.Until([&] { return c.sent.size() > before && c.Reported("scarlett-races") >= 0; }) && c.Reported("scarlett-races") == 0;
    };
    const auto stop = [&] { c.Stop("scarlett-races"); return c.Until([&] { return !c.world.IsRunning("scarlett-races"); }); };
    const auto track = [&] {
        mp::Writer w;
        w.Array(3).Array(2).Array(3).Int(100).Int(0).Int(0).Array(3).Int(200).Int(0).Int(0);
        c.Event("scarlett-races:track", w.Int(1).Int(1).Take());
        c.Step(2);
    };
    const auto grid = [&](bool place) {
        mp::Writer w;
        w.Array(2);
        if (place) w.Array(4).Int(9).Int(0).Int(0).Int(270); else w.Nil();
        c.Event("scarlett-races:grid", w.Array(2).Int(3).Int(4).Take());
        c.Step(20);
    };
    const auto tell = [&](const char* key) { c.Event("scarlett-races:tell", mp::Writer().Array(1).Text(key).Take()); c.Step(2); };
    const auto passes = [&] { c.Step(20); return joined().find("3 through 9") != std::string::npos; };

    Check(start("Config.phone = false"), "races: it starts");
    track();
    Check(c.link.points.size() == 1 && c.link.points[0].second && c.link.points[0].first.x == 100, "races: the start is seen in the street while they wait");
    grid(true);
    std::string said = joined();
    Check(said.find("looks 471") != std::string::npos && said.find("held 3") != std::string::npos && said.find("3 through 9") != std::string::npos && said.find("9 through 3") != std::string::npos,
          "races: my car is in its place, still, and the others pass through it in both ways: " + said);
    tell("go");
    Check(joined().find("free 3") != std::string::npos && passes(), "races: it is free at the start, and they are ghosts until the end");
    c.Event("scarlett-races:back", mp::Writer().Array(2).Array(4).Int(100).Int(0).Int(0).Int(90).Int(77).Take());
    c.Step(3);
    said = joined();
    Check(said.find("fixed") != std::string::npos && said.find("looks 157") != std::string::npos && said.find("on the ground") != std::string::npos && said.find("flies") == std::string::npos, "races: back to the last point, with the car as new: " + said);
    c.Event("scarlett-races:back", mp::Writer().Array(2).Array(4).Int(100).Int(0).Int(0).Int(90).Int(5).Take());
    c.Step(3);
    Check(joined().find("fixed") == std::string::npos && c.Said("Your vehicle is gone"), "races: and if the car is not there any more, it says it");

    // Two that are one inside of the other when it ends would jump if they were solid at once.
    c.Event("scarlett-races:end", mp::Writer().Array(0).Take());
    c.Step(20);
    const bool waits = joined().find("hits") == std::string::npos;
    other[0] = 30;
    c.Step(20);
    said = joined();
    Check(waits && said.find("3 hits 9") != std::string::npos && said.find("9 hits 3") != std::string::npos, "races: at the end they are solid again, when they are apart: " + said);

    track();
    grid(true);
    joined();
    c.Step(900);
    Check(joined().find("free 3") != std::string::npos, "races: without the word of the server, nobody is left without being able to drive");
    Check(stop() && joined().find("3 hits 9") != std::string::npos, "races: when it stops, nothing is left as a ghost");

    Check(start("Config.phone = false Config.ghosts = 2"), "races: ghosts for two seconds");
    track();
    grid(false);
    said = joined();
    Check(said.find("looks") == std::string::npos && said.find("held 3") != std::string::npos && said.find("3 through 9") != std::string::npos, "races: a track from before, each one from where they are: " + said);
    tell("go");
    const bool first = passes();
    c.Step(120);
    joined();
    Check(first && !passes(), "races: and then they hit each other");
    Check(stop() && start("Config.phone = false Config.ghosts = false"), "races: without ghosts");
    track();
    grid(true);
    tell("go");
    Check(!passes(), "races: nobody is one");
    stop();
    const auto event = [&](const char* name) { return c.Sent(MessageKind::ClientEvent, name); };
    Check(event("scarlett-races:riding") == nullptr, "races: by road nothing has to be said");

    // In the air nobody is stopped, the start is passed flying, and a point has its height.
    kind = "Plane";
    Check(start("Config.phone = false") && c.Until([&] { return event("scarlett-races:riding") != nullptr; }), "races: the server is told that it is a plane");
    mp::Writer sky;
    sky.Array(4).Array(2).Array(3).Int(0).Int(0).Int(300).Array(3).Int(300).Int(0).Int(300).Int(1).Int(2).Map(2).Text("kind").Text("air").Text("gate").Bool(true);
    c.Event("scarlett-races:track", sky.Take());
    c.Step(20);
    const auto dots = [&] { return std::count_if(c.link.shapes.begin(), c.link.shapes.end(), [](const Shape& s) { return s.kind == Shape::Box && s.part; }); };
    Check(c.link.points.size() == 1 && c.link.points[0].first.z == 300 && dots() == 28, "races: the start is in the air, with a ring around it: " + std::to_string(dots()));
    joined();
    grid(false);
    Check(joined().find("held") == std::string::npos, "races: nobody is stopped in the air");
    c.sent.clear();
    mine[2] = 240;
    tell("go");
    c.Step(4);
    const bool under = event("scarlett-races:passed") == nullptr;
    mine[2] = 340;
    c.Step(4);
    Check(under && event("scarlett-races:passed") != nullptr, "races: under it is not through it");
    c.Event("scarlett-races:state", mp::Writer().Array(3).Int(1).Int(1).Int(2).Take());
    c.Step(3);
    Check(c.link.points.size() == 1 && c.link.points[0].first.x == 300 && c.link.points[0].second, "races: after the start comes the next point, that here is the end");
    joined();
    c.Event("scarlett-races:back", mp::Writer().Array(2).Array(4).Int(0).Int(0).Int(300).Int(270).Int(77).Take());
    c.Step(3);
    said = joined();
    Check(said.find("flies") != std::string::npos && said.find("on the ground") == std::string::npos, "races: back in the air it is already flying: " + said);
    c.Event("scarlett-races:end", mp::Writer().Array(0).Take());
    c.Step(2);
    Check(c.link.points.empty(), "races: and at the end nothing is left in the sky");

    // To the mark of the map.
    c.Event("scarlett-races:where", mp::Writer().Array(0).Take());
    c.Step(2);
    const Message* there = event("scarlett-races:there");
    const bool none = there != nullptr && there->data == mp::Writer().Array(0).Take();
    way = true;
    c.Event("scarlett-races:where", mp::Writer().Array(0).Take());
    c.Step(2);
    there = event("scarlett-races:there");
    Check(none && there != nullptr && there->data.size() > 10, "races: the server is told where my mark is, or that there is none");
    kind = "Car";
    mine[2] = 0;
    mp::Writer dash;
    dash.Array(4).Array(1).Array(3).Int(40).Int(0).Int(0).Int(1).Int(1).Map(2).Text("kind").Text("road").Text("sprint").Bool(true);
    c.Event("scarlett-races:track", dash.Take());
    grid(false);
    Check(joined().find("held 3") != std::string::npos, "races: in a sprint they wait where they are");
    c.sent.clear();
    tell("go");
    c.Step(60);
    Check(event("scarlett-races:passed") == nullptr && !c.Said("without the picture"), "races: who arrives is only for the server to say");
    c.Event("scarlett-races:end", mp::Writer().Array(0).Take());

    // Who stands at the start of a track.
    c.sent.clear();
    c.Event("scarlett-races:hosts", mp::Writer().Array(1).Array(1).Map(4).Text("name").Text("port").Text("x").Int(50).Text("y").Int(0).Text("z").Int(0).Take());
    const auto key = [&] { c.Step(70); c.pages.down.insert('E'); c.Step(4); c.pages.down.erase('E'); c.Step(4); };
    key();
    const bool quiet = event("scarlett-races:talk") == nullptr;
    mine[0] = 46;
    key();
    Check(quiet && event("scarlett-races:talk") != nullptr, "races: near who stands there, the key speaks to them");
    stop();
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "races: no errors");
}

/// What the owner puts on the map, as a player sees it: the circles, the hands down in a safe zone, and where the event is.
static void Zones() {
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   zones: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::string lib = FileText((std::wstring(base) + L"\\scarlett\\lib.lua").c_str()), shared = FileText((std::wstring(base) + L"\\scarlett\\zones_client.lua").c_str());
    const auto of = [&](const wchar_t* id, const wchar_t* file) { return FileText((std::wstring(bazaar) + L"\\" + id + L"\\" + file).c_str()); };
    Client c(L"zones");
    c.Join();
    std::vector<std::string> did;
    int disabled = 0;
    int64_t last = 0;
    c.link.play = [&](const std::string& n, const Cells&, uint64_t* ret) {
        ret[0] = 0;
        if (n == "BlipAddForRadius" || n == "BlipAddForCoords") { ret[0] = uint64_t(50 + ++last); did.push_back(n.find("Radius") != std::string::npos ? "circle" : "mark"); }
        else if (n == "RemoveBlip") did.push_back("removed");
        else if (n == "DisableControlAction") ++disabled;
        return true;
    };
    const auto joined = [&] { std::string all; for (const std::string& d : did) all += d + " "; did.clear(); return all; };
    const auto run = [&](const std::string& id, const std::vector<std::string>& code) {
        const size_t before = c.sent.size();
        c.Start(id, c.offer.Resource(id, code));
        return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
    };
    const auto zone = [](const char* label) { return mp::Writer().Array(1).Array(1).Map(6).Text("label").Text(label).Text("colour").Int(2).Text("x").Int(10).Text("y").Int(20).Text("z").Int(3).Text("reach").Int(50).Take(); };

    Check(run("scarlett-safezones", {lib, of(L"scarlett-safezones", L"config.lua"), shared, of(L"scarlett-safezones", L"client.lua")}) && c.Sent(MessageKind::ClientEvent, "scarlett-safezones:here") && c.Sent(MessageKind::ClientEvent, "scarlett-safezones:zones:safezone:here"),
          "zones: the safe ones start, and ask where they are");
    c.Event("scarlett-safezones:zones:safezone", zone("Safe zone: port"));
    c.Step(2);
    std::string said = joined();
    Check(said == "circle mark " && std::any_of(c.link.markNames.begin(), c.link.markNames.end(), [](const auto& m) { return m.second == "Safe zone: port"; }), "zones: a circle, and its name in the middle: " + said);
    c.Step(30);
    const int before = disabled;
    c.Event("scarlett-safezones:inside", mp::Writer().Array(1).Bool(true).Take());
    c.Step(40);
    const int inside = disabled;
    c.Event("scarlett-safezones:inside", mp::Writer().Array(1).Bool(false).Take());
    c.Step(5);
    const int after = disabled;
    c.Step(40);
    Check(before == 0 && inside > 50 && disabled == after, "zones: the hands are down only inside: " + std::to_string(inside));
    c.Event("scarlett-safezones:zones:safezone", mp::Writer().Array(1).Array(0).Take());
    c.Step(2);
    Check(joined() == "removed removed ", "zones: without any, the map is clean");

    Check(run("scarlett-territories", {lib, of(L"scarlett-territories", L"config.lua"), shared, of(L"scarlett-territories", L"client.lua")}), "zones: the territories start");
    c.Event("scarlett-territories:zones:territory", zone("port: nobody's"));
    c.Event("scarlett-territories:progress", mp::Writer().Array(2).Number(0.5).Text("Tide").Take());
    c.Event("scarlett-territories:progress", mp::Writer().Array(1).Nil().Take());
    c.Step(3);
    Check(joined() == "circle mark ", "zones: and are on the map");

    Check(run("scarlett-events", {lib, of(L"scarlett-events", L"config.lua"), of(L"scarlett-events", L"client.lua")}), "zones: the events start");
    c.Event("scarlett-events:mark", mp::Writer().Array(1).Map(5).Text("label").Text("Meeting: port").Text("x").Int(10).Text("y").Int(20).Text("z").Int(3).Text("reach").Int(40).Take());
    c.Step(2);
    const std::string there = joined();
    c.Event("scarlett-events:mark", mp::Writer().Array(1).Nil().Take());
    c.Step(2);
    Check(there == "circle mark " && joined() == "removed removed ", "zones: where the event is, and nothing when it ends");
    for (const char* r : {"scarlett-events", "scarlett-territories", "scarlett-safezones"}) c.Stop(r);
    c.Until([&] { return !c.world.IsRunning("scarlett-events") && !c.world.IsRunning("scarlett-territories") && !c.world.IsRunning("scarlett-safezones"); });
    Check(joined() == "removed removed " && std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "zones: when they stop, the map is as it was, and no errors");
}

/// The icons of the resources in the phone of the game.
static void GamePhone() {
    Client c(L"gamephone");
    c.Join();
    c.link.phoneNow.ready = true;
    c.link.phoneNow.text = "away";
    c.link.phoneNow.game = {{0xAABBCCDDu, "Contactos", 0x8877665544332211ull}, {7, "Mapa", 9}};
    Check(c.Run("one", R"(
        AddEventHandler('one:touched', function(id) print('touched', id) end)
        AddEventHandler('scarlett:gamePhone', function(out) print('phone', out) end)
        print('add', ScarlettPhoneAdd('bank', 'Banco', 'one:touched'), ScarlettPhoneAdd('shop', 'Tienda', 'one:touched', 0xABCDEF0123456789, true))
        print('state', ScarlettPhoneState())
        for _, i in ipairs(ScarlettPhoneIcons()) do print('icon', i.id == 0xAABBCCDD, i.name, i.picture == 0x8877665544332211) end
        for _, bad in ipairs({ { '', 'x', 'e' }, { 'x', '', 'e' }, { 'x', 'a~b', 'e' }, { 'x', ('n'):rep(41), 'e' }, { 'x', 'x', '' }, { 'x', 'x\ny', 'e' } }) do print('bad', (pcall(ScarlettPhoneAdd, table.unpack(bad)))) end
        RegisterNetEvent('go', function(code) load(code)() end)
    )"), "game phone: a resource begins " + c.Why("one"));
    const auto go = [&](const std::string& code) { c.link.log.clear(); c.Event("go", mp::Writer().Array(1).Text(code).Take()); c.Step(3); };
    c.Step(2);
    Check(c.Said("add\ttrue\ttrue") && c.link.PhoneNames() == "Banco Tienda* " && c.link.inPhone.icons[0].key == "one/bank" && c.link.inPhone.icons[0].picture == 0 && c.link.inPhone.icons[1].picture == 0xABCDEF0123456789ull, "game phone: its icons get to the game: " + c.link.PhoneNames());
    Check(c.Said("state\ttrue\tfalse\tnil\taway") && c.Said("icon\ttrue\tContactos\ttrue") && c.Said("icon\tfalse\tMapa\tfalse"), "game phone: how it is, and the icons that it has");
    Check(std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("bad\tfalse") != std::string::npos; }) == 6, "game phone: a name that the game would read as an order is refused, and so is an empty one");

    const int told = c.link.phoneTold;
    c.Step(20);
    Check(c.link.phoneTold == told, "game phone: it is only told when something changes");
    c.link.log.clear();
    c.link.taps = {"one/shop", "one/nothing", "other/shop"};
    c.link.phoneNow.open = true;
    c.link.phoneNow.room = 2;
    c.Step(3);
    Check(c.Said("touched\tshop") && !c.Said("touched\tnothing") && c.Said("phone\ttrue"), "game phone: the touch gets to its resource, and that it is out");
    c.link.phoneNow.open = false;
    c.Step(2);
    Check(c.Said("phone\tfalse"), "game phone: and that it is away");

    go("print('dot', ScarlettPhoneDot('bank', true), ScarlettPhoneDot('none', true)) ScarlettPhoneHide(0xAABBCCDD, true) ScarlettPhoneLock(7, true)");
    Check(c.Said("dot\ttrue\tfalse") && c.link.PhoneNames() == "Banco* Tienda* " && c.link.inPhone.hidden == std::set<uint32_t>{0xAABBCCDDu} && c.link.inPhone.locked == std::set<uint32_t>{7}, "game phone: a dot, one of the game that goes away and one that is locked");
    Check(c.Run("two", "print('two', ScarlettPhoneAdd('bank', 'Otro', 'two:touched')) ScarlettPhoneHide(7, true)") && c.Until([&] { return c.link.PhoneNames() == "Banco* Otro Tienda* "; }) && c.link.inPhone.hidden.size() == 2, "game phone: the first icon of each resource goes before the second of any: " + c.link.PhoneNames());
    go("ScarlettPhoneAdd('bank', 'Caja', 'one:touched') print('gone', ScarlettPhoneRemove('shop'), ScarlettPhoneRemove('shop')) ScarlettPhoneHide(0xAABBCCDD, false)");
    Check(c.Said("gone\ttrue\tfalse") && c.link.PhoneNames() == "Caja Otro " && c.link.inPhone.hidden == std::set<uint32_t>{7}, "game phone: the same id changes it, and one that leaves, leaves");
    go("for i = 1, 40 do ScarlettPhoneAdd('x' .. i, 'X', 'x') end print('full', ScarlettPhoneAdd('y', 'Y', 'y'))");
    Check(c.Said("full\tfalse\tthere are already 32") && c.link.inPhone.icons.size() == phone::kMostApps, "game phone: there is an end");

    // A page in its screen.

    c.link.phoneNow.open = true;
    c.Step(2);
    go("print('glass', ScarlettPhoneGlass(4, 4, 34, 60))");
    Check(c.Said("glass\tfalse\tthe resource has no page") && !c.pages.inPhone, "glass: a resource without a page has nothing to put there");
    c.Start("paged", c.offer.Resource("paged", {"RegisterNetEvent('do', function(code) load(code)() end)"}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
    c.Until([&] { return c.world.IsRunning("paged"); });
    const auto page = [&](const std::string& code) { c.link.log.clear(); c.Event("do", mp::Writer().Array(1).Text(code).Take()); c.Step(3); };
    page("print('glass', ScarlettPhoneGlass(4, 4, 34, 60))");
    Check(c.Said("glass\tfalse\tits screen was not found") && !c.pages.inPhone, "glass: the game says why not");
    c.link.glass.clear();
    c.pages.inWindow = "in a window";
    page("print('glass', ScarlettPhoneGlass(4, 4, 34, 60))");
    Check(c.Said("glass\tfalse\tin a window"), "glass: and so do the pages");
    c.pages.inWindow.clear();
    page("print('bad', pcall(ScarlettPhoneGlass, 4, 50, 34, 60), pcall(ScarlettPhoneGlass, 4, 4, 0/0, 60)) print('few', (pcall(ScarlettPhoneGlass, 4, 4)))");
    Check(!c.pages.inPhone && c.Said("bad\tfalse") && c.Said("few\tfalse"), "glass: a place that is not in the window is refused");
    page("print('glass', ScarlettPhoneGlass(4, 4, 34, 60))");
    Check(c.Said("glass\ttrue\tnil") && c.pages.inPhone && c.pages.Saw("in the phone 4.0 4.0 34.0 60.0") && !c.pages.Saw("walking"), "glass: and then it is in it");
    page("ScarlettPhoneGlass(4, 4, 34, 60, true) print('keys', ScarlettPhoneKeys())");
    Check(c.pages.Saw("34.0 60.0 walking") && c.Said("keys\tR\tENTER"), "glass: with the keys of the phone, so that the player can walk, and it is known which ones they are");
    page("print('out', ScarlettPhoneGlass())");
    Check(c.Said("out\ttrue") && !c.pages.inPhone, "glass: without a place it ends");
    page("ScarlettPhoneGlass(4, 4, 34, 60)");
    c.link.phoneNow.open = false;
    c.Step(2);
    Check(!c.pages.inPhone, "glass: it ends by itself when the phone goes away");
    c.link.phoneNow.open = true;
    c.Step(2);
    page("ScarlettPhoneGlass(4, 4, 34, 60)");
    const bool was = c.pages.inPhone;
    c.Convar("scarlett_phone", "icons");
    c.Step(2);
    Check(was && !c.pages.inPhone && !c.link.inPhone.inside && !c.link.inPhone.off && c.link.inPhone.icons.size() == phone::kMostApps, "glass: with scarlett_phone icons there are icons, and no pages in it");
    page("print('glass', ScarlettPhoneGlass(4, 4, 34, 60))");
    Check(c.Said("glass\tfalse\tthe server turned it off") && !c.pages.inPhone, "glass: and whoever asks knows it");
    c.Convar("scarlett_phone", "on");
    c.Step(2);
    page("ScarlettPhoneGlass(4, 4, 34, 60)");
    Check(c.pages.inPhone && c.link.inPhone.inside, "glass: turned on, it can be again");
    c.Stop("paged");
    Check(c.Until([&] { return !c.pages.inPhone; }), "glass: a resource that stops leaves it");
    c.link.phoneNow.open = false;
    c.Step(2);

    c.Convar("scarlett_phone", "off");
    c.Step(2);
    Check(c.link.inPhone.off && c.link.inPhone.icons.empty() && c.link.inPhone.hidden.empty() && c.link.inPhone.locked.empty() && c.Said("the server left the phone of the game as it is"), "game phone: the server turns it off, and it is as it was");
    c.link.taps = {"one/bank"};
    go("print('off', ScarlettPhoneState())");
    Check(c.Said("off\tfalse\tfalse\t2\tthe server turned it off") && !c.Said("touched"), "game phone: and the resources know it");
    c.Convar("scarlett_phone", "on");
    c.Step(2);
    Check(!c.link.inPhone.off && c.link.inPhone.icons.size() == phone::kMostApps, "game phone: turned on again, all of it is back");
    c.Stop("one");
    Check(c.Until([&] { return c.link.PhoneNames() == "Otro "; }) && c.link.inPhone.locked.empty() && c.link.inPhone.hidden == std::set<uint32_t>{7}, "game phone: what a resource has goes with it");
    c.world.OnNewSession("server-2");
    c.Step(3);
    Check(c.link.inPhone.icons.empty() && c.link.inPhone.hidden.empty(), "game phone: and nothing stays in another server");
}

/// The phone of the game with a picture of ours: the three tests of scarlett-lab against a game that keeps count of what it has.
static void Lab() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   lab: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::vector<std::string> code;
    for (const wchar_t* n : {L"config.lua", L"tests.lua", L"texts.lua", L"functions.lua", L"phone.lua", L"functions_client.lua", L"client.lua"}) code.push_back(FileText(std::wstring(folder) + L"\\scarlett-lab\\" + n));

    constexpr uint64_t kPhone = 0x27FF07A669B198F4ull;
    Client c(L"lab");
    std::vector<std::string> did;  // what the game was asked for, in order
    int32_t state = -1, worn = -1;
    uint64_t model = 0;
    int target = -1, blocked = 0, chosen = 0, screens = 0, loads = 3;
    bool shared = true, open = true;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        if (n == "BlipAddForCoords") { ret[0] = 77; return true; }
        ret[0] = 0;
        const auto number = [&](int i) { return int32_t(uint32_t(in.at[i])); };
        if (n == "DoesEntityExist" || n == "IsModelInCdimage") ret[0] = in.at[0] != abi::ModelFromText("there_is_no_such_thing");
        else if (n == "RequestModel") { model = in.at[0]; did.push_back("model"); }
        else if (n == "HasModelLoaded") ret[0] = --loads < 0;
        else if (n == "SetModelAsNoLongerNeeded") did.push_back("forget");
        else if (n == "CreateMobilePhoneForPed") { if (in.at[5] == kPhone || in.at[6] == kPhone) did.push_back("create"); if (open) state = 0; }
        else if (n == "GetMobilePhoneStateForPed") ret[0] = uint64_t(int64_t(state));
        else if (n == "GetMobilePhoneModelForPed") ret[0] = kPhone;
        else if (n == "SetMobilePhoneStateForPed") did.push_back("state");
        else if (n == "DestroyMobilePhoneForPed") { did.push_back("destroy"); state = -1; }
        else if (n == "DisableControlAction") blocked += uint32_t(in.at[1]) == 0x4CF871D0u;
        else if (n == "GetRenderTargetHashOfEntity") ret[0] = 0x1234;
        else if (n == "CreateScriptRenderTarget") { ++screens; target = shared || in.at[3] ? 7 : -1; ret[0] = uint64_t(int64_t(target)); did.push_back("target " + std::to_string(number(0)) + "x" + std::to_string(number(1))); }
        else if (n == "SetScriptRenderTargetOnEntity") { worn = number(3); if (worn != 7) worn = number(2) == 7 ? 7 : worn; did.push_back("wear"); ret[0] = 1; }
        else if (n == "DeleteScriptRenderTarget") did.push_back("delete");
        else if (n == "DeleteEntity") did.push_back("remove");
        else if (n == "SetTextRenderId") chosen += in.at[0] == 7;
        return true;
    };
    const auto joined = [&] { std::string all; for (const std::string& d : did) all += d + " "; return all; };
    const auto show = [&](const char* id) { did.clear(); c.link.log.clear(); c.sent.clear(); mp::Writer w; w.Array(3).Int(1).Int(1).Text(id); c.Event("scarlett-lab:show", w.Take()); };
    const auto close = [&] { c.Event("scarlett-lab:show", mp::Writer().Array(0).Take()); c.Step(3); };
    c.Join();
    c.link.language = "en";
    const size_t before = c.sent.size();
    const std::string bell = FileText(std::wstring(folder) + L"\\scarlett-lab\\sounds\\bell.wav");
    const std::string bellFile = "file " + c.offer.Put(B(bell)) + " " + std::to_string(bell.size()) + " sounds/bell.wav\n";
    const std::string star = FileText(std::wstring(folder) + L"\\scarlett-lab\\drawings\\star.png");
    const std::string starFile = "file " + c.offer.Put(B(star)) + " " + std::to_string(star.size()) + " drawings/star.png\nfile " + c.offer.Put(B("<p>")) + " 3 html/board.html\n" + [&] {
        std::string models;
        for (const char* n : {"models/lab_arrow.model", "models/lab_cube.model", "models/lab_ramp.model", "models/lab_cube.png"}) {
            const std::string data = FileText(std::wstring(folder) + L"\\scarlett-lab\\" + std::wstring(n, n + std::strlen(n)));
            models += "file " + c.offer.Put(B(data)) + " " + std::to_string(data.size()) + " " + n + "\n";
        }
        return models + "meta scarlett_model models/lab_arrow.model\nmeta scarlett_model models/lab_cube.model\nmeta scarlett_model models/lab_ramp.model\n";
    }();
    c.Start("scarlett-lab", c.offer.Resource("scarlett-lab", code, bellFile + starFile));
    Check(c.Until([&] { return c.sent.size() > before && c.Reported("scarlett-lab") >= 0; }) && c.Reported("scarlett-lab") == 0, "lab: it starts " + c.Why("scarlett-lab"));

    show("phone");
    Check(c.Until([&] { return c.Said("phone: state"); }, 12000) && model == kPhone && joined() == "model create state ", "lab: the phone comes out with its whole model, and goes up: " + joined());
    const int seen = blocked;
    c.Step(5);
    Check(blocked - seen == 15 && screens == 0, "lab: its button is off in each frame, for the three kinds of pad");
    close();
    const int quiet = blocked;
    c.Step(5);
    Check(joined() == "model create state destroy forget " && blocked == quiet, "lab: it is put away, and the button is back: " + joined());

    show("picture");
    Check(c.Until([&] { return c.Said("the phone failed: the phone is not found: nothing with"); }, 20000) && c.link.screen == "542x1174 0", "lab: a phone that is not found is told");
    close();
    Check(c.link.screen.empty(), "lab: and the picture goes");
    c.link.carried = NativeHandle{900, 1};
    show("picture");
    Check(c.Until([&] { return c.link.screen == "542x1174 2"; }, 20000) && worn == 7 && chosen > 0 && c.Said("in the hand, screen 00001234, texture 7") && !c.Said("of its own"), "lab: the texture is on the phone, it is chosen in each frame, and the number goes up: " + c.link.screen);
    Check(c.Until([&] { return c.Said("the state of 542x1174 10"); }, 20000), "lab: after ten seconds it tells how it goes");
    did.clear();
    c.link.log.clear();
    c.Stop("scarlett-lab");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett-lab"); }) && c.link.screen.empty() && joined() == "wear delete destroy forget " && c.Said("screen off"), "lab: stopping the resource gives all back, in order: " + joined());

    // The other way of asking for a texture, and a game that does not take the phone out.
    c.Start("scarlett-lab", c.offer.Resource("scarlett-lab", code, bellFile + starFile));
    c.Until([&] { return c.world.IsRunning("scarlett-lab"); });

    // The icons of the phone of the game.
    c.link.phoneNow.text = "the phone is off";
    show("apps");
    Check(c.Until([&] { return c.Said("the phone of the game cannot be changed: the phone is off"); }) && c.link.PhoneNames().empty(), "lab: a phone that cannot be changed is told");
    c.link.phoneNow.ready = true;
    show("apps");
    Check(c.Until([&] { return c.link.PhoneNames() == "SCARLETT* "; }), "lab: an icon of ours, with a dot: " + c.link.PhoneNames());
    c.link.phoneNow.open = true;
    c.link.phoneNow.text = "15 icons";
    c.link.taps = {"scarlett-lab/lab"};
    Check(c.Until([&] { return c.Said("scarlett-lab apps: icons: 15 icons") && c.Said("apps: the icon was touched"); }), "lab: what is known and the touch, also in the log of the player");
    c.link.phoneNow.game = {{11, "Phone", 1}, {12, "Map", 2}, {13, "Music", 3}};
    show("icons");
    Check(c.Until([&] { return c.link.inPhone.hidden == std::set<uint32_t>{11} && c.link.inPhone.locked == std::set<uint32_t>{12}; }) && c.Said("this icon goes away: Phone (0x0000000B)") && c.Said("this icon is locked: Map (0x0000000C)"), "lab: one of the game goes away and another is locked, and it says which ones");
    close();
    Check(c.link.PhoneNames().empty() && c.link.inPhone.hidden.empty() && c.link.inPhone.locked.empty(), "lab: and all of it is given back");
    c.Event("scarlett-lab:answered", mp::Writer().Array(3).Text("apps").Text("no").Text("two icons").Take());
    c.Step(2);
    Check(c.Said("scarlett-lab apps: no two icons"), "lab: the answers are in the log of the player too");
    shared = false;
    show("screen");
    Check(c.Until([&] { return c.Said("texture 7 of its own"); }, 20000) && c.link.screen.empty(), "lab: without a shared texture it asks for one of its own, and the second test paints nothing");
    close();
    open = false;
    show("phone");
    Check(c.Until([&] { return c.Said("the game did not take it out"); }, 20000), "lab: a phone that does not come out is told");
    close();

    show("places");
    Check(c.Until([&] { return c.Said("objects and lights that are there: 5 of 6, 2 of 2"); }, 8000) && c.link.orders.size() >= 5, "lab: a map of objects, and a name that is wrong on purpose does not stop the others");
    close();
    Check(c.Until([&] { return c.link.unmade.size() >= 5; }), "lab: and it goes when the test ends");
    const size_t made = c.link.orders.size();
    show("model");
    Check(c.Until([&] { return c.Said("the models of the lab: the arrow in ") && c.Said(" ms, 2 of 2 of the map"); }, 20000) && c.link.orders.size() == made + 3 && c.link.orders[made].model == abi::ModelFromText("lab_arrow")
          && c.link.ownModels.IsReady(abi::ModelFromText("lab_cube")) && c.link.ownModels.IsReady(abi::ModelFromText("lab_ramp")) && !c.Said("cannot be used") && c.Said("28 faces that stop who touches them"), "lab: three models of its own, one of the script and two of a map, and one of them is a ramp");
    close();
    c.link.ahead = {0x3505FBFE0F42198Full, 12, {3, 4, 1}, {0.5f, 0.5f, 4}, 3.2f};
    show("piece");
    Check(c.Until([&] { return c.Said("it was hidden: 0x3505FBFE0F42198F, 0.5 x 0.5 x 4.0"); }, 12000) && c.Until([&] { return !c.link.cityDid.empty(); }) && c.link.cityDid.back() == "hide 3.0 4.0 1.0 0.5", "lab: the piece that the player looks at goes");
    close();
    Check(c.Until([&] { return c.link.cityDid.back() == "give 3.0 4.0 1.0 0.5"; }), "lab: and comes back");
    show("sound");
    const auto hear = [&] { int32_t l[480]{}, r[480]{}; c.link.mix.Pull(l, r, 480); return c.Said("the sound: playing, 1.2 s, heard"); };
    Check(c.Until(hear, 4000), "lab: the bell sounds");
    close();
    Check(c.Until([&] { hear(); return c.link.mix.Count().sounds == 0; }), "lab: and ends with its test");
    show("drawing");
    Check(c.Until([&] { return c.Said("the drawing: mark 2881486848, icon asked"); }, 4000) && c.link.inPhone.icons.back().picture == 0x7700000000000060ull, "lab: a star in the phone and on the map");
    close();
    Check(c.link.inPhone.icons.empty() || c.link.inPhone.icons.back().name != "Star", "lab: and they go");
    show("photo");
    Check(c.Until([&] { return c.Said("the photo: 960 x 480, 0 KB"); }, 4000), "lab: a photo of the game");
    close();
    show("board");
    Check(c.Until([&] { return c.Said("the phone could not have a page. that object has no screen"); }, 9000) && !c.pages.Saw("board 0 open"), "lab: an object without a screen is told");
    close();
    c.link.allHaveScreen = true;
    show("board");
    Check(c.Until([&] { return c.pages.Saw("board 0 open scarlett-lab html/board.html 542x1174") && c.pages.Saw("board 0 say {\"words\":\"A page of the lab\"}"); }, 9000), "lab: a page on a phone that turns in the air");
    c.pages.boards[0].copies = 120;
    Check(c.Until([&] { return c.Said("the page on the phone: near true, page true, drawn 120"); }, 12000), "lab: and it says how it goes");
    did.clear();
    close();
    Check(c.pages.Saw("board 0 close") && joined() == "remove ", "lab: the page goes, and then its phone: " + joined());
    // The screen belongs to one resource, and goes with it.
    Check(c.Run("one", "print('one', ScarlettScreenCard(100, 200, 'x'), ScarlettScreenCard(1, 1, 'x'))") && c.Said("one\ttrue") && c.link.screen == "100x200 x", "screen: for the first one that asks");
    Check(c.Run("two", "print('two', ScarlettScreenCard(100, 200, 'y')) ScarlettScreenOff()") && c.Said("two\tfalse\tanother resource has the screen") && c.link.screen == "100x200 x", "screen: not for a second one, that cannot turn it off either");
    c.Stop("one");
    Check(c.Until([&] { return !c.world.IsRunning("one"); }) && c.link.screen.empty(), "screen: it goes with its resource");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "lab: no errors");
}

/// Each function that the Lab shows, called in this engine as in front of a player: no errors, and it is really called.
static void LabFunctions() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   lab: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::vector<std::string> code;
    for (const wchar_t* n : {L"config.lua", L"tests.lua", L"texts.lua", L"functions.lua", L"phone.lua"}) code.push_back(FileText(std::wstring(folder) + L"\\scarlett-lab\\" + n));
    // What is called of each look is written down before the code of the Lab takes the functions.
    code.push_back(R"(
        local called = {}
        for _, look in ipairs(AllLooks) do
            if look.side == 'client' then
                for _, name in ipairs(look.functions) do
                    local real = _G[name]
                    if real then _G[name] = function(...) called[name] = true return real(...) end end
                end
            end
        end
        RegisterNetEvent('check:looks', function() for _, look in ipairs(AllLooks) do if look.side == 'client' then TriggerServerEvent('check:look', look.id) end end end)
        RegisterNetEvent('check:missing', function(id)
            local missing = {}
            for _, name in ipairs(LookOf[id].functions) do if not called[name] then missing[#missing + 1] = name end end
            called = {}
            TriggerServerEvent('check:missing', table.concat(missing, ' '))
        end)
    )");
    for (const wchar_t* n : {L"functions_client.lua", L"client.lua"}) code.push_back(FileText(std::wstring(folder) + L"\\scarlett-lab\\" + n));

    Client c(L"lab functions");
    int32_t loads = 0;
    c.link.play = [&](const std::string& n, const Cells&, uint64_t* ret) {
        ret[0] = 0;
        if (n == "DoesEntityExist" || n == "IsModelInCdimage" || n == "HasModelLoaded" || n == "HasAnimDictLoaded" || n == "DoesBlipExist" || n == "DoesCamExist") ret[0] = 1;
        else if (n == "CreateCamWithParams" || n == "AddBlipForCoord" || n == "AddBlipForEntity" || n == "AddBlipForRadius") ret[0] = uint64_t(++loads);
        else if (n == "World3dToScreen2d" || n == "GetScreenCoordFromWorldCoord" || n == "GetGroundZFor_3dCoord") ret[0] = 1;
        return true;
    };
    scarlett::clothes::Found shop;
    for (const uint32_t n : {100u, 101u, 102u}) { shop.pieces.push_back({n, scarlett::clothes::HashOf("pants"), 3, {scarlett::clothes::kBase}}); shop.pieces.push_back({n + 100, scarlett::clothes::HashOf("hats"), 3, {scarlett::clothes::kBase}}); }
    c.link.shop = shop;
    c.link.worn = {100};
    c.Join();
    c.link.language = "es";
    c.Start("scarlett-lab", c.offer.Resource("scarlett-lab", code));
    Check(c.Until([&] { return c.Reported("scarlett-lab") >= 0; }) && c.Reported("scarlett-lab") == 0, "lab functions: it starts " + c.Why("scarlett-lab"));
    c.sent.clear();
    c.Event("check:looks", mp::Writer().Array(0).Take());
    c.Step(3);
    std::vector<std::string> looks;
    for (const Message& m : c.sent) if (m.kind == MessageKind::ClientEvent && m.name == "check:look") { mp::Reader a(m.data); a.Array(); looks.push_back(a.Text()); }
    Check(looks.size() > 55, "lab functions: " + std::to_string(looks.size()) + " looks");
    const auto wrong = [&] { return std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }); };
    std::string bad;
    for (const std::string& id : looks) {
        c.sent.clear();
        c.link.log.clear();
        mp::Writer w;
        w.Array(3).Int(1).Int(int64_t(looks.size())).Text(id);
        c.Event("scarlett-lab:show", w.Take());
        c.Step(850);  // more than thirteen seconds of the game: the longest one changes every ten
        c.Event("scarlett-lab:show", mp::Writer().Array(0).Take());
        c.Step(8);
        c.Event("check:missing", mp::Writer().Array(1).Text(id).Take());
        c.Step(2);
        const Message* note = c.Sent(MessageKind::ClientEvent, "scarlett-lab:note");
        const Message* missing = c.Sent(MessageKind::ClientEvent, "check:missing");
        if (note || wrong() != 0 || c.Said("could not be tidied")) { bad += id + " (failed) "; for (const std::string& l : c.link.log) std::printf("     %s\n", l.c_str()); }
        std::string names = "nothing came back";
        if (missing) { mp::Reader a(missing->data); a.Array(); names = a.Text(); }
        if (!names.empty()) bad += id + " (not called: " + names + ") ";
    }
    Check(bad.empty(), "lab functions: each one is called, without errors, and taken away. " + bad);
}

/// The client side of scarlett-demo, which lives in ScarlettServer. Without that repository there is nothing to check.
static void Demo() {
    wchar_t path[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_DEMO", path, MAX_PATH)) { std::printf("--   demo: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::string code = FileText(path);

    Client c(L"demo");
    c.Join();
    c.Player(4, "you", "You");
    Check(!code.empty() && c.Run("scarlett-demo", code, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n") && c.Said("chat Demo: En marcha") && c.Sent(MessageKind::ClientEvent, "demo:ready"), "demo: starts, greets and tells the server");
    const auto type = [&](const std::string& line) { c.link.log.clear(); c.world.OfferCommand("/" + line); c.Step(2); };
    type("demo visitas");
    Check(c.Said("chat Demo: Has entrado 1 veces"), "demo: what this computer keeps");
    c.pages.log.clear();
    type("demo pantalla");
    Check(c.pages.hold.Any() && c.pages.Saw("\"type\":\"open\""), "demo: opens its page");
    c.pages.Call("scarlett-demo", "echo", R"({"text":"a\u00f1o"})");
    c.pages.Call("scarlett-demo", "walk");
    c.Step(2);
    Check(c.pages.Saw("El juego ha leido: a\xC3\xB1o") && c.pages.hold.keep, "demo: its text comes and goes with accents, and walking with the page open");
    c.pages.released = true;
    c.Step(2);
    Check(!c.pages.hold.Any() && c.pages.Saw("\"type\":\"close\""), "demo: with the emergency key the page goes too");
    type("demo saludo");
    const Message* order = c.Sent(MessageKind::ClientEvent, "demo:order");
    Check(order && Hex(order->data) == "91a673616c75646f", "demo: an order for the server");
    c.Event("demo:hello", mp::Writer().Array(2).Int(4).Text("You").Take());
    c.Bag("global", "demo", mp::Writer().Int(3).Take());
    c.Step(2);
    Check(c.Said("chat Demo: You te saluda a 0 metros") && c.Said("chat Demo: La suma compartida va por 3"), "demo: somebody greets, and the shared number");

    c.link.answer[0] = 1;
    c.Bag("entity:77", "owner", mp::Writer().Text("You").Take());
    c.Event("demo:car", mp::Writer().Array(1).Int(77).Take());
    c.Step(2);
    Check(c.Said("chat Demo: Coche de You a 0 metros"), "demo: the car of the server is found and marked");
    type("demo puertas");
    Check(c.Until([&] { return c.Said("chat Demo: Puertas abiertas y cerradas"); }), "demo: doors, heading and speed");
    type("demo dibujo");
    Check(c.Until([&] { return c.Said("chat Demo: Dibujo terminado"); }), "demo: draws for a while");
    c.link.worn = {0x200000001ull, 0x5ull, 0x6ull};
    type("demo ropa");
    Check(c.Until([&] { return c.Said("chat Demo: Llevas 3 prendas. Quito la ultima: true"); }) && c.link.wearing == std::vector<uint64_t>({0x200000001ull, 0x5ull}) &&
          c.Until([&] { return c.Said("chat Demo: Vuelve toda la ropa: true"); }) && c.link.wearing == c.link.worn, "demo: takes a piece of clothes off, and puts it back");
    c.link.play = [](const std::string& n, const Cells&, uint64_t* ret) { if (n != "GetEntityModel") return false; ret[0] = 0xE35F4C932B2E9C3Full; return true; };
    type("demo copia");
    Check(c.Until([&] { return c.Said("chat Demo: Coche creado por el script"); }) && c.link.orders.size() == 1 && c.link.orders[0].model == 0xE35F4C932B2E9C3Full && c.link.orders[0].shared, "demo: makes a car like the one of the player");
    c.link.play = nullptr;
    type("demo objeto");
    Check(c.Until([&] { return c.Said("chat Demo: Objeto creado"); }) && c.link.orders.size() == 2 && c.link.orders[1].kind == SpawnKind::Object, "demo: makes an object, by its name");
    c.link.answer[0] = 0;
    type("demo puertas");
    Check(c.Said("chat Demo: Sube antes a un coche"), "demo: without a car it says so");
    Check(!c.Said("ERROR") && std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "demo: no errors");
    type("demo bucle");
    Check(c.Until([&] { return !c.world.IsRunning("scarlett-demo"); }, 60000) && c.Said("stopped: it blocked the game"), "demo: a loop without end only stops the resource");
}

// ---------------------------------------------------------------- the chat of a page

static void ChatPage() {
    Client c(L"chatpage");
    c.Join();
    const std::string html = "file " + c.offer.Put(B("<p>hi</p>")) + " 9 html/index.html\n";
    const char* code = R"(
        RegisterNetEvent('chat:addMessage', function(m) print('heard', type(m) == 'table' and m.args[1] or m) end)
        AddEventHandler('scarlett:chatLine', function(author, text) print('line', author, text) end)
        AddEventHandler('scarlett:chatOpen', function() print('opens') end)
        AddEventHandler('scarlett:chatLost', function() print('lost') end)
        RegisterCommand('take', function()
            local ok, why, missed = ScarlettChatTake(true)
            print('take', ok, why)
            for _, m in ipairs(missed or {}) do print('missed', m.author, m.text, m.ago >= 0) end
        end)
        RegisterCommand('leave', function() print('leave', ScarlettChatTake(false)) end)
        RegisterCommand('send', function(_, args) print('send', ScarlettChatSend(table.concat(args, ' '))) end)
        RegisterCommand('focus', function() SetNuiFocus(true, true) end)
        RegisterCommand('who', function() for _, p in ipairs(ScarlettPlayers()) do print('player', p.id, p.name) end end)
        RegisterCommand('hints', function() for _, h in ipairs(ScarlettChatHints()) do print('hint', h.name, type(h.help) == 'table' and h.help.es or h.help, h.params and h.params[1].type, h.params and h.params[1].min) end end)
        RegisterCommand('orders', function() for _, o in ipairs(GetRegisteredCommands()) do print('order', o.name, o.resource) end end)
    )";
    const auto type = [&](const std::string& line) { c.link.log.clear(); c.world.OfferCommand("/" + line); c.Step(2); };
    const auto message = [&](const char* text) { c.Event("chat:addMessage", mp::Writer().Array(1).Map(1).Text("args").Array(1).Text(text).Take()); c.Step(2); };

    Check(c.Run("plain", "RegisterCommand('bare', function() print('bare', ScarlettChatTake(true)) end)") && (type("bare"), c.Said("bare\tfalse\tthe resource has no page")) && !c.link.byPage,
          "chat page: a resource without a page does not take the chat");
    Check(c.Run("chat", code, html + "meta ui_page html/index.html\n") && !c.world.OfferLine("Ana", "hi"), "chat page: until somebody takes it, the plugin draws it");
    message("one");
    c.link.asked = true;
    c.Step(2);
    Check(c.Said("chat one") && c.Said("heard\tone") && !c.Said("opens"), "chat page: and the resource hears it all the same");
    type("take");
    Check(c.Said("take\ttrue") && c.link.byPage && !c.Said("opens"), "chat page: it takes it, and a key of before does not count");
    Check(c.Said("missed\tAna\thi\ttrue") && !c.Said("missed\tone") && (type("take"), !c.Said("missed")), "chat page: with what the players said until then, once. The lines of the resources it heard itself");
    message("two");
    Check(!c.Said("chat two") && c.Said("heard\ttwo"), "chat page: the plugin does not draw it any more");
    Check(c.world.OfferLine("Ana", "from the server") && (c.Step(2), c.Said("line\tAna\tfrom the server")) && !c.Said("chat Ana"), "chat page: what comes from the server is for it");
    type("keys");
    Check(c.Said("line\t\t") && std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.rfind("chat ", 0) == 0; }), "chat page: and what the plugin itself says");
    c.link.log.clear();
    c.link.asked = true;
    c.Step(3);
    Check(std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("opens") != std::string::npos; }) == 1, "chat page: the key opens it, once");
    type("send  hello\tthere ");
    Check(c.Said("send\ttrue") && c.link.wrote == std::vector<std::string>{"hello there"}, "chat page: what is written goes where it always went");
    Check(c.Run("thief", "RegisterCommand('steal', function() print('steal', ScarlettChatTake(true)) print('speak', ScarlettChatSend('/disconnect')) end)", html + "meta ui_page html/index.html\n") && (type("steal"), c.Said("steal\tfalse\tanother resource has it")) &&
          c.Said("speak\tfalse") && c.link.wrote.size() == 1, "chat page: another resource neither takes it nor speaks for the player");
    c.Player(9, "far", "Far Away");
    type("who");
    Check(c.Said("player\t3\tMe") && c.Said("player\t9\tFar Away"), "chat page: all the players, also the ones that are far away");
    c.Event("chat:addSuggestion", mp::Writer().Array(3).Text("/pay cash").Map(2).Text("en").Text("Pays").Text("es").Text("Paga").Array(1).Map(3).Text("name").Text("amount").Text("type").Text("number").Text("min").Int(1).Take());
    c.Event("chat:addSuggestions", mp::Writer().Array(1).Array(2).Map(2).Text("name").Text("/pay cash").Text("help").Text("").Map(1).Text("name").Text("/kick").Take());
    c.Step(2);
    type("hints");
    Check(c.Said("hint\t/pay cash\tPaga\tnumber\t1") && c.Said("hint\t/kick\tnil") && c.Said("hint\t/take\tnil"), "chat page: the orders, whole, as each resource explained them");
    Check(c.world.Suggest("/pay", 6).size() == 1 && c.world.Suggest("/pay c", 6).size() == 1 && c.world.Suggest("/pay cash 5", 6).size() == 1 && c.world.Suggest("/pay x", 6).empty() && c.world.Suggest("/pay", 6)[0].help == (c.link.Language() == "es" ? "Paga" : "Pays"),
          "chat page: and the plugin understands them too, in the language of the player");
    type("orders");
    Check(c.Said("order\ttake\tchat") && c.Said("order\tbare\tplain"), "chat page: the orders of this game, and whose they are");

    // Who goes first when another page has something.
    c.Run("menu", "RegisterCommand('menu', function() SetNuiFocus(true, true) end) RegisterCommand('point', function() SetNuiFocus(false, true) end) RegisterCommand('rest', function() SetNuiFocus(false, false) ScarlettPhoneGlass() end) RegisterCommand('bank', function(_, a) print('glass', ScarlettPhoneGlass(4, 4, 34, 60, a[1] == 'walk')) SetNuiFocus(true, true) end)", html + "meta ui_page html/index.html\n");
    c.link.glass.clear();
    c.link.phoneNow.ready = c.link.phoneNow.open = true;
    c.Step(2);
    const auto opens = [&](const char* first) { type(first); c.link.log.clear(); c.link.asked = true; c.Step(3); return c.Said("opens"); };
    Check(opens("bank walk"), "chat page: it opens over an application of the phone that lets the player walk");
    Check(!opens("bank"), "chat page: and not over one that has the whole keyboard");
    type("rest");
    Check(opens("point"), "chat page: it opens over a page that only has the mouse");
    type("rest");
    c.link.phoneNow.open = false;
    type("menu");
    c.link.asked = true;
    c.Step(3);
    Check(!c.Said("opens"), "chat page: while another page has the keyboard it does not open");
    c.pages.released = true;
    c.Step(2);

    c.Convar("scarlett_chat", "native");
    Check(!c.link.byPage && c.Said("lost"), "chat page: the server gives it back to the plugin without starting again");
    message("three");
    type("take");
    Check(c.Said("take\tfalse\tthe server wants the one of the plugin"), "chat page: and nobody takes it meanwhile");
    c.Convar("scarlett_chat", "page");
    type("take");
    c.pages.drawn = false;
    c.Step(2);
    Check(!c.link.byPage && c.Said("lost") && !c.world.OfferLine("Ana", "hi"), "chat page: if the pages fall, the plugin draws it");
    c.pages.drawn = true;
    type("take");
    const bool again = c.link.byPage;
    c.Convar("scarlett_pages", "off");
    Check(again && !c.link.byPage, "chat page: with /nui off too");
    c.Convar("scarlett_pages", "on");
    type("take");
    c.Convar("scarlett_hud", "none");
    const bool off = !c.link.byPage;
    c.Convar("scarlett_hud", "chat");
    type("take");
    type("leave");
    Check(off && c.Said("leave\ttrue") && !c.link.byPage, "chat page: without chat in the server nobody has it, and it can be let go");
    type("take");
    const bool had = c.link.byPage;
    c.Stop("chat");
    Check(had && c.Until([&] { return !c.world.IsRunning("chat"); }) && (c.Step(2), !c.link.byPage), "chat page: when its resource stops, the plugin draws it");
}

/// The chat that comes with the server, with everything but its picture.
static void ChatOfTheServer() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) { std::printf("--   chat: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto file = [&](const wchar_t* name) { return FileText((std::wstring(folder) + L"\\chat\\" + name).c_str()); };
    Client c(L"chat");
    c.link.language = "es";
    c.Join();
    const auto run = [&](const std::string& code) {
        const size_t before = c.sent.size();
        c.Start("chat", c.offer.Resource("chat", {file(L"texts.lua"), code}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
        return c.Until([&] { return c.sent.size() > before && c.Reported("chat") >= 0; }) && c.Reported("chat") == 0;
    };
    const auto call = [&](const char* name, const char* body = "{}") { c.pages.log.clear(); c.pages.Call("chat", name, body); c.Step(4); };
    const auto type = [&](const std::string& line) { c.pages.log.clear(); c.link.log.clear(); c.world.OfferCommand("/" + line); c.Step(3); };
    const auto line = [&](const char* author, const char* text) { c.pages.log.clear(); c.Event("chat:addMessage", mp::Writer().Array(1).Map(1).Text("args").Array(2).Text(author).Text(text).Take()); c.Step(2); };

    // A launcher of before has none of these functions.
    Check(run("ScarlettChatTake = nil\n" + file(L"client.lua")) && c.Sent(MessageKind::ClientEvent, "chat:init"), "chat: a launcher of before starts it too");
    line("Ana", "as always");
    Check(c.Said("chat Ana: as always") && std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "chat: and draws it by itself, without errors");
    c.Stop("chat");
    c.Until([&] { return !c.world.IsRunning("chat"); });

    c.Event("chat:addSuggestions", mp::Writer().Array(1).Array(1).Map(3).Text("name").Text("/kick").Text("help").Map(2).Text("en").Text("Out").Text("es").Text("Fuera").Text("params").Array(1).Map(2).Text("name").Map(2).Text("en").Text("player").Text("es").Text("jugador").Text("type").Text("player").Take());
    Check(run(file(L"client.lua")) && !c.link.byPage, "chat: until its page says that it is there, the plugin draws it");
    line("Ana", "before the page");
    Check(!c.world.OfferLine("Bea", "said by a player"), "chat: and what the players say");
    type("chat");
    Check(c.Said("chat chat: ") && c.Said("transparent"), "chat: /chat answers also without the page");
    call("ready");
    Check(c.link.byPage && c.pages.Saw("before the page") && c.pages.Saw("said by a player") && c.pages.Saw("\"style\":\"transparent\"") && c.pages.Saw("\"time\":15") && c.pages.Saw("Escribe un mensaje"), "chat: the page arrives, and has what was said before it");
    Check(c.pages.Saw("\"help\":\"Fuera\"") && c.pages.Saw("\"name\":\"jugador\"") && c.pages.Saw("/chat style") && c.pages.Saw("/disconnect"), "chat: and the orders, in the language of the player, also the ones that came before it");
    line("<b>Bea</b>", "^1red & more");
    Check(c.pages.Saw("\"type\":\"line\"") && c.pages.Saw("<b>Bea</b>") && c.pages.Saw("^1red & more"), "chat: a line goes to the page as it was written");
    c.Event("chat:addMessage", mp::Writer().Array(1).Map(2).Text("color").Array(3).Int(255).Int(0).Int(9).Text("args").Array(1).Text("only a text").Take());
    c.Event("chat:addMessage", mp::Writer().Array(1).Text("not even a table").Take());
    c.Event("chat:addMessage", mp::Writer().Array(1).Map(2).Text("color").Text("red").Text("args").Int(7).Take());
    c.Step(2);
    Check(c.pages.Saw("\"colour\":[255,0,9]") && c.pages.Saw("not even a table") && std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "chat: with colour, without author, or with anything else");

    c.Player(9, "far", "Far Away");
    c.pages.log.clear();
    c.link.asked = true;
    c.Step(3);
    Check(c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"type\":\"open\"") && c.pages.Saw("Far Away"), "chat: the key opens it, with the keyboard and who is there");
    call("send", R"({"line":"  hola a todos "})");
    Check(!c.pages.hold.Any() && c.link.wrote == std::vector<std::string>{"hola a todos"}, "chat: what is sent goes, and the game has the keyboard again");
    c.pages.log.clear();
    for (int i = 0; i < 300; ++i) c.Step();
    Check(!c.pages.Saw("\"type\":\"players\""), "chat: closed, it does not say who is there");
    c.link.asked = true;
    c.Step(3);
    call("close");
    const bool closed = !c.pages.hold.Any();
    c.link.asked = true;
    c.Step(3);
    c.pages.log.clear();
    c.pages.released = true;
    c.Step(3);
    Check(closed && !c.pages.hold.Any() && c.pages.Saw("\"type\":\"close\""), "chat: Escape closes it, and the key of emergency too");
    c.pages.log.clear();
    c.link.asked = true;
    c.Step(3);
    Check(c.pages.hold.keyboard && c.pages.Saw("\"type\":\"open\""), "chat: right after that key, the one of the chat opens it again");
    call("close");
    c.Convar("scarlett_natives_off", "GetEntityCoords");
    c.pages.log.clear();
    c.link.asked = true;
    c.Step(3);
    Check(c.pages.hold.keyboard && c.pages.Saw("\"type\":\"open\"") && c.pages.Saw("Far Away"), "chat: it also opens when the server turned a function off");
    call("close");
    c.Convar("scarlett_natives_off", "");
    c.pages.log.clear();
    for (int i = 0; i < 100; ++i) c.Event("chat:addMessage", mp::Writer().Array(1).Text("noise " + std::to_string(i) + ".").Take());
    c.world.OfferLine("Ana", "can you hear me");
    c.Step(2);
    Check(c.pages.Saw("noise 5.") && !c.pages.Saw("noise 99.") && c.pages.Saw("can you hear me"), "chat: a resource that does not stop writing does not hide the players");
    for (int i = 0; i < 70; ++i) c.Step();

    type("chat style window");
    Check(c.pages.Saw("\"style\":\"window\"") && c.pages.Saw("\"type\":\"settings\""), "chat: /chat style window");
    type("chat settings transparent");
    const bool back = c.pages.Saw("\"style\":\"transparent\"");
    type("chat LARGE");
    Check(back && c.pages.Saw("\"size\":\"large\""), "chat: only the word is enough");
    type("chat time 4");
    Check(!c.pages.Saw("\"type\":\"settings\"") && c.pages.Saw("De 5 a 60"), "chat: a time that cannot be");
    type("chat time 30");
    type("chat shape round");
    Check(!c.pages.Saw("\"type\":\"settings\"") && c.pages.Saw("style, time, size, show, hide, unhide, reset"), "chat: something that does not exist");
    type("chat");
    Check(c.pages.Saw("style transparent, time 30, size large, show auto"), "chat: how it is now");
    type("chat hide Patata");
    c.world.OfferLine("Ana", "una PATATA y dos patatas");
    c.Step(2);
    Check(c.pages.Saw("una ****** y dos ******s"), "chat: a word that this player does not want to read");
    c.Event("chat:private", mp::Writer().Array(3).Text("private_from").Text("Bea {1}").Text("patata 100%").Take());
    c.Step(2);
    Check(c.pages.Saw("Bea {1}, solo a ti") && c.pages.Saw("****** 100%"), "chat: a line for this player alone");
    c.Event("chat:private", mp::Writer().Array(1).Text("private_nobody").Take());
    c.Step(2);
    Check(c.pages.Saw("se llama"), "chat: and why theirs did not go");
    type("chat unhide patata");
    Check(c.pages.Saw("No hay ninguna palabra oculta"), "chat: the word is seen again");
    for (int i = 0; i < 260; ++i) { c.Event("chat:addMessage", mp::Writer().Array(1).Text("number " + std::to_string(i) + ".").Take()); c.Step(3); }
    c.Stop("chat");
    c.Until([&] { return !c.world.IsRunning("chat"); });
    Check(!c.link.byPage && run(file(L"client.lua")), "chat: it starts again");
    call("ready");
    Check(c.pages.Saw("\"time\":30") && c.pages.Saw("\"size\":\"large\""), "chat: and remembers how the player wants it");
    for (int i = 0; i < 260; ++i) { c.Event("chat:addMessage", mp::Writer().Array(1).Text("number " + std::to_string(i) + ".").Take()); c.Step(3); }
    call("ready");
    Check(c.pages.Saw("number 259.") && c.pages.Saw("number 60.") && !c.pages.Saw("number 59."), "chat: a page that starts again has the last two hundred");
    c.pages.log.clear();
    c.Convar("scarlett_chat", "native");
    c.Step(2);
    Check(c.pages.Saw("\"type\":\"off\"") && !c.link.byPage, "chat: when the owner wants the one of the plugin, the page goes away");
    call("ready");
    const bool no = c.pages.Saw("\"on\":false");
    c.Convar("scarlett_chat", "page");
    call("ready");
    Check(no && c.link.byPage, "chat: and comes back when it asks again");
    c.Event("chat:clear", mp::Writer().Array(0).Take());
    c.Step(2);
    Check(c.pages.Saw("\"type\":\"clear\""), "chat: chat:clear");
}

// ---------------------------------------------------------------- pages

static void Pages() {
    Client c(L"pages");
    c.Join();
    const std::string html = "file " + c.offer.Put(B("<p>hi</p>")) + " 9 html/index.html\n";
    Check(c.pages.Saw("session server-1") && c.Run("menu", R"(
        SendNUIMessage({ early = true })
        RegisterNUICallback('close', function(data, cb) SetNuiFocus(false, false) print('closed', data.why) cb('ok') end)
        RegisterNUICallback('later', function(data, cb) Wait(100) cb({ list = { 1, 2 }, name = data.name }) end)
        RegisterNUICallback('breaks', function() error('bad button') end)
        RegisterNUICallback('nothing', function(data, cb) cb() cb('twice') end)
        RegisterRawNuiCallback('raw', function(req, cb) req.setDataHandler(function(body) cb({ status = 201, body = req.method .. ' ' .. req.path .. ' ' .. body, headers = { ['X-Kind'] = 'raw' } }) end) end)
        RegisterNuiCallbackType('old')
        AddEventHandler('__cfx_nui:old', function(data, cb) cb({ got = data.n }) end)
        AddEventHandler('scarlett:focusTaken', function(name) print('taken from', name) end)
        RegisterCommand('open', function() SetNuiFocus(true, true) SendNUIMessage({ type = 'open' }) end)
        RegisterCommand('keep', function() SetNuiFocusKeepInput(true) print('focus', IsNuiFocused(), IsNuiFocusKeepingInput(), GetNuiCursorPosition()) end)
        RegisterCommand('move', function() print('moved', SetCursorLocation(0.5, 0.25)) end)
        RegisterCommand('front', function() SetNuiZindex(5) end)
        RegisterCommand('again', function() CreateThread(function() while true do SetNuiFocus(true, true) Wait(0) end end) end)
    )", html + "meta ui_page html/index.html\n"), "pages: a resource with a page starts");
    const auto type = [&](const std::string& line) { c.world.OfferCommand("/" + line); c.Step(2); };
    const auto answer = [&](int64_t n) { for (const std::string& l : c.pages.log) if (l.compare(0, 7 + std::to_string(n).size() + 1, "answer " + std::to_string(n) + " ") == 0) return l.substr(8 + std::to_string(n).size()); return std::string(); };
    const auto line = [&](const std::string& what) { return std::find(c.pages.log.begin(), c.pages.log.end(), what); };
    Check(line("open menu html/index.html") < line("say menu {\"early\":true}") && c.pages.Saw("say menu {\"early\":true}"), "pages: it opens before the scripts load, and what they say first is not lost");
    type("open");
    Check(c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.hold.resource == "menu" && c.pages.Saw("say menu {\"type\":\"open\"}"), "pages: SetNuiFocus and SendNUIMessage");
    type("keep");
    type("move");
    type("front");
    Check(c.pages.hold.keep && c.Said("focus\ttrue\ttrue\t640\t360") && c.pages.Saw("move 0.50 0.25") && c.Said("moved\ttrue") && c.pages.Saw("layer menu 5"), "pages: shared keys, the pointer and the order of the pages");

    int64_t n = c.pages.Call("menu", "close", R"({"why":"button"})");
    c.Step(2);
    Check(answer(n) == "200 \"ok\" [Content-Type: application/json; charset=utf-8]" && c.Said("closed\tbutton") && !c.pages.hold.Any(), "pages: a call of the page closes it, and the player has the control in the same frame");
    n = c.pages.Call("menu", "later", R"({"name":"Ana"})");
    c.Step();
    const bool waits = answer(n).empty();
    Check(waits && c.Until([&] { return !answer(n).empty(); }) && answer(n).find("\"list\":[1,2]") != std::string::npos && answer(n).find("\"name\":\"Ana\"") != std::string::npos, "pages: an answer that takes its time");
    n = c.pages.Call("menu", "breaks");
    const int64_t twice = c.pages.Call("menu", "nothing", "this is not json"), nobody = c.pages.Call("menu", "typo"), stranger = c.pages.Call("ghost", "close");
    c.Step(2);
    Check(answer(n).compare(0, 3, "500") == 0 && c.Said("bad button"), "pages: a callback that breaks answers with an error, and the log says where");
    Check(answer(twice).compare(0, 8, "200 null") == 0 && c.pages.Count("answer " + std::to_string(twice) + " ") == 1, "pages: only the first answer counts");
    Check(answer(nobody).compare(0, 3, "404") == 0 && c.Said("called 'typo'") && answer(stranger).compare(0, 3, "404") == 0, "pages: a name that nobody registered, and a resource that is not here");
    n = c.pages.Call("menu", "raw/a/b?x=1", "body");
    const int64_t old = c.pages.Call("menu", "old", R"({"n":7})");
    c.Step(3);
    Check(answer(n) == "201 POST /raw/a/b body [X-Kind: raw]" && answer(old).find("{\"got\":7}") != std::string::npos, "pages: raw callbacks and the oldest way");

    Check(c.pages.Saw("loading 1 0/1") && c.pages.Saw("loading 1 1/1"), "loading: how many resources run");
    Check(c.Run("screen", "SendLoadingScreenMessage({ eventName = 'hi', n = 1 }) SendLoadingScreenMessage('{\"raw\":2}') print('shown', VimpIsLoadingScreenShown()) ShutdownLoadingScreen() ShutdownLoadingScreenNui()"), "loading: a resource that handles it");
    Check(c.pages.Saw("\"eventName\":\"hi\"") && c.pages.Saw("tell {\"raw\":2}") && c.Said("shown\ttrue") && c.pages.Saw("end [] unless manual") && c.pages.Count("end []") == 2, "loading: messages, and the two ways to close it");
    Check(c.Run("tv", "local d = CreateDui('https://example.com', 512, 512) print('tv', type(d), IsDuiAvailable(d), GetDuiHandle(d) == '') SetDuiUrl(d, 'x') DestroyDui(d) print('tv goes on', IsDuiAvailable(d))") && c.Said("tv\tnumber\ttrue\tfalse") && c.Said("tv goes on\tfalse") && c.Said("SetDuiUrl: 'x' is not in the files"), "dui: a page that is on no object does not open anything, and the resource goes on");
    c.Stop("screen");
    c.Step(3);
    Check(c.pages.Saw("end [screen]"), "loading: it goes with its resource");

    // The key of emergency. A resource that insists in every frame does not get the control back.
    type("open");
    c.pages.released = true;
    c.Step();
    Check(!c.pages.hold.Any() && c.Said("taken from\tmenu") && c.Said("the player took the control back"), "pages: Shift+Escape gives the control back, and the resource knows it");
    type("again");
    c.Step(400);  // more than six seconds
    Check(!c.pages.hold.Any() && c.Said("just took the control back"), "pages: who insists does not get it");

    // Another resource, without a page.
    Check(c.Run("plain", "SetNuiFocus(true, true) SendNUIMessage({ a = 1 }) print('plain', IsNuiFocused())") && c.Said("plain\tfalse") && c.Said("no page open") && !c.pages.hold.Any() && !c.pages.Saw("say plain"), "pages: without a page nobody takes the control");
    Check(c.Run("lost", "print('goes on')", "meta ui_page html/nothing.html\n") && c.Said("'html/nothing.html' did not arrive") && !c.pages.Saw("open lost"), "pages: a page that did not come, and its scripts go on");
    c.Stop("menu");
    c.Step(3);
    Check(c.pages.Count("close menu") == 1, "pages: it goes with its resource");

    // Turned off by the server, and on again.
    Client d(L"pages_off");
    d.Join();
    const std::string page = "file " + d.offer.Put(B("<p>hi</p>")) + " 9 index.html\nmeta ui_page index.html\n";
    const auto turn = [&](const char* v) { Message m; m.kind = MessageKind::Convar; m.name = "scarlett_pages"; m.text = v; d.Send(m); d.Step(2); };
    turn("off");
    Check(d.Run("menu", "RegisterCommand('open', function() SetNuiFocus(true, true) end)", page) && !d.pages.Saw("open menu"), "pages: with /nui off the page is not opened and the resource runs");
    turn("on");
    d.world.OfferCommand("/open");
    d.Step(2);
    Check(d.pages.Count("open menu index.html") == 1 && d.pages.hold.Any(), "pages: with /nui on it appears, without starting anything again");
    turn("off");
    Check(d.pages.Count("close menu") == 1 && !d.pages.hold.Any(), "pages: and /nui off takes it away and gives the control back");
    turn("window");
    Check(d.pages.Saw("window") && d.pages.Count("open menu") == 2 && !d.pages.Saw("frame"), "pages: /nui window opens them out of the frame");
    d.Convar("scarlett_pages_rest", "off");
    d.Step(2);
    const bool stays = d.pages.Count("may not rest") == 1 && !d.pages.Saw("may rest");
    d.Convar("scarlett_pages_rest", "on");
    d.Step(2);
    Check(stays && d.pages.Count("may rest") == 1, "pages: the server says whether the empty ones may rest");
    turn("on");
    d.world.OfferCommand("/open");
    d.Step(2);
    const bool had = d.pages.hold.Any() && d.pages.log.back() == "frame";
    d.world.OnSessionEnd();
    d.Step();
    Check(had && !d.pages.hold.Any(), "pages: leaving the server gives the control back");
}

static void Keys() {
    Client c(L"keys");
    c.Join();
    const std::string code = R"(
        RegisterCommand('menu', function() print('menu!') end)
        RegisterCommand('+hands', function() print('hands up') end)
        RegisterCommand('-hands', function() print('hands down') end)
        RegisterKeyMapping('menu', 'Open the menu', 'keyboard', 'F5')
        RegisterKeyMapping('+hands', 'Hands up', 'keyboard', 'x')
        RegisterKeyMapping('~!+hands', 'Hands up, with the pad', 'PAD_DIGITALBUTTON', 'LUP_INDEX')
        RegisterKeyMapping('strange', 'What', 'keyboard', 'NOKEY')
        RegisterRawKeymap('map', function() print('raw down') end, function() print('raw up') end, 0x4D, true)
        CreateThread(function() while true do
            if IsRawKeyPressed(0x4B) then print('K pressed') end
            if IsRawKeyReleased(0x4B) then print('K released') end
            if IsRawKeyDown(0x4B) then DisableRawKeyThisFrame(0x4B) print('K off', IsRawKeyDown(0x4B), IsDisabledRawKeyDown(0x4B)) end
            Wait(0)
        end end)
    )";
    Check(c.Run("keys", code) && c.Said("'keyboard NOKEY' is not known"), "keys: a resource offers its keys");
    c.Step(3);
    const auto count = [&](const std::string& what) { return std::count_if(c.link.log.begin(), c.link.log.end(), [&](const std::string& l) { return l.size() >= what.size() && l.compare(l.size() - what.size(), what.size(), what) == 0; }); };
    const auto press = [&](int key, int frames = 3) { c.pages.down.insert(key); c.Step(frames); c.pages.down.erase(key); c.Step(2); };
    press(VK_F5, 20);
    Check(count("menu!") == 1, "keys: one press, one time, however long it lasts");
    c.pages.down.insert('X');
    c.Step(3);
    Check(count("hands up") == 1 && count("hands down") == 0, "keys: +command while it is down");
    c.pages.forGame = false;  // the chat opens with the key down
    c.Step(2);
    Check(count("hands down") == 1, "keys: and -command when the keys are not for the game any more");
    press(VK_F5);
    Check(count("menu!") == 1, "keys: what is written in the chat or in a page does nothing here");
    c.pages.forGame = true;
    c.Step(3);
    Check(count("hands up") == 1, "keys: a key that stayed down is not a new press");
    c.pages.down.clear();
    c.Step(2);
    press(kPadCode);
    Check(count("hands up") == 2 && count("hands down") == 2, "keys: the second key of a command, here in the pad");
    press(0x4D);
    Check(count("raw down") == 1 && count("raw up") == 1, "keys: RegisterRawKeymap");
    press(0x4B);
    Check(count("K pressed") == 1 && count("K released") == 1 && c.Said("K off\tfalse\ttrue"), "keys: IsRawKey and its family");

    const auto type = [&](const std::string& line) { c.link.log.clear(); c.world.OfferCommand("/" + line); c.Step(2); };
    type("keys");
    Check(c.Said("chat F5: Open the menu (menu)") && c.Said("chat -: What (strange)"), "keys: /keys tells them all");
    type("bind menu nokey");
    const bool refused = c.Said("That key is not known");
    type("bind menu F7");
    press(VK_F5);
    press(VK_F7);
    Check(refused && c.Said("chat F7: Open the menu") && count("menu!") == 1, "keys: the player chooses another one with /bind");
    c.world.Shutdown();

    Client again(L"keys");
    again.Join();
    again.Run("keys", code);
    again.Step(2);
    again.pages.down.insert(VK_F7);
    again.Step(2);
    Check(again.Said("menu!"), "keys: and it is remembered the next day");
    again.world.OfferCommand("/bind menu default");
    again.Step(2);
    Check(again.Said("chat F5: Open the menu"), "keys: and the one of the resource comes back");
    const auto offered = [&](const std::string& id) { for (const auto& k : again.world.KeyOffers()) if (k.id == id) return k.label + " " + k.key; return std::string(); };
    Check(again.world.KeyOffers().size() == 4 && offered("menu") == "Open the menu F5" && offered("+hands") == "Hands up X", "keys: the menu of the game has them all");
    again.world.OfferKey("menu", "K");
    again.world.OfferKey("+hands", "none");
    again.world.OfferKey("strange", "nokey");
    again.world.OfferKey("nothing", "K");
    again.pages.down.clear();
    again.Step(2);
    again.link.log.clear();
    again.pages.down = {'K', 'X', VK_F5};
    again.Step(2);
    Check(offered("menu") == "Open the menu K" && offered("strange") == "What -" && again.Said("menu!") && !again.Said("hands up"), "keys: and what is chosen there works at once");
    again.world.OfferKey("menu", "default");
    again.Step(2);
    Check(offered("menu") == "Open the menu F5", "keys: with its usual one too");
    Check(KeyCode("f5") == VK_F5 && KeyCode("NUMPAD7") == VK_NUMPAD7 && KeyCode("F25") == 0 && KeyCode("") == 0 && KeyCode("ESCAPE") == VK_ESCAPE && NameOfKey(VK_F24) == "F24", "keys: names");
}

// ---------------------------------------------------------------- scripts in JavaScript

static void JavaScript() {
    Client c(L"javascript");
    c.Join();
    c.Run("bank", R"(
        exports('add', function(a, b) return a + b end)
        exports('slow', function(n) Wait(40) return n * 2 end)
        AddEventHandler('js:said', function(what, back) print('lua heard', what, back(5)) end)
        CreateThread(function() Wait(100) print('js gives', exports.menu:sum(1, 2), exports.menu:Declared('x')) end)
    )");
    const std::string html = "file " + c.offer.Put(B("<p>hi</p>")) + " 9 html/index.html\nmeta ui_page html/index.html\nexport Declared\n";
    Check(c.Run("menu", R"(//js
        const me = PlayerPedId(), at = GetEntityCoords(me);
        console.log('here', typeof me, at.length, typeof at.x, at[0] === at.x, GetCurrentResourceName(), IsDuplicityVersion());
        const [w, h] = GetActiveScreenResolution(); console.log('screen', w > 0, h > 0);
        console.log('library', GetGamePool('CPed').length, GetHashKey('adder') === joaat('ADDER'), typeof RegisterKeyMapping, typeof NotAFunctionOfTheGame);
        function Declared(a) { return a + '!'; }
        exports('sum', (a, b) => a + b);
        console.log('lua gives', exports.bank.add(20, 22));
        (async () => console.log('and later', await exports.bank.slow(21)))();
        emit('js:said', 'hi', (n) => n * 3);
        onNet('paid', (money, who) => { console.log('paid', money, who.name, JSON.stringify(source)); emitNet('thanks', { money, list: [1, 2.5] }); });
        on('notOpen', () => console.log('BAD'));
        RegisterCommand('open', (from, args, raw) => { SetNuiFocus(true, true); SendNUIMessage({ type: 'open', args }); console.log('typed', raw); }, false);
        RegisterNuiCallback('close', (data, cb) => { SetNuiFocus(false, false); cb({ was: data.why }); });
        RegisterNuiCallback('price', async (data, cb) => cb(await exports.bank.slow(data.n)));
        RegisterNuiCallbackType('old'); on('__cfx_nui:old', (data, cb) => cb([data.n]));
        LocalPlayer.state.hungry = true; console.log('state', LocalPlayer.state.hungry, Entity(me).state.nothing);
        let frames = 0; const tick = setTick(() => { DrawRect(0.5, 0.5, 0.1, 0.1, 255, 255, 255, 255); if (++frames === 5) { clearTick(tick); console.log('five frames'); } });
        on('onResourceStop', (name) => { if (name === GetCurrentResourceName()) console.log('good bye'); });
    )", html), "javascript: a resource with nothing else starts");
    Check(c.Said("here number 3 number true menu false") && c.Said("screen true true") && c.Said("function undefined") && c.Said("lua gives 42") && c.Said("lua heard\thi\t15"), "javascript: the functions of the game and of the library, and what Lua offers");
    Check(c.Said("state true null") || c.Said("state true undefined"), "javascript: state bags");
    Check(c.Until([&] { return c.Said("and later 42") && c.Said("js gives\t3\tx!") && c.Said("five frames"); }) && c.link.draws >= 5, "javascript: promises, every frame, and what it offers to Lua, also from the manifest");

    c.Event("paid", mp::Writer().Array(2).Int(50).Map(1).Text("name").Text("Ana").Take());
    c.Event("notOpen", mp::Writer().Array(0).Take());
    c.Step(2);
    const Message* thanks = c.Sent(MessageKind::ClientEvent, "thanks");
    Check(c.Said("paid 50 Ana") && !c.Said("BAD") && thanks && thanks->data == mp::Writer().Array(1).Map(2).Text("money").Int(50).Text("list").Array(2).Int(1).Number(2.5).Take(), "javascript: events of the server, both ways");

    c.world.OfferCommand("/open sesame 7");
    c.Step(2);
    Check(c.Said("typed open sesame 7") && c.pages.hold.keyboard && c.pages.Saw("say menu {\"type\":\"open\",\"args\":[\"sesame\",\"7\"]}"), "javascript: a command opens the page");
    const auto answer = [&](int64_t n) { const std::string head = "answer " + std::to_string(n) + " "; for (const std::string& l : c.pages.log) if (l.compare(0, head.size(), head) == 0) return l.substr(head.size()); return std::string(); };
    const int64_t close = c.pages.Call("menu", "close", R"({"why":"button"})"), price = c.pages.Call("menu", "price", R"({"n":4})"), old = c.pages.Call("menu", "old", R"({"n":4})"), nobody = c.pages.Call("menu", "typo");
    c.Step(2);
    Check(answer(close).find("200 {\"was\":\"button\"}") == 0 && !c.pages.hold.Any() && answer(old).find("200 [4]") == 0 && answer(price).empty() && answer(nobody).find("200") != 0, "javascript: the page calls");
    Check(c.Until([&] { return !answer(price).empty(); }) && answer(price).find("200 8") == 0, "javascript: and an answer that comes from a promise");

    // One that never ends, one that fails and one that says a name that nobody has: the game goes on, and it is said which.
    Check(!c.Run("bad", "//js\nconsole.log('begins'); while (true) {}") && c.Said("begins"), "javascript: one that never ends is cut");
    c.Run("typo", "//js\nRegisterCommand('oops', () => { SetEntityCoordz(1); });\nsetInterval(() => { Array.prototype.indexOf.call({ length: 2 ** 53 - 1 }, 1); }, 10);");
    c.world.OfferCommand("/oops");
    const auto start = std::chrono::steady_clock::now();
    c.Step(20);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    Check(c.Said("SetEntityCoordz"), "javascript: a wrong name is told");
    Check(ms < 9000, "javascript: a loop inside the engine is cut too (" + std::to_string(ms) + " ms)");
    c.Stop("menu");
    c.Step(3);
    Check(c.Said("good bye") && c.Said("script:menu stopped"), "javascript: it stops");
    Check(c.Run("after", "//js\nconsole.log('still ' + exports.bank.add(1, 1));") && c.Said("still 2"), "javascript: and the others go on");
}

/// The ones that /resource new of the server makes, as they come.
static void Templates() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   templates: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring bazaar = folder, templates = bazaar + L"\\..\\templates\\";
    const auto read = [](const std::wstring& path) {
        std::string s = FileText(path.c_str());
        for (size_t at = 0; (at = s.find("my-resource", at)) != std::string::npos; at += 5) s.replace(at, 11, "mine2");
        return s;
    };
    for (const bool js : {false, true}) {
        const std::string end = js ? " (JavaScript)" : " (Lua)";
        const auto file = [&](const wchar_t* kind, const wchar_t* name) { return (js ? "//js\n" : "") + read(templates + kind + (js ? L"\\js\\" : L"\\lua\\") + name + (js ? L".js" : L".lua")); };
        Client c(js ? L"templates_js" : L"templates_lua");
        c.Join();
        c.link.language = "es";
        const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n";
        const auto run = [&](const std::string& id, const std::vector<std::string>& code, const std::string& more) {
            const size_t before = c.sent.size();
            c.Start(id, c.offer.Resource(id, code, more));
            return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
        };
        Check(run("mine2", {file(L"empty", L"config"), file(L"empty", L"client")}, ""), "templates: the empty one starts" + end);
        c.world.OfferCommand("/mine2");
        c.Step(2);
        c.Event("mine2:hello", mp::Writer().Array(2).Text("Ana").Int(3).Take());
        Check(c.Sent(MessageKind::ClientEvent, "mine2:hello") && c.Until([&] { return c.Said("Hello Ana. There are 3 playing"); }), "templates: it asks, and the answer goes to the chat" + end);
        c.Stop("mine2");
        c.Until([&] { return !c.world.IsRunning("mine2"); });

        c.sent.clear();
        Check(run("mine2", {file(L"page", L"config"), file(L"page", L"client")}, page), "templates: the one with a page starts" + end);
        c.world.OfferCommand("/mine2");
        c.Step(2);
        Check(c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"title\":\"Contador\"") && c.pages.Saw("\"language\":\"es\"") && c.Sent(MessageKind::ClientEvent, "mine2:look"), "templates: it opens, in the language of the player" + end);
        c.Event("mine2:total", mp::Writer().Array(2).Int(12).Text("Leo").Take());
        c.pages.Call("mine2", "add");
        c.Step(2);
        Check(c.pages.Saw("\"total\":12") && c.pages.Saw("\"last\":\"Leo\"") && c.Sent(MessageKind::ClientEvent, "mine2:add"), "templates: what the server says is drawn, and the button asks" + end);
        c.pages.Call("mine2", "close");
        c.Step(2);
        Check(!c.pages.hold.Any() && c.pages.Saw("\"open\":false"), "templates: and it closes" + end);
    }

    Client c(L"templates_phone");
    c.Join();
    c.link.phoneNow.ready = true;
    c.link.phoneNow.room = 14;
    c.link.glass.clear();
    const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n";
    const auto run = [&](const std::string& id, const std::vector<std::string>& code) {
        const size_t before = c.sent.size();
        c.Start(id, c.offer.Resource(id, code, page));
        return c.Until([&] { return c.sent.size() > before && c.Reported(id) >= 0; }) && c.Reported(id) == 0;
    };
    std::vector<std::string> phone, notes;
    for (const wchar_t* n : {L"config.lua", L"texts.lua", L"client.lua"}) phone.push_back(FileText((bazaar + L"\\scarlett-phone\\" + n).c_str()));
    notes = {read(templates + L"phone\\config.lua"), read(templates + L"phone\\texts.lua"), FileText((bazaar + L"\\scarlett-bank\\kit.lua").c_str()), read(templates + L"phone\\client.lua")};
    Check(run("scarlett-phone", phone) && run("mine2", notes), "templates: the application of the phone starts");
    c.Step(3);
    Check(c.link.PhoneNames() == "Notes ", "templates: its icon is in the phone of the game: " + c.link.PhoneNames());
    c.link.phoneNow.open = true;
    c.Step(2);
    c.link.taps = {"scarlett-phone/mine2"};
    c.Step(4);
    Check(c.pages.inPhone && c.pages.hold.resource == "mine2" && c.pages.Saw("\"type\":\"open\"") && c.Sent(MessageKind::ClientEvent, "mine2:page:order"), "templates: touched, its page is in the screen of the phone and asks the server");
}

// ---------------------------------------------------------------- what the resources of FiveM and VI-MP ask for besides the game

static void Compat() {
    Client c(L"compat");
    c.Join();
    c.Player(4, "ana", "Ana");
    c.link.language = "es";
    c.link.around = {Seen{c.link.me, 11, 1, 2, 3}, Seen{c.link.other, 11, 50, 0, 0}, Seen{c.link.car, 0, 5, 0, 0}};
    c.link.objects = {Seen{NativeHandle{9, 1}, 3, 0, 0, 0}};
    c.Convar("speed", "1");
    Check(c.Run("around", R"LUA(
        print('names', GetGameName(), IsVimp(), IsScarlett(), GetPlayerLanguage(), IsPauseMenuActive(), GetCurrentServerEndpoint(), NetworkIsPlayerConnected(4), NetworkIsPlayerConnected(9))
        print('near', #GetEntitiesInRadius(0, 0, 0, 10.0, 1), #GetEntitiesInRadius(0, 0, 0, 10.0, 2), #GetGamePool('CPed'), #GetGamePool('CVehicle'), #GetGamePool('CObject'))
        local search, first = FindFirstVehicle()
        print('find', first == GetGamePool('CVehicle')[1], FindNextVehicle(search)) EndFindVehicle(search)
        AddConvarChangeListener('sp*', function(name) print('changed', name, GetConvarInt(name, 0)) end)
        local ball = CreateColshapeSphere(0.0, 0.0, 0.0, 10.0)
        AddEventHandler('onColshapeEnter', function(e, s) print('enter', e == PlayerPedId(), s == ball) end)
        AddEventHandler('onColshapeExit', function(e, s) print('exit', e == PlayerPedId(), s == ball) end)
        print('pointer', Citizen.PointerValueEntity() ~= nil)
    )LUA") && c.Said("names\tfivem\tfalse\ttrue\tes\tfalse\tserver-1\ttrue\tfalse") && c.Said("near\t1\t1\t2\t1\t1") && c.Said("find\ttrue\tfalse"), "compat: what is around, and the names");
    // The helpers of FiveM that are made with what this game has.
    c.link.play = [](const std::string& n, const Cells& cells, uint64_t* ret) {
        const auto f = [&](int i, float v) { uint32_t b; std::memcpy(&b, &v, 4); ret[i / 2] |= uint64_t(b) << (i % 2 * 32); };
        if (n == "GetEntityForwardVector") { f(0, 0.6f); f(1, 0.8f); return true; }
        if (n == "GetVehicleBodyHealth" || n == "GetVehicleEngineHealth") { f(0, 0.5f); return true; }  // it counts to 1, and FiveM to 1000
        if (n == "GetVehicleWheelCount" || n == "GetPlayerWantedLevel") { ret[0] = 4; return true; }
        if (n == "DoesEntityExist") { ret[0] = cells.at[0] != 0; return true; }
        if (n == "GetEntityCoords") { f(0, 5.0f); return true; }
        return false;
    };
    Check(c.Run("helpers", R"LUA(
        print('far', GetDistanceBetweenCoords(0, 0, 0, 3, 4, 12, true), GetDistanceBetweenCoords(vector3(0, 0, 0), vector3(3, 4, 12)), Vdist(vector3(0, 0, 0), 3, 4, 0), Vdist2(0, 0, 0, 3, 4, 0))
        local low, high = 9, 0
        for i = 1, 300 do local n = GetRandomIntInRange(2, 5) low, high = math.min(low, n), math.max(high, n) end
        local f = GetRandomFloatInRange(0.5, 0.75)
        print('dice', low, high, f >= 0.5 and f <= 0.75)
        local at = GetOffsetFromCoordAndHeadingInWorldCoords(vector3(10.0, 0.0, 5.0), 90.0, 0.0, 2.0, 1.0)
        print('offset', math.floor(at.x + 0.5), math.floor(at.y + 0.5), at.z, math.floor(GetAngleBetween_2dVectors(1, 0, 0, 1) + 0.5), GetEntityForwardX(PlayerPedId()) > 0.59)
        local car = GetGamePool('CVehicle')[1]
        DecorRegister('fuel', 1) DecorRegister('mine', 2)
        print('note', DecorExistOn(car, 'fuel'), DecorSetFloat(car, 'fuel', 7), DecorGetFloat(car, 'fuel'), DecorExistOn(car, 'fuel'), DecorSetBool(car, 'mine', false), DecorExistOn(car, 'mine'), DecorGetBool(car, 'mine'), DecorRemove(car, 'fuel'), DecorGetInt(car, 'fuel'), DecorIsRegisteredAsType('mine', 2), DecorSetInt(0, 'fuel', 1))
        print('around', IsAnyVehicleNearPoint(0, 0, 0, 10.0), IsAnyVehicleNearPoint(0, 0, 0, 1.0), GetRandomVehicleInSphere(vector3(0, 0, 0), 10.0, 0, 0) == car, IsAnyPedNearPoint(900, 0, 0, 5.0), GetNumberOfPlayers())
        print('box', IsEntityInAngledArea(car, -10.0, 0.0, -1.0, 10.0, 0.0, 1.0, 2.0), IsEntityInAngledArea(car, vector3(-10.0, 3.0, -1.0), vector3(10.0, 3.0, 1.0), 2.0))
        print('car', IsVehicleDamaged(car), GetVehicleNumberOfWheels(car), IsVehicleDamaged(0), SetVehicleDoorsLockedForAllPlayers(car, true))
        local n = 0
        local timer = SetInterval(function() n = n + 1 end, 0)
        local never = SetInterval(function() print('never') end, 0) ClearInterval(never)
        CreateThread(function()
            while n < 3 do Wait(0) end
            ClearInterval(timer) local before = n Wait(20)
            print('every', n == before)
        end)
        RegisterNUICallbackType('old') AddEventHandler('__cfx_nui:old', function(data, cb) end)
        print('idle', HasWeaponAssetLoaded(1), HasSoundFinished(1), GetVehicleHandlingFloat(car, 'a', 'b'), IsGameEnhancedVersion(), GetCurrentLanguage(), GetStateBagKeys('global')[1])
        LocalPlayer.state.job = 'taxi'
        print('keys', #GetStateBagKeys(('player:%d'):format(GetPlayerServerId(PlayerId()))), LocalPlayer.private.code, pcall(function() LocalPlayer.private.code = 1 end))
    )LUA"), "helpers: it runs");
    Check(c.Said("far\t13.0\t5.0\t5.0\t25") && c.Said("dice\t2\t4\ttrue") && c.Said("offset\t8\t0\t6.0\t90\ttrue"), "helpers: how far, dice and what is ahead");
    Check(c.Said("note\tfalse\ttrue\t7.0\ttrue\ttrue\ttrue\tfalse\ttrue\t0\ttrue\tfalse"), "helpers: notes on an entity");
    Check(c.Said("around\ttrue\tfalse\ttrue\tfalse\t") && c.Said("box\ttrue\tfalse") && c.Said("car\ttrue\t4\tfalse"), "helpers: what is around");
    Check(c.Said("idle\ttrue\ttrue\t0.0\tfalse\t4\tnil") && c.Said("keys\t1\tnil\tfalse\t"), "helpers: what does nothing answers, and what is private is not written here");
    Check(c.Until([&] { return c.Said("every\ttrue"); }) && !c.Said("never"), "helpers: again and again, until it is told to stop");
    c.link.play = nullptr;
    c.Convar("speed", "7");
    c.Convar("other", "7");
    Check(c.Said("changed\tspeed\t7") && !c.Said("changed\tother") && c.Until([&] { return c.Said("enter\ttrue\ttrue"); }), "compat: a setting that changes, and a zone that somebody enters");
    c.link.around[0].x = 90;
    Check(c.Until([&] { return c.Said("exit\ttrue\ttrue"); }) && c.Said("pointer\ttrue"), "compat: and leaves");

    // Callbacks: both ways, with the events of always.
    Check(c.Run("calls", R"LUA(
        RegisterClientCallback('mode', function(a) Wait(10) return a .. '!', nil end)
        CreateThread(function() local r = table.pack(TriggerServerCallbackAwait('money', 5)) print('money', r.n, r[1], r[2]) end)
        CreateThread(function() print('late', TriggerServerCallbackAwait({ name = 'nobody', timeout = 50 })) end)
    )LUA"), "compat: a resource with callbacks");
    c.Step(3);
    const Message* asked = c.Sent(MessageKind::ClientEvent, "__scarlett_ask:calls");
    bool ok = asked != nullptr;
    int64_t ticket = 0;
    for (const Message& m : c.sent) if (m.name == "__scarlett_ask:calls") { mp::Reader a(m.data); a.Array(); if (a.Text() == "money") { ticket = a.Int(); ok = a.Int() == 5; } }
    c.Event("__scarlett_reply:calls", mp::Writer().Array(4).Int(ticket).Text("ok").Nil().Int(250).Take());
    c.Event("__scarlett_ask:calls", mp::Writer().Array(3).Text("mode").Int(77).Text("hi").Take());
    Check(ok && c.Until([&] { return c.Said("money\t2\tnil\t250") && c.Said("late\tnil\ttimeout") && c.Sent(MessageKind::ClientEvent, "__scarlett_reply:calls") != nullptr; }), "compat: asks the server and waits, with its limit");
    const Message* reply = c.Sent(MessageKind::ClientEvent, "__scarlett_reply:calls");
    Check(reply && reply->data == mp::Writer().Array(4).Int(77).Text("ok").Text("hi!").Nil().Take(), "compat: answers what the server asks, with its last nil");

    // Things that take the game a while.
    Check(c.Run("maker", R"LUA(
        print('outside', pcall(table.sort, { 1, 2 }, function() return CreateVehicle(0xE35F4C932B2E9C3F, 1, 2, 3, 90.0) end))
        CreateThread(function()
            local car = CreateVehicle(0xE35F4C932B2E9C3F, vector3(1, 2, 3), 90.0, true, false)
            print('car', car ~= 0, GiveWeaponToPed(car, 'WEAPON_X', 5))
            print('plate', GetVehicleNumberPlateText(car), SetVehicleNumberPlateText(car, 'abc 1234567'), GetVehicleNumberPlateText(car), SetVehicleNumberPlateText(car, 'a-b'))
            print('refused', CreateObject(0xBAD000000000, 1, 2, 3))
            print('name', GetModelKey('prop_am_rub_litter_33a') == 0xB9523A38520D, CreateObject(12345, 1, 2, 3) == 0)
            local who = CreatePed(4, '0x1111000011110000', 1.0, 2.0, 3.0, 180.0)
            print('armed', GiveWeaponToPed(who, 77, nil, false, true), GiveWeaponToPed(PlayerPedId(), 78, 30))
            CreateVehicle(0xE35F4C932B2E9C3F, 0, 0, 0)
        end)
    )LUA") && c.Until([&] { return c.link.orders.size() == 4 && c.link.armed == "1 78 30"; }), "compat: a script makes a car, an object and somebody");
    c.link.wait = 1000000;
    const auto& o = c.link.orders;
    Check(c.Said("outside\tfalse") && c.Said("call it inside a thread") && o.size() == 4 && o[0].kind == SpawnKind::Vehicle && o[0].shared && std::fabs(o[0].heading - 1.5708f) < 0.001f && o[0].z == 3 && !o[3].shared && std::fabs(o[2].heading - 3.14159f) < 0.001f,
          "compat: only inside a thread, with the heading of its dialect, and shared only when it says so");
    Check(c.Said("car\ttrue\tfalse\tnot allowed") && c.Said("refused\t0") && c.Said("the game refused it") && c.Said("name\ttrue\ttrue") && o[1].model == 0xBAD000000000ull && c.Said("armed\ttrue\ttrue"), "compat: what is refused says why");
    c.link.play = [](const std::string& n, const Cells&, uint64_t* ret) { if (n != "DoesEntityExist") return false; ret[0] = 1; return true; };
    Check(c.Run("plates", "CreateThread(function() local car = GetGamePool('CVehicle')[1] print('plate', GetVehicleNumberPlateText(car), SetVehicleNumberPlateText(car, 'abc 1234567'), GetVehicleNumberPlateText(car), SetVehicleNumberPlateText(car, 'a-b')) end)") &&
          c.Until([&] { return c.Said("plate\tEN4  76T\ttrue\tABC 1234\tfalse"); }) && c.Sent(MessageKind::ClientBagSet, "entity:77"), "compat: the plate is a state that everybody knows");
    c.link.play = nullptr;
    c.Stop("maker");
    c.Step(2);
    Check(c.link.unmade.size() == 2 && c.link.dropped.size() == 1 && c.link.dropped[0] == 4, "compat: what it made goes with it, also what was on its way");

    // The body of the player.
    c.link.sticks = {0.5, -1, 0, 0};
    c.link.worn = {0x200000001ull, 0x5ull, 0x6ull};
    Check(c.Run("looks", R"LUA(
        print('model', GetPlayerModelChangeState(), SetPlayerModel(PlayerId(), '0x2222000022220000'), GetPlayerModelChangeState(), SetPlayerModel(4, 0x2222000022220000))
        local worn = GetPlayerOutfit() print('worn', #worn, worn[1].hash, worn[1].variant)
        print('all', SetPlayerOutfit({ 1, '0x10', 0 }, { 3 }), SetPlayerOutfit({ 1 }))
        CreateThread(function() Wait(1100) print('piece', SetPlayerOutfitPiece(9, 2)) Wait(300) print('without', SetPlayerOutfitPiece(5, nil, true)) Wait(1100) print('not', SetPlayerOutfitPiece(99, 0, true)) end)
    )LUA") && c.Said("model\t0\ttrue\t1\tfalse") && c.link.wantModel == 0x2222000022220000ull && c.Said("worn\t3\t1\t2") && c.Said("all\ttrue\tfalse\tbusy") && c.link.wearing == std::vector<uint64_t>({0x300000001ull, 0x10ull}) && c.link.whole,
          "compat: the model and the clothes of the player");
    ok = c.Until([&] { return c.Said("piece\ttrue"); }) && !c.link.whole && c.link.wearing == std::vector<uint64_t>({0x200000009ull});
    Check(ok && c.Until([&] { return c.Said("not\tfalse\tnot worn"); }) && c.link.whole && c.link.wearing == std::vector<uint64_t>({0x200000001ull, 0x6ull}), "compat: one piece on and one off");

    // The pad, and a function by its number.
    c.Run("pad", "print('pad', GetGamepadAxes()) print('number', pcall(function() return N_0xE2DA35F466854298 ~= nil, N_0x1234 == nil end))");
    Check(c.Said("pad\t0.5\t-1.0\t0.0\t0.0") && c.Said("number\ttrue\ttrue\ttrue"), "compat: the sticks of the pad, and a function by its number");
    c.link.sticks.clear();

    // Drawing.
    const int before = c.link.draws;
    Check(c.Run("draws", R"LUA(
        local on = true
        CreateThread(function() while on do DrawVimpRect(10, 20, 30, 40, 0x112233, 0.5) DrawVimpPlate(0, 0, 100, 20, 0xFFFFFF) DrawVimpText('Hola', 1900, 5, 20, 'plain', 0xFFFFFF, 1, 2) Wait(0) end end)
        RegisterCommand('off', function() on = false end)
        RegisterCommand('many', function() print('many', pcall(function() for _ = 1, 300 do DrawVimpRect(0, 0, 1, 1, 0) end end)) end)
        print('width', MeasureVimpText('iiii', 20, 'plain') < MeasureVimpText('MMMM', 20, 'plain'), pcall(DrawVimpText, 'x', 0, 0, 20, 'other', 0))
    )LUA") && c.Said("width\ttrue\tfalse") && c.link.shapes.size() == 3 && c.link.shapes[0].alpha == 0.5f && c.link.shapes[2].align == 2 && c.link.draws > before, "compat: draws each frame");
    c.world.OfferCommand("/many");
    c.Step(2);
    Check(c.Said("up to 256 things"), "compat: with a limit in each frame");
    c.world.OfferCommand("/off");
    c.Step(3);
    const int after = c.link.draws;
    c.Step(5);
    Check(c.link.shapes.empty() && c.link.draws == after, "compat: nothing stays when nobody draws");

    // Voice by channels.
    Check(c.Run("radio", R"LUA(
        MumbleSetVoiceChannel(5) MumbleAddVoiceChannelListen(7) MumbleAddVoiceChannelListen(8) MumbleRemoveVoiceChannelListen(8)
        MumbleSetVoiceTarget(1) MumbleAddVoiceTargetChannel(1, 9) MumbleAddVoiceTargetPlayerByServerId(1, 4) MumbleAddVoiceTargetChannel(2, 99)
        MumbleSetVolumeOverrideByServerId(4, 0.5) local mix = CreateAudioSubmix('Radio') SetAudioSubmixEffectRadioFx(mix, 0) MumbleSetSubmixForServerId(4, mix)
        SetControlNormal(0, 249, 1.0) SetControlNormal(0, 24, 1.0) MumbleSetActive(false)
        local v = GetVimpVoiceState() print('voice', v.key, v.mode, v.micLevel, v.muted, v.channel, MumbleGetVoiceChannelFromServerId(3), MumbleGetVoiceChannelFromServerId(4), MumbleIsActive(), NetworkIsVoiceActive())
    )LUA"), "compat: a radio");
    const Bytes lines = mp::Writer().Array(4).Int(5).Array(1).Int(7).Array(1).Int(9).Array(1).Int(4).Take();
    ok = c.Until([&] { const Message* m = c.Sent(MessageKind::ClientEvent, "scarlett:voice"); return m && m->data == lines; });
    Check(ok && c.link.tones["ana"].volume == 0.5f && c.link.tones["ana"].radio && c.link.holds == 1 && !c.link.gate && c.Said("voice\tV\tptt\t0.25\ttrue\t5\t5\t0\tfalse\ttrue"), "compat: the server knows its channels, and how the others sound");
    const size_t sent = c.sent.size();
    c.Step(40);
    Check(c.sent.size() == sent, "compat: and it is only told when something changes");
    c.Stop("radio");
    ok = c.Until([&] { const Message* m = c.Sent(MessageKind::ClientEvent, "scarlett:voice"); return m && m->data == mp::Writer().Array(4).Int(0).Array(0).Array(0).Array(0).Take(); });
    Check(ok && c.link.tones.empty() && c.link.gate, "compat: without the resource the voice is as before");

    // Discord.
    Check(c.Run("one", "SetDiscordAppId('123456789') SetRichPresence('Playing \"x\"', 'Two') SetDiscordRichPresenceAsset('logo') SetDiscordRichPresenceAction(0, 'Join', 'https://example.com') print('bad', pcall(SetDiscordRichPresenceAction, 1, 'x', 'http://x'))") &&
          c.link.presence.text == "Playing \"x\"" && c.link.presence.app == "123456789" && c.Said("bad\tfalse"), "compat: what Discord shows");
    c.Run("two", "SetDiscordAppId('55') SetRichPresence('Second')");
    const bool second = c.link.presence.text == "Second";
    c.Stop("two");
    c.Step(2);
    ok = second && c.link.presence.app == "123456789";
    c.Stop("one");
    c.Step(2);
    Check(ok && !c.link.presence.Shown(), "compat: the last one that speaks is seen, and nothing stays when they stop");
}

// ---------------------------------------------------------------- what the resources of FiveM ask of GTA V

static const Shape* TextNamed(const std::vector<Shape>& all, const std::string& text) {
    for (const Shape& s : all) if (s.kind == Shape::Text && s.text == text) return &s;
    return nullptr;
}

/// The names of the weather, and what the resources of FiveM do with them.
/// The plate, the lock with keys and the fuel of a vehicle, whoever it is that moves it.
static void Cars() {
    Client c(L"cars");
    c.Join();
    c.link.play = [](const std::string& n, const Cells&, uint64_t* ret) { if (n != "DoesEntityExist") return false; ret[0] = 1; return true; };
    const auto lock = [&](bool closed, std::vector<int64_t> keys) {
        mp::Writer w;
        w.Map(2).Text("closed").Bool(closed).Text("keys").Array(keys.size());
        for (const int64_t k : keys) w.Int(k);
        c.Bag("entity:77", "scarlett:lock", w.Take());
        for (int i = 0; i < 40; ++i) c.Step();
    };
    c.Bag("entity:77", "scarlett:plate", mp::Writer().Text("LS 42").Take());
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.plate == "LS 42" && c.link.lock == -1, "cars: the plate that the server gave is written on the vehicle");
    lock(true, {900, 901});
    Check(c.link.lock == 1, "cars: shut for whoever does not have its key");
    lock(true, {900, 3});
    Check(c.link.lock == 0, "cars: and open for who has it");
    lock(true, {});
    Check(c.link.lock == 1, "cars: shut for everybody");
    c.Bag("entity:77", "scarlett:lock", mp::Writer().Nil().Take());
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.lock == 0, "cars: open again when the lock goes away");
    lock(true, {});
    c.link.parts = false;
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.lock == 0, "cars: and with that part off, what was shut is open");
    c.link.parts = true;
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.lock == 1, "cars: and shut again with it on");
    c.Bag("entity:77", "scarlett:plate", mp::Writer().Int(42).Take());
    c.link.plate.clear();
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.plate.empty() && c.link.lock == 1, "cars: a plate that makes no sense is not written, and the rest goes on");
    c.link.lock = -1;
    c.Bag("entity:77", "scarlett:lock", mp::Writer().Text("closed").Take());
    for (int i = 0; i < 40; ++i) c.Step();
    Check(c.link.lock != 1, "cars: a lock that makes no sense shuts nothing");
    Check(c.Run("fuel", "CreateThread(function() local car = NetworkGetEntityFromNetworkId(77) print('fuel', GetVehicleFuelLevel(car), SetVehicleFuelLevel(car, 80.0), GetVehicleFuelLevel(car), GetVehicleFuelLevel(0)) end)") &&
          c.Until([&] { return c.Said("fuel\t25.0\tnil\t80.0\t0.0"); }), "cars: its fuel is read and given, from 0 to 100");
}

/// How many stars there may be where this player is, and that the server is told when they are arrested.
static void Police() {
    Client c(L"police");
    c.Join();
    double x = 0;
    c.link.play = [&](const std::string& n, const Cells&, uint64_t* ret) { if (n == "GetEntityCoords") { ret[0] = Two(float(x), 0); ret[1] = detail::FloatCell(30); } return true; };
    const auto wait = [&] { c.Step(40); return c.link.mostStars; };
    Check(wait() == 6, "police: nobody said anything, and there are the six stars of the game");
    c.Bag("global", "scarlett:maxStars", mp::Writer().Int(4).Take());
    Check(wait() == 4, "police: the most that the server lets everybody have");
    c.Bag("player:3", "scarlett:maxStars", mp::Writer().Int(2).Take());
    c.Bag("player:4", "scarlett:maxStars", mp::Writer().Int(0).Take());
    Check(wait() == 2, "police: and the one of this player, when it is lower");
    c.Bag("global", "scarlett:policeAreas", mp::Writer().Array(2).Array(5).Number(500).Number(0).Number(30).Number(100).Int(0).Array(5).Number(0).Number(0).Number(0).Number(50).Int(5).Take());
    Check(wait() == 2, "police: an area does not give more");
    x = 450;
    Check(wait() == 0, "police: inside of an area without police there are none");
    x = 650;
    Check(wait() == 2, "police: and outside of it there are again");
    c.Bag("global", "scarlett:policeAreas", mp::Writer().Text("here").Take());
    Check(wait() == 2, "police: areas that make no sense change nothing");

    Check(!c.Sent(MessageKind::ClientEvent, "scarlett:arrested"), "police: nobody was arrested");
    c.link.arrest = 3;
    wait();
    const Message* told = c.Sent(MessageKind::ClientEvent, "scarlett:arrested");
    Check(told && told->data == mp::Writer().Array(1).Int(3).Take(), "police: the server is told of an arrest, with the stars that there were");

    c.Event("scarlett:order", mp::Writer().Array(4).Text("SetPlayerWantedLevel").Int(3).Int(5).Bool(false).Take());
    c.Step(2);
    Check(c.link.wantStars == 5, "police: the server gives stars");
    Check(c.Run("calm", "ClearPlayerWantedLevel(PlayerId()) SetPlayerWantedLevel(99, 4, false)") && c.link.wantStars == 0, "police: a resource takes them away, and does not give them to another player");
    c.world.OnNewSession("server-2");
    Check(wait() == 6, "police: what a server said does not go to the next one");
}

/// The shops of the game: closed or open, what things cost, and what the player eats.
static void Shops() {
    Client c(L"shops");
    c.Join();
    const auto wait = [&] { c.Step(60); };
    wait();
    Check(!c.link.shopsClosed && c.link.shopPrices.empty() && c.link.systems.empty(), "shops: nobody said anything, and they are as the game has them");
    c.Bag("player:3", "scarlett:shopsClosed", mp::Writer().Bool(true).Take());
    c.Bag("global", "scarlett:shopPrices", mp::Writer().Array(4).Int(0x1A2B3C4D).Int(150).Int(0xFFFFFFFF).Int(0).Take());
    wait();
    Check(c.link.shopsClosed && c.link.shopPrices == std::map<uint32_t, uint32_t>{{0x1A2B3C4D, 150}, {0xFFFFFFFF, 0}}, "shops: closed for this player, and what the server says that things cost");
    c.Bag("global", "scarlett:worldSystems", mp::Writer().Array(4).Int(7).Bool(false).Int(8).Bool(true).Take());
    c.Bag("player:3", "scarlett:worldSystems", mp::Writer().Array(2).Int(7).Bool(true).Take());
    wait();
    Check(c.link.systems == std::map<uint32_t, bool>{{7, true}, {8, true}}, "shops: the systems of the game, and what is said of one player counts more");
    c.Bag("global", "scarlett:shopPrices", mp::Writer().Text("cheap").Take());
    c.Bag("player:3", "scarlett:shopsClosed", mp::Writer().Nil().Take());
    wait();
    Check(!c.link.shopsClosed && c.link.shopPrices.empty() && c.link.systems.size() == 2, "shops: open again, and prices that make no sense are none");

    Check(c.Run("prices", "print('price', ScarlettGetShopPrice('1a2b3c4d'), ScarlettGetShopPrice('0x1A2B3C4D'), ScarlettGetShopPrice(0x1A2B3C4D), ScarlettGetShopPrice('hat')) local all = ScarlettFindShopItems(45) print('found', #all, all[1], all[2], #ScarlettFindShopItems(46), #ScarlettFindShopItems(-1))") &&
          c.Said("price\t45\t45\t45\tnil") && c.Said("found\t2\t1a2b3c4d\t000000ab\t0\t0"), "shops: a resource asks what a thing costs, and which ones cost that");
    Check(c.Run("meals", "AddEventHandler('scarlett:itemConsumed', function(kind, item) print('ate', kind, item) end)"), "shops: a resource that waits for a meal");
    c.link.eaten = {{"food", 0xAB}, {"drink", 2}};
    c.Step(2);
    const Message* told = c.Sent(MessageKind::ClientEvent, "scarlett:itemConsumed");
    Check(c.Said("ate\tfood\t000000ab") && c.Said("ate\tdrink\t00000002") && told && told->data == mp::Writer().Array(2).Text("drink").Text("00000002").Take(), "shops: the resources and the server are told of each bite");
    c.Bag("global", "scarlett:shopsClosed", mp::Writer().Bool(true).Take());
    wait();
    c.world.OnNewSession("server-2");
    wait();
    Check(!c.link.shopsClosed && c.link.systems.empty(), "shops: what a server said does not go to the next one");
}

/// Each dimension with its own traffic, people and police.
static void Populations() {
    Client c(L"population");
    c.Join();
    const auto is = [&](float traffic, float people, float police) { c.Step(40); return c.link.population == std::vector<float>{traffic, people, police}; };
    Check(is(-1, -1, -1) && c.link.mostStars == 6, "population: nobody said anything, and it is what the server says for everybody");
    c.Bag("global", "scarlett:population:7", mp::Writer().Array(3).Number(0).Number(0.25).Int(0).Take());
    Check(is(-1, -1, -1), "population: what is said of another dimension is not for this player");
    c.Bag("player:3", "scarlett:bucket", mp::Writer().Int(7).Take());
    Check(is(0, 0.25f, 0) && c.link.mostStars == 0, "population: in that one there is no traffic, few people, and no police or stars");
    c.link.populates = false;
    c.Step(80);
    Check(c.link.mostStars == 6, "population: with that part off, the stars are as always");
    c.link.populates = true;
    c.Bag("global", "scarlett:population:7", mp::Writer().Array(3).Number(0).Text("x").Int(0).Take());
    Check(is(-1, -1, -1), "population: what is not understood changes nothing");
    c.Bag("global", "scarlett:population", mp::Writer().Array(3).Number(0.5).Number(-1).Int(1).Take());
    c.Bag("player:3", "scarlett:bucket", mp::Writer().Nil().Take());
    Check(is(0.5f, -1, 1) && c.link.mostStars == 6, "population: and back in the first one, what is said of it");

    // The player is at (10, 20, 30) of the made up game.
    c.link.play = [](const std::string& name, const Cells&, uint64_t* ret) {
        if (name != "GetEntityCoords") return false;
        const float at[3] = {10, 20, 30};
        std::memcpy(ret, at, 8); std::memcpy(ret + 1, at + 2, 4);
        return true;
    };
    const auto area = [](mp::Writer& w, int64_t in, double x, double metres, double cars, double people) { w.Array(7).Int(in).Number(x).Number(20).Number(30).Number(metres).Number(cars).Number(people); };
    mp::Writer w;
    w.Array(3);
    area(w, 0, 10, 200, 0, -1); area(w, 7, 10, 200, 0, 0); area(w, 0, 900, 50, 0, 0);
    c.Bag("global", "scarlett:populationAreas", w.Take());
    Check(is(0, -1, 1) && c.link.areas.size() == 2 && c.link.areas[1].x == 900, "areas: the ones of this dimension, and in the middle of one there is the traffic that it says");
    Check(c.Run("closed", "local z = AddPopMultiplierSphere(10.0, 20.0, 30.0, 100.0, 0.25, 1.0, false, true) print('zone', z > 0, DoesPopMultiplierSphereExist(z)) "
                          "RegisterCommand('open', function() RemovePopMultiplierSphere(z, false) print('zone', DoesPopMultiplierSphereExist(z), DoesPopMultiplierSphereExist(nil)) end)", "meta scarlett_dialect fivem\n") && c.Said("zone\ttrue\ttrue"),
          "areas: a resource of FiveM makes one of its own");
    Check(is(0, 0.25f, 1) && c.link.areas.size() == 3, "areas: and it counts with the ones of the server");
    c.world.OfferCommand("/open");
    Check(is(0, -1, 1) && c.link.areas.size() == 2 && c.Said("zone\tfalse\tfalse"), "areas: until it takes it away");
    c.Bag("global", "scarlett:populationAreas", mp::Writer().Array(1).Array(2).Int(0).Int(5).Take());
    Check(is(0.5f, -1, 1) && c.link.areas.empty(), "areas: a list that is not understood is no list");
}

/// The streets of the game for the scripts: FiveM's names, and the ones of Scarlett.
static void StreetsForScripts() {
    Client c(L"streets");
    c.Join();
    c.link.road = {{100, 200, 5, 11, 20}, {150, 200, 5, 12, 60}, {190, 200, 5, 99, 100}, {200, 200, 5, 13, 110}};
    c.link.words = {{7, "Ocean Drive"}, {detail::Joaat("HELLO_GAME"), "Hi"}};
    bool taken = false, seen = false;
    c.link.play = [&](const std::string& name, const Cells& cells, uint64_t* ret) {
        if (name == "IsPositionOccupied") { ret[0] = taken; return true; }
        if (name == "IsSphereVisible") { ret[0] = seen; return true; }
        if (name != "GetStreetNameAtCoord") return false;
        uint32_t street = 7, other = 8;
        std::memcpy(reinterpret_cast<void*>(cells.at[2]), &street, 4); std::memcpy(reinterpret_cast<void*>(cells.at[3]), &other, 4);
        return true;
    };
    Check(c.Run("road", "local ok, at, turn = GetClosestVehicleNodeWithHeading(80.0, 200.0, 5.0, 1, 3.0, 0) print('first', ok, at.x, turn) "
                        "local b, second = GetNthClosestVehicleNode(80.0, 200.0, 5.0, 2, 0, 0, 0) print('second', b, second.x) "
                        "local d, p, h, lanes = GetNthClosestVehicleNodeWithHeading(vector3(80.0, 200.0, 5.0), 0, 9, 3.0, 2.5) print('lanes', d, p.x, h, lanes) "
                        "local id = GetNthClosestVehicleNodeId(80.0, 200.0, 5.0, 2, 1, 0, 0) print('id', id, GetVehicleNodePosition(id).x) "
                        "local r, any, which = GetRandomVehicleNode(80.0, 200.0, 5.0, 70.0, false, false, false) print('random', r, any.x < 151.0, which == 11 or which == 12) "
                        "print('name', GetStreetNameFromHashKey(GetStreetNameAtCoord(1.0, 2.0, 3.0)), GetStreetNameFromHashKey(8) == '', GetLabelText('HELLO_GAME'), GetLabelText('NOTHING')) "
                        "local s, x = ScarlettGetStreet(1.0, 2.0, 3.0) print('street', s, x)",
                "meta scarlett_dialect fivem\n") && c.Said("first\ttrue\t100.0\t270.0") && c.Said("second\ttrue\t150.0") && c.Said("lanes\ttrue\t100.0\t270.0\t3") && c.Said("id\t12\t150.0") && c.Said("random\ttrue\ttrue\ttrue"),
          "streets: the nearest point, the next one, its way and its number");
    Check(c.Said("name\tOcean Drive\ttrue\tHi\tNULL") && c.Said("street\tOcean Drive\tnil"), "streets: what each one is called, in the words of the game");
    Check(c.Run("spot", "RegisterCommand('spot', function() local at, turn, hidden = ScarlettFindStreetSpot(80.0, 200.0, 5.0) print('spot', at and at.x > 101.0 and at.x ~= 190.0, hidden) end) print('wrong', pcall(ScarlettFindStreetSpot, 1.0, 2.0, 3.0, 90.0, 10.0))") && c.Said("wrong\tfalse"),
          "streets: a distance that ends before it begins is refused");
    const auto spot = [&](const char* said) { c.link.log.clear(); c.world.OfferCommand("/spot"); c.Step(4); return c.Said(said); };
    Check(spot("spot\ttrue\ttrue"), "streets: a free place far enough, where the player does not see it, and with a way");
    seen = true;
    Check(spot("spot\ttrue\tfalse"), "streets: one in sight when there is no other");
    taken = true;
    Check(spot("spot\tnil\tnil"), "streets: none when all of them are taken");
    c.link.road.clear();
    Check(c.Run("none", "local ok, at, turn = GetClosestVehicleNodeWithHeading(80.0, 200.0, 5.0, 1, 3.0, 0) print('none', ok, at.x, turn)") && c.Said("none\tfalse\t0.0\t0.0"), "streets: where none is loaded, it says so");
}

static void PlacedThings() {
    Client c(L"placed");
    c.link.wait = 1;
    std::vector<std::pair<std::string, std::vector<uint64_t>>> asked;
    bool held = false;
    uint64_t burning = 0;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        asked.emplace_back(n, std::vector<uint64_t>(in.at, in.at + in.count));
        ret[0] = ret[1] = 0;
        if (n == "GetEntityCoords") { const float at[4] = {100, 200, 30, 0}; std::memcpy(ret, at, 16); }
        else if (n == "IsEntityAttachedToEntity") ret[0] = held;
        else if (n == "GetPedBoneIndex") ret[0] = 41;
        else if (n == "GetEntityBoneIndexByName") ret[0] = uint64_t(int64_t(-1));
        else if (n == "AttachEntityToEntity") held = true;
        else if (n == "GetNumberOfFiresInRange") ret[0] = burning;
        else if (n == "DoesEntityExist" || n == "IsModelInCdimage") ret[0] = 1;
        return true;
    };
    const auto times = [&](const char* name) { return std::count_if(asked.begin(), asked.end(), [&](const auto& a) { return a.first == name; }); };
    c.Join();
    const auto one = [](mp::Writer& w, int id, bool person, double x, double y, double sight, const char* does = "", const char* clip = "", bool solid = true) {
        w.Array(13).Int(id).Bool(person).Int(0x1234).Number(x).Number(y).Number(30).Number(0).Number(0).Number(90).Bool(solid).Number(sight).Text(does).Text(clip);
    };
    mp::Writer street;
    street.Array(5);
    one(street, 1, false, 110, 200, 120, "", "", false);
    one(street, 2, true, 105, 200, 80, "WORLD_COOK");
    one(street, 3, true, 106, 200, 80, "guards", "idle");
    one(street, 4, false, 120, 220, 10);  // that one is only seen from ten metres
    one(street, 5, false, 110, 230, 120);
    const mp::Bytes all = street.Take();
    c.Bag("global", "scarlett:placed:0:0:1", all);
    c.Bag("global", "scarlett:placed:2:0:1", all);
    c.Step(80);
    std::vector<float> places;
    for (const SpawnOrder& o : c.link.orders) places.push_back(o.x);
    Check(places == std::vector<float>{110, 105, 106, 110} && c.link.orders[1].kind == SpawnKind::Ped && c.link.orders[0].kind == SpawnKind::Object && std::abs(c.link.orders[0].heading - 1.5708f) < 0.001f,
          "placed: what is near is made, and what is far or in another dimension is not");
    Check(times("FreezeEntityPosition") == 4 && times("SetEntityInvincible") == 2 && times("SetEntityCollision") == 1 && times("TaskStartScenarioInPlaceHash") == 1 && c.link.clips.size() == 1 && c.link.clips[0].second.again,
          "placed: nothing of it moves, the people do what they were told, and one thing can be walked through");
    c.Step(200);
    Check(c.link.orders.size() == 4 && c.link.unmade.empty() && times("TaskStartScenarioInPlaceHash") == 1, "placed: and it is left alone");
    Check(c.Run("links", R"LUA(
        local it = ScarlettPlacedEntity(1)
        print('linked', it ~= 0, ScarlettPlacedId(it), ScarlettPlacedEntity(4), ScarlettPlacedId(PlayerPedId()))
    )LUA") && c.Said("linked\ttrue\t1\t0\t0"), "placed: a resource of the player knows which one is which");
    // The same person is told to do something else: a scene by its number, and the hands up.
    const auto acts = [&](const char* does) {
        mp::Writer w;
        w.Array(5);
        one(w, 1, false, 110, 200, 120, "", "", false);
        one(w, 2, true, 105, 200, 80, does);
        one(w, 3, true, 106, 200, 80, "guards", "idle");
        one(w, 4, false, 120, 220, 10);
        one(w, 5, false, 110, 230, 120);
        c.Bag("global", "scarlett:placed:0:0:1", w.Take());
        c.Step(80);
    };
    acts("0x087CD49C");
    const auto scene = std::find_if(asked.rbegin(), asked.rend(), [](const auto& a) { return a.first == "TaskStartScenarioInPlaceHash"; });
    Check(c.link.orders.size() == 4 && c.link.unmade.empty() && times("ClearPedTasks") == 1 && times("TaskStartScenarioInPlaceHash") == 2 && scene->second.size() > 2 && uint32_t(scene->second[2]) == 0x087CD49Cu,
          "placed: who does something else is not made again");
    acts("hands");
    Check(c.link.orders.size() == 4 && times("TaskHandsUp") == 1 && times("TaskStartScenarioInPlaceHash") == 2, "placed: and puts their hands up");
    acts("");
    Check(c.link.orders.size() == 4 && times("ClearPedTasks") == 3 && times("TaskHandsUp") == 1 && times("SetEntityCoordsNoOffset") == 2, "placed: or nothing, where they were put");
    mp::Writer less;
    less.Array(1);
    one(less, 1, false, 111, 200, 120);
    c.Bag("global", "scarlett:placed:0:0:1", less.Take());
    c.Step(80);
    Check(c.link.unmade.size() == 4 && c.link.orders.size() == 5 && c.link.orders.back().x == 111, "placed: what the server moved is made again, and the rest goes away");

    c.Bag("player:3", "scarlett:worn", mp::Writer().Array(1).Array(9).Int(8).Int(0x77).Text("57005").Number(0.1).Number(0).Number(0).Number(0).Number(90).Number(0).Take());
    asked.clear();
    c.Step(60);
    const auto hung = std::find_if(asked.begin(), asked.end(), [](const auto& a) { return a.first == "AttachEntityToEntity"; });
    Check(c.link.orders.size() == 6 && times("AttachEntityToEntity") == 1 && hung->second[2] == c.link.me.lo && hung->second[4] == 41, "placed: what a player carries is on that bone of their body");
    held = false;
    c.Step(80);
    Check(times("AttachEntityToEntity") == 2 && c.link.orders.size() == 6, "placed: and back there if the game let go of it");
    c.Bag("entity:77", "scarlett:worn", mp::Writer().Array(1).Array(9).Int(9).Int(0x77).Text("boot").Number(0).Number(-1).Number(0.5).Number(0).Number(0).Number(0).Take());
    held = false;
    c.Step(60);
    Check(c.link.orders.size() == 7 && times("GetEntityBoneIndexByName") >= 1, "placed: a vehicle carries things too");
    c.Bag("player:3", "scarlett:worn", mp::Writer().Nil().Take());
    c.Step(80);
    Check(c.link.unmade.size() == 5, "placed: and when it is taken from them, it goes away");

    c.Bag("entity:77", "scarlett:worn", mp::Writer().Nil().Take());
    c.Step(40);
    // What the resources of a player hang from their own body: the others are told, and it is made in each game.
    c.sent.clear();
    held = false;
    const auto shared = [&] { const Message* last = nullptr; for (const Message& m : c.sent) if (m.kind == MessageKind::ClientBagSet && m.key == "scarlett:held") last = &m; return last ? last->data : mp::Bytes{}; };
    Check(c.Run("prop", R"LUA(
        local box = CreateObject(0x1234567890ABCDEF, 100.0, 200.0, 30.0, true, true, false)
        AttachEntityToEntity(box, PlayerPedId(), GetPedBoneIndex(PlayerPedId(), 57005), 0.1, 0.0, 0.0, 0.0, 90.0, 0.0, true, true, false, true, 1, true)
        local mine = CreateObject(0x1234567890ABCDEF, 100.0, 200.0, 30.0, false, true, false)
        AttachEntityToEntity(mine, PlayerPedId(), 3, 0.1, 0.0, 0.0, 0.0, 90.0, 0.0, true, true, false, true, 1, true)
    )LUA"), "placed: a resource hangs things from its player");
    c.Step(80);
    const mp::Bytes told = mp::Writer().Array(1).Array(8).Int(0x1234567890ABCDEF).Text("22798").Number(0.1).Number(0).Number(0).Number(0).Number(90).Number(0).Take();
    Check(shared() == told, "placed: and the others are told of the one that is for everybody, with the number of the bone");
    held = false;
    c.Step(80);
    Check(shared() == mp::Bytes{mp::kNil}, "placed: and that it is over, when it does not hang any more");
    c.Player(4, "her", "Her");
    size_t was = c.link.orders.size();
    c.Bag("player:4", "scarlett:held", told);
    c.Bag("player:3", "scarlett:held", told);
    asked.clear();
    c.Step(80);
    Check(c.link.orders.size() == was + 1 && times("AttachEntityToEntity") == 1, "placed: what another one hangs from theirs is seen here, and this player's own is not made twice");
    was = c.link.unmade.size();
    c.Bag("player:4", "scarlett:held", mp::Writer().Array(1).Array(8).Int(0x1234567890ABCDEF).Text("0").Number(50).Number(0).Number(0).Number(0).Number(0).Number(0).Take());
    c.Step(80);
    Check(c.link.unmade.size() == was + 1, "placed: but nothing that hangs far from the body");
    c.Bag("player:4", "scarlett:held", mp::Writer().Nil().Take());
    c.Bag("entity:77", "scarlett:worn", mp::Writer().Array(1).Array(9).Int(9).Int(0x77).Text("boot").Number(0).Number(-1).Number(0.5).Number(0).Number(0).Number(0).Take());

    c.link.did.clear();
    c.Bag("global", "scarlett:fires", mp::Writer().Array(2).Array(6).Int(20).Number(101).Number(200).Number(30).Int(5).Bool(true).Array(6).Int(21).Number(900).Number(200).Number(30).Int(5).Bool(false).Take());
    c.Step(80);
    Check(c.link.did == std::vector<std::string>{"fire 101 5 gas"}, "placed: the fire that is near burns");
    burning = 3;
    c.Step(600);
    Check(c.link.did.size() == 1, "placed: and is not lit twice");
    burning = 0;
    c.Step(600);
    Check(c.link.did.size() >= 2, "placed: and is lit again if the game let it go out");
    asked.clear();
    c.Bag("global", "scarlett:fires", mp::Writer().Nil().Take());
    c.Step(80);
    Check(times("StopFireInRange") == 1, "placed: until the server says that it is over");
    c.link.parts = false;
    const size_t before = c.link.unmade.size();
    c.Step(80);
    Check(c.link.unmade.size() == before + 2, "placed: with that part off there is nothing");
    c.link.parts = true;
    const size_t made = c.link.orders.size();
    c.Bag("global", "scarlett:placed:0:0:1", mp::Writer().Array(2).Array(2).Int(1).Text("no").Text("no").Take());
    c.Step(80);
    Check(c.link.orders.size() == made + 1, "placed: what is not understood makes nothing");
}

/// What the server tells a character to do, done by the game that moves it.
static void CharacterTasks() {
    Client c(L"tasks");
    constexpr uint64_t kGuard = 50, kThug = 60;
    std::vector<std::pair<std::string, std::vector<uint64_t>>> asked;
    std::map<uint64_t, std::pair<float, float>> at{{kGuard, {10.0f, 0.0f}}, {c.link.other.lo, {30.0f, 0.0f}}, {c.link.car.lo, {60.0f, 0.0f}}, {c.link.me.lo, {0.0f, 0.0f}}, {kThug, {35.0f, 5.0f}}};
    std::map<uint64_t, std::pair<uint64_t, int>> inside;  // who sits where
    std::set<uint64_t> dead, hunts;
    uint64_t status = 1;
    float speed = 0;
    c.link.bodies = {{500, NativeHandle{kGuard, 1}}, {600, NativeHandle{kThug, 1}}};
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        asked.emplace_back(n, std::vector<uint64_t>(in.at, in.at + in.count));
        ret[0] = ret[1] = 0;
        const int seat = in.count > 2 ? int(int32_t(in.at[2])) : 0;
        const auto sits = [&] { for (const auto& [who, where] : inside) if (where.first == in.at[0] && where.second == seat) return who; return uint64_t(0); };
        if (n == "GetEntityCoords") ret[0] = Two(at[in.at[0]].first, at[in.at[0]].second);
        else if (n == "GetScriptTaskStatus") ret[0] = status;
        else if (n == "GetVehiclePedIsIn") { if (const auto i = inside.find(in.at[0]); i != inside.end()) { ret[0] = i->second.first; ret[1] = 1; } }
        else if (n == "GetPedInVehicleSeat") { if (const uint64_t who = sits()) { ret[0] = who; ret[1] = 1; } }
        else if (n == "IsVehicleSeatFree") ret[0] = sits() == 0;
        else if (n == "GetVehicleMaxNumberOfPassengers") ret[0] = 3;
        else if (n == "GetEntitySpeed") ret[0] = script::detail::FloatCell(speed);
        else if (n == "IsEntityDead") ret[0] = dead.count(in.at[0]);
        else if (n == "IsPedInCombat") ret[0] = hunts.count(in.at[0]) != 0 && in.at[2] == c.link.other.lo;
        else if (n == "DoesEntityExist" || n == "IsModelInCdimage") ret[0] = 1;
        return true;
    };
    const auto times = [&](const char* name) { return std::count_if(asked.begin(), asked.end(), [&](const auto& a) { return a.first == name; }); };
    const auto last = [&](const char* name) { for (auto a = asked.rbegin(); a != asked.rend(); ++a) if (a->first == name) return a->second; return std::vector<uint64_t>(16); };
    const auto orders = [&] { return std::count_if(asked.begin(), asked.end(), [](const auto& a) { return a.first.rfind("Task", 0) == 0; }); };
    const auto step = [](int does, int64_t who, int car, double x, double y, double z, double pace, double reach, int number, int ms, const char* name = "", const char* clip = "") {
        return mp::Writer().Array(12).Int(does).Int(who).Int(car).Number(x).Number(y).Number(z).Number(pace).Number(reach).Int(number).Int(ms).Text(name).Text(clip).Take();
    };
    const auto tell = [&](int series, const std::vector<Bytes>& steps, int marks = 0) { mp::Writer w; w.Array(3).Int(series).Int(marks).Array(steps.size()); for (const Bytes& s : steps) w.Raw(s); c.Bag("entity:500", "scarlett:tasks", w.Take()); };
    const auto said = [&](int series, int done, bool well, const char* why = "") {
        const Bytes want = mp::Writer().Array(5).Int(500).Int(series).Int(done).Bool(well).Text(why).Take();
        return std::count_if(c.sent.begin(), c.sent.end(), [&](const Message& m) { return m.kind == MessageKind::ClientEvent && m.name == "scarlett:taskSaid" && m.data == want; });
    };
    const auto reached = [&](int series, int done) { c.Bag("entity:500", "scarlett:step", mp::Writer().Array(2).Int(series).Int(done).Take()); };
    const auto seconds = [&](double s) { c.Step(int(s * 1000 / 16) + 1); };
    c.Join();
    c.Player(4, "her", "Her");
    seconds(0.3);

    // The same bytes are in PedTasksTests.cs of ScarlettServer.
    const std::string hex = "930701939c01fc00cb0000000000000000cb0000000000000000cb0000000000000000cb4000000000000000cb3ff80000000000000000a0a09c02004dcb3ff8000000000000cbc000000000000000cb4008000000000000cb402e000000000000"
        "cb40200000000000000000a0a09c0d0000cb0000000000000000cb0000000000000000cb0000000000000000cb0000000000000000cb000000000000000001d101f4a161a162";
    Bytes list;
    for (size_t i = 0; i < hex.size(); i += 2) list.push_back(uint8_t(std::stoul(hex.substr(i, 2), nullptr, 16)));
    asked.clear();
    c.Bag("entity:500", "scarlett:tasks", list);
    seconds(0.6);
    Check(times("TaskGoToCoordAnyMeans") == 1 && orders() == 1 && last("TaskGoToCoordAnyMeans")[0] == kGuard && F(last("TaskGoToCoordAnyMeans")[2]) == 30 && F(last("TaskGoToCoordAnyMeans")[4]) == 2 &&
          c.link.tasked == std::vector<uint32_t>{500} && times("SetPedKeepTask") == 1, "tasks: the list of the server: it runs to a player, and nobody else sends it anywhere");
    at[c.link.other.lo] = {45.0f, 0.0f};
    seconds(2);
    Check(times("TaskGoToCoordAnyMeans") == 2 && F(last("TaskGoToCoordAnyMeans")[2]) == 45, "tasks: after them, when they move");
    seconds(3);
    Check(times("TaskGoToCoordAnyMeans") == 2 && said(7, 0, true) == 0, "tasks: and the order is not given again and again");
    at[kGuard] = {44.0f, 0.0f};
    seconds(0.6);
    Check(said(7, 0, true) == 1, "tasks: it is there, and the server is told");
    seconds(1.2);
    Check(said(7, 0, true) == 2 && orders() == 2, "tasks: again, until the server changes the step");

    // To drive, first it has to get in.
    reached(7, 1);
    seconds(0.6);
    Check(times("TaskEnterVehicle") == 1 && last("TaskEnterVehicle")[2] == c.link.car.lo && int32_t(last("TaskEnterVehicle")[5]) == -1 && times("TaskVehicleDriveToCoord") == 0, "tasks: it goes to the wheel of the car");
    inside[kGuard] = {c.link.car.lo, -1};
    at[kGuard] = at[c.link.car.lo];
    seconds(0.6);
    Check(times("TaskVehicleDriveToCoord") == 1 && last("TaskVehicleDriveToCoord")[4] == Two(1.5f, -2) && F(last("TaskVehicleDriveToCoord")[5]) == 3 && F(last("TaskVehicleDriveToCoord")[6]) == 15 && times("SetVehicleEngineOn") == 1, "tasks: and drives");

    // Another game takes it over, and then it comes back to this one.
    c.link.others = {500};
    asked.clear();
    seconds(0.6);
    Check(times("ClearPedTasks") == 1 && orders() == 0 && c.link.tasked.empty(), "tasks: what another game moves is let go");
    c.link.others.clear();
    seconds(0.6);
    Check(orders() == 1 && times("TaskVehicleDriveToCoord") == 1 && c.link.tasked.size() == 1, "tasks: and whoever takes it over goes on in the same step");
    c.link.others = {77};
    c.Bag("entity:500", "scarlett:tasks", mp::Writer().Nil().Take());
    seconds(0.3);
    asked.clear();
    c.Bag("entity:500", "scarlett:tasks", list);
    seconds(0.6);
    Check(orders() == 0, "tasks: nobody drives a car that another game moves");
    c.link.others.clear();
    at[kGuard] = at[c.link.car.lo] = {5.0f, 0.0f};
    c.sent.clear();
    seconds(0.6);
    Check(said(7, 1, true) == 1, "tasks: it has driven there");
    reached(7, 2);
    seconds(0.6);
    Check(times("TaskLeaveAnyVehicle") == 1 && c.link.clips.empty(), "tasks: what is done on foot begins out of the car");
    inside.clear();
    seconds(0.6);
    Check(c.link.clips.size() == 1 && c.link.clips[0].second.again && c.link.clips[0].second.set == detail::Joaat("a") && times("RequestAnimDict") == 1, "tasks: a clip, that repeats");

    // What cannot be done.
    c.Bag("entity:500", "scarlett:step", mp::Writer().Nil().Take());
    status = 7;
    asked.clear();
    c.sent.clear();
    tell(8, {step(1, 0, 0, 200, 0, 0, 1, 1.5, 0, 0)});
    seconds(5);
    Check(times("TaskGoToCoordAnyMeans") == 4 && said(8, 0, false, "blocked") == 0, "tasks: the game lets it go, and it is asked again");
    seconds(3);
    Check(times("TaskGoToCoordAnyMeans") == 4 && said(8, 0, false, "blocked") >= 1, "tasks: until it is clear that it cannot");
    status = 1;
    inside[c.link.other.lo] = {c.link.car.lo, -1};
    tell(9, {step(6, 0, 77, 0, 0, 0, 1, 0, -1, 0)});
    seconds(0.6);
    Check(said(9, 0, false, "seat") == 1, "tasks: nobody is pulled out of their seat");
    tell(10, {step(13, 0, 0, 0, 0, 0, 0, 0, 0, 0, "not@loaded", "b")});
    seconds(6);
    Check(said(10, 0, false, "clip") >= 1, "tasks: a clip that this game does not have");
    tell(11, {step(99, 0, 0, 0, 0, 0, 0, 0, 0, 0)});
    seconds(0.6);
    Check(said(11, 0, false, "unknown") == 1, "tasks: one of a server that is newer");

    // Somebody who protects her: in her car, out of it, and in a fight.
    asked.clear();
    at[c.link.other.lo] = at[c.link.car.lo] = {20.0f, 0.0f};
    at[kGuard] = {10.0f, 0.0f};
    tell(12, {step(5, -4, 0, 0, 0, 0, 0, 2.5, 1, 0)});
    seconds(0.6);
    Check(times("TaskEnterVehicle") == 1 && int32_t(last("TaskEnterVehicle")[5]) == 0 && orders() == 1, "tasks: who protects her gets in her car, beside her");
    inside[kGuard] = {c.link.car.lo, 0};
    hunts = {kThug};
    c.link.around = {Seen{NativeHandle{kThug, 1}, 6, 25.0f, 5.0f, 0}};
    at[kThug] = {25.0f, 5.0f};
    at[kGuard] = at[c.link.car.lo];
    speed = 20;
    seconds(2.5);
    Check(orders() == 1, "tasks: and nobody jumps out of it to fight while it moves");
    speed = 0;
    seconds(0.6);
    Check(times("TaskLeaveAnyVehicle") == 1 && times("TaskCombatPed") == 0, "tasks: when it stops, yes");
    inside.erase(kGuard);
    seconds(0.6);
    Check(times("TaskCombatPed") == 1 && last("TaskCombatPed")[2] == kThug, "tasks: and fights whoever attacks her");
    dead = {kThug};
    inside.clear();
    at[c.link.other.lo] = {32.0f, 0.0f};
    asked.clear();
    seconds(0.6);
    Check(times("ClearPedTasks") == 1 && times("TaskFollowToOffsetOfEntity") == 1 && last("TaskFollowToOffsetOfEntity")[2] == c.link.other.lo && F(last("TaskFollowToOffsetOfEntity")[6]) == 2, "tasks: then it goes behind her again, faster when she is far");
    dead.clear();
    hunts.clear();
    c.Bag("entity:500", "scarlett:foe", mp::Writer().Int(600).Take());
    seconds(0.6);
    Check(times("TaskCombatPed") == 1, "tasks: also whoever the server says");

    // Off, and its weapon.
    c.link.parts = false;
    asked.clear();
    seconds(0.6);
    Check(times("ClearPedTasks") == 1 && orders() == 0 && c.link.tasked.empty(), "tasks: with that part off it does nothing");
    c.Bag("entity:500", "scarlett:armed", mp::Writer().Array(2).Text("WEAPON_PISTOL").Int(90).Take());
    c.link.armed.clear();
    seconds(1.2);
    Check(c.link.armed.empty(), "tasks: and it gets no weapon");
    c.link.parts = true;
    seconds(0.6);
    const uint32_t pistol = scarlett::weapons::Named("WEAPON_PISTOL");
    Check(c.link.armed == "50 " + std::to_string(pistol) + " 90 hand", "tasks: whoever moves it gives it the weapon that the server gave it");
    c.link.armed.clear();
    c.link.weapons[kGuard] = {pistol};
    seconds(3);
    Check(c.link.armed.empty(), "tasks: once");

    // How a script of FiveM asks for it.
    asked.clear();
    Check(c.Run("ask", "print('goes', GetScriptTaskStatus(PlayerPedId(), GetHashKey('SCRIPT_TASK_GO_TO_COORD_ANY_MEANS'))) TaskSmartFleePed(PlayerPedId(), GetPlayerPed(GetPlayerFromServerId(4)), 80.0, -1, false, false)") && c.Said("goes\t1") &&
          last("GetScriptTaskStatus")[2] == 0x51 && times("TaskFleePed") == 1, "tasks: a script of GTA V asks by the name, and this game by its number");
}

/// The benches of the city: which one is free, whose it is, and how the character gets there.
static void CitySeats() {
    Client c(L"seats");
    constexpr uint32_t kBench = 0xD764A948u, kChair = 0x3168E410u, kGroup = 0x11112222u, kRail = 0xE947F606u, kOther = 0x99999999u;
    struct Place { uint64_t id; uint32_t type; float x, y; bool used = false; };
    std::vector<Place> map = {{0xA1, kBench, 3, 0}, {0xA2, kBench, 3.8f, 0}, {0xA3, kChair, 9, 0}, {0xA4, kRail, 0, 2}, {0xA5, kOther, 0, 1}, {0xA6, kOther, 40, 0}};
    std::vector<std::pair<std::string, std::vector<uint64_t>>> asked;
    std::pair<float, float> me{0.0f, 0.0f};
    uint64_t sitting = 0;
    bool any = false, dead = false, riding = false;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        asked.emplace_back(n, std::vector<uint64_t>(in.at, in.at + in.count));
        ret[0] = ret[1] = 0;
        const auto which = [&](size_t cell) -> const Place* { for (const Place& p : map) if (p.id == in.at[cell]) return &p; return nullptr; };
        if (n == "GetEntityCoords") ret[0] = Two(me.first, me.second);
        else if (n == "DoesEntityExist") ret[0] = 1;
        else if (n == "IsEntityDead") ret[0] = dead;
        else if (n == "IsPedInAnyVehicle") ret[0] = riding;
        else if (n == "IsPedUsingThisScenario") ret[0] = sitting != 0 && sitting == in.at[2];
        else if (n == "IsPedUsingAnyScenario") ret[0] = sitting != 0 || any;
        else if (n == "FindScenarioOfTypeHash") {
            // As the game: the nearest of that scene or of a group that has it, and of any when it does not know it.
            const float* at = reinterpret_cast<const float*>(in.at);
            const uint32_t type = uint32_t(in.at[2]);
            const bool knows = type == kBench || type == kChair || type == kRail;
            double best = script::detail::CellFloat(in.at[3]);
            for (const Place& p : map) {
                if ((knows && p.type != type && !(p.type == kGroup && type == kChair)) || (uint32_t(in.at[4]) != 0 && p.used)) continue;
                if (const double gap = std::hypot(p.x - at[0], p.y - at[1]); gap <= best) { best = gap; ret[0] = p.id; }
            }
        }
        else if (n == "GetScenarioPointCoords") { if (const Place* p = which(0)) ret[0] = Two(p->x, p->y); }
        else if (n == "GetScenarioPointHeading") ret[0] = script::detail::FloatCell(float(3.14159265 / 2));
        else if (n == "GetScenarioPointType") { if (const Place* p = which(0)) ret[0] = p->type; }
        else if (n == "GetPedUsingScenarioPoint") { if (const Place* p = which(0); p && p->used) { ret[0] = 70; ret[1] = 1; } }
        return true;
    };
    const auto times = [&](const char* name) { return std::count_if(asked.begin(), asked.end(), [&](const auto& a) { return a.first == name; }); };
    const auto last = [&](const char* name) { for (auto a = asked.rbegin(); a != asked.rend(); ++a) if (a->first == name) return a->second; return std::vector<uint64_t>(16); };
    const auto said = [&](const std::string& text) { return std::count_if(c.link.log.begin(), c.link.log.end(), [&](const std::string& l) { return l.find(text) != std::string::npos; }); };
    const auto seconds = [&](double s) { c.Step(int(s * 1000 / 16) + 1); };
    const auto order = [&](const std::string& line) { asked.clear(); c.world.OfferCommand("/" + line); c.Step(2); };
    int64_t number = 0;
    mp::Vec wants;
    const auto asks = [&](bool seat) {
        for (auto m = c.sent.rbegin(); m != c.sent.rend(); ++m) if (m->name == "scarlett:seatAsked") {
            mp::Reader a(m->data);
            const size_t n = a.Array();
            number = a.Int();
            const bool on = a.Truth();
            if (on && n == 3) wants = a.Vector();
            return on == seat;
        }
        return false;
    };
    const auto answer = [&](int player, bool yes, const mp::Vec& at, const char* why = "") {
        mp::Writer w;
        if (yes) w.Array(4).Int(number).Bool(true).Vector(at).Int(0); else w.Array(3).Int(number).Bool(false).Text(why);
        c.Bag("player:" + std::to_string(player), "scarlett:seat", w.Take());
    };
    c.Join();
    c.Player(4, "other", "Other");
    Check(c.Run("sits", R"lua(
        RegisterCommand('find', function(_, a) local s = ScarlettFindSeat(nil, tonumber(a[1]), a[2]) print('found ' .. (s and ('%.1f %.1f %.0f %x %.1f'):format(s.at.x, s.at.y, s.heading, s.scene, s.distance) or 'none')) end)
        RegisterCommand('sit', function(_, a) local s, why = ScarlettUseSeat(a[1] and ScarlettFindSeat(nil, 12, tonumber(a[1]) or a[1])) print('sits ' .. (s and ('%.1f'):format(s.at.x) or 'no ' .. why)) end)
        RegisterCommand('up', function() print('up ' .. tostring(ScarlettLeaveSeat())) end)
        RegisterCommand('badseat', function() print(pcall(ScarlettFindSeat, nil, 5, {})) end)
        AddEventHandler('scarlett:seat', function(what, at, why) print(('seat %s %.1f %s'):format(what, at.x, why)) end)
    )lua"), "seats: a resource that sits");
    order("find");
    Check(said("found 3.0 0.0 90 d764a948 3.0") == 1, "seats: the nearest one where somebody sits");
    order("find 6 lean");
    Check(said("found 0.0 2.0 90 e947f606 2.0") == 1, "seats: or where somebody leans, and never a place for another thing");
    order("find 2");
    Check(said("found none") == 1, "seats: none so near");
    order("badseat");
    Check(said("no scene to look for") == 1, "seats: an empty list is an error");
    map[0].used = true;
    order("find");
    Check(said("found 3.8 0.0 90 d764a948 3.8") == 1, "seats: the one of somebody of the street is not free");
    map[0].used = false;
    answer(4, true, {3, 0, 0});
    order("find");
    Check(said("found 3.8 0.0 90 d764a948 3.8") == 2, "seats: nor the one of another player, and behind it there is another");
    c.Bag("player:4", "scarlett:seat", mp::Writer().Nil().Take());
    map[1].type = kGroup;
    map[0].x = 30;
    order("find");
    Check(said("found 3.8 0.0 90 11112222 3.8") == 1, "seats: also one of a group of scenes");
    map[1].type = kBench;
    map[0].x = 3;

    order("sit");
    Check(said("sits 3.0") == 1 && asks(true) && wants.x == 3 && times("TaskUseScenarioPoint") == 0, "seats: the server is asked before going");
    answer(3, true, wants);
    seconds(0.3);
    const auto task = last("TaskUseScenarioPoint");
    Check(times("TaskUseScenarioPoint") == 1 && task.size() == 13 && task[0] == 1 && task[2] == 0xA1 && task[3] == 0 && int32_t(task[5]) == -1 && task[6] == 1 && task[8] == 0 && script::detail::CellFloat(task[10]) == -1.0f, "seats: and then it goes to that one");
    me = {2.6f, 0.0f};
    sitting = 0xA1;
    seconds(0.3);
    Check(said("seat using 3.0") == 1 && times("TaskUseNearestScenarioToCoord") == 0, "seats: it is told when the character sits");
    seconds(3);
    Check(said("seat ") == 1 && times("ClearPedTasks") == 0, "seats: and there it stays");
    order("up");
    Check(said("up true") == 1 && said("seat left 3.0 asked") == 1 && asks(false) && times("ClearPedTasks") == 1, "seats: until it gets up, and the seat is free again");
    sitting = 0;
    order("up");
    Check(said("up false") == 1 && times("ClearPedTasks") == 0, "seats: once");

    me = {0.0f, 0.0f};
    order("sit");
    asks(true);
    answer(3, false, {}, "taken");
    seconds(0.3);
    Check(said("seat failed 3.0 taken") == 1 && times("TaskUseScenarioPoint") == 0, "seats: the server says no");
    order("sit");
    seconds(4.5);
    Check(said("seat failed 3.0 no answer") == 1, "seats: or nothing");
    order("sit");
    asks(true);
    answer(3, true, wants);
    seconds(5);
    Check(times("TaskUseNearestScenarioToCoord") == 1, "seats: if it does not move, it is asked in another way");
    seconds(25);
    Check(times("TaskUseNearestScenarioToCoord") == 1 && said("seat failed 3.0 time") == 1 && times("ClearPedTasks") == 1, "seats: and it is not left trying for ever");

    order("sit");
    asks(true);
    answer(3, true, wants);
    seconds(0.3);
    me = {3.0f, 0.0f};
    any = true;
    seconds(1.5);
    Check(said("seat using 3.0") == 2, "seats: there, and in a scene, is enough");
    any = false;
    seconds(1.5);
    Check(said("seat left 3.0") == 2 && asks(false), "seats: a hit gets it up");
    any = true;
    order("sit");
    asks(true);
    answer(3, true, wants);
    seconds(1.5);
    c.Bag("player:3", "scarlett:seat", mp::Writer().Nil().Take());
    seconds(0.3);
    Check(said("seat left 3.0 server") == 1 && times("ClearPedTasks") == 1, "seats: the server can get them up");
    any = false;
    riding = true;
    order("sit");
    Check(said("sits no vehicle") == 1, "seats: not from a vehicle");
    riding = false;
    dead = true;
    order("sit");
    Check(said("sits no dead") == 1, "seats: nor dead");
    dead = false;
    me = {100.0f, 0.0f};
    order("sit");
    Check(said("sits no none") == 1, "seats: nor where there are none");
    me = {0.0f, 0.0f};
    order("sit");
    asks(true);
    answer(3, true, wants);
    seconds(0.3);
    asked.clear();
    c.Stop("sits");
    c.Step(3);
    Check(asks(false) && times("ClearPedTasks") == 1, "seats: with its resource stopped, nobody stays there");
}

/// A car of the traffic that a resource stops: to the side, waiting there, and on its way again. Its driver is the 500, and the car the 77.
static void StoppedCars() {
    Client c(L"traffic");
    constexpr uint64_t kDriver = 50;
    const uint64_t car = c.link.car.lo;
    std::vector<std::pair<std::string, std::vector<uint64_t>>> asked;
    std::pair<float, float> at{0.0f, 0.0f};
    std::set<uint64_t> wanted;  // the ones that the scripts keep
    bool inside = true, street = true;
    float speed = 12, side = 5;
    c.link.bodies = {{500, NativeHandle{kDriver, 1}}};
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        asked.emplace_back(n, std::vector<uint64_t>(in.at, in.at + in.count));
        ret[0] = ret[1] = 0;
        if (n == "GetEntityCoords") ret[0] = Two(at.first, at.second);
        else if (n == "GetEntityForwardVector") ret[0] = Two(0, 1);
        else if (n == "GetEntitySpeed") ret[0] = script::detail::FloatCell(speed);
        else if (n == "GetVehiclePedIsIn" && inside) { ret[0] = car; ret[1] = 1; }
        else if (n == "GetPedInVehicleSeat" && inside) { ret[0] = kDriver; ret[1] = 1; }
        else if (n == "GetScriptTaskStatus" || n == "DoesEntityExist") ret[0] = 1;
        else if (n == "IsEntityAMissionEntity") ret[0] = wanted.count(in.at[0]);
        else if (n == "SetEntityAsMissionEntity") wanted.insert(in.at[0]);
        else if (n == "GetPointOnRoadSide") {
            // The edge of the nearest point of the street, that are 20 metres from each other.
            const float y = float(std::round(reinterpret_cast<const float*>(&in.at[0])[1] / 20.0f) * 20.0f);
            ret[0] = street;
            c.link.written[0][0] = Two(side, y);
            c.link.written[0][1] = 0;
            return false;  // and it goes on to write it
        }
        return true;
    };
    const auto times = [&](const char* name) { return std::count_if(asked.begin(), asked.end(), [&](const auto& a) { return a.first == name; }); };
    const auto last = [&](const char* name) { for (auto a = asked.rbegin(); a != asked.rend(); ++a) if (a->first == name) return a->second; return std::vector<uint64_t>(16); };
    const auto step = [](int does, int vehicle, int number = 0, double y = 0) { return mp::Writer().Array(12).Int(does).Int(0).Int(vehicle).Number(0).Number(y).Number(0).Number(10).Number(8).Int(number).Int(0).Text("").Text("").Take(); };
    const auto tell = [&](int series, const std::vector<Bytes>& steps) { mp::Writer w; w.Array(3).Int(series).Int(4).Array(steps.size()); for (const Bytes& s : steps) w.Raw(s); c.Bag("entity:500", "scarlett:tasks", w.Take()); };
    const auto said = [&](int series, int done, bool well) {
        const Bytes want = mp::Writer().Array(5).Int(500).Int(series).Int(done).Bool(well).Text("").Take();
        return std::count_if(c.sent.begin(), c.sent.end(), [&](const Message& m) { return m.name == "scarlett:taskSaid" && m.data == want; });
    };
    const auto seconds = [&](double s) { c.Step(int(s * 1000 / 16) + 1); };
    const auto reached = [&](int series, int done) { c.Bag("entity:500", "scarlett:step", mp::Writer().Array(2).Int(series).Int(done).Take()); };
    c.Join();
    seconds(0.3);

    asked.clear();
    tell(1, {step(17, 77), step(8, 0)});
    seconds(0.6);
    Check(times("TaskVehicleDriveToCoord") == 1 && last("TaskVehicleDriveToCoord")[2] == car && last("TaskVehicleDriveToCoord")[4] == Two(3.7f, 40.0f) && times("BringVehicleToHalt") == 0, "traffic: it goes to the edge of the street that it can still reach, and not over it");
    Check(wanted == std::set<uint64_t>{kDriver, car} && times("SetBlockingOfNonTemporaryEvents") >= 1, "traffic: the game does not take it away meanwhile, and it does not run away");
    at = {3.0f, 36.0f};
    speed = 4;
    seconds(0.6);
    Check(times("BringVehicleToHalt") == 1 && int32_t(last("BringVehicleToHalt")[3]) == 4 && said(1, 0, true) == 0, "traffic: and there it stops");
    speed = 0;
    seconds(0.6);
    Check(said(1, 0, true) >= 1, "traffic: the server is told when it has stopped");
    reached(1, 1);
    asked.clear();
    seconds(6);
    Check(times("BringVehicleToHalt") >= 3 && times("BringVehicleToHalt") <= 5 && times("TaskVehicleDriveToCoord") == 0, "traffic: it waits for as long as they want");
    asked.clear();
    speed = 8;
    tell(2, {step(2, 77, 0, 300)});
    seconds(0.6);
    Check(times("StopBringingVehicleToHalt") == 1 && times("TaskVehicleDriveToCoord") == 1 && times("SetEntityAsNoLongerNeeded") == 0, "traffic: sent to another place, it goes");
    asked.clear();
    c.Bag("entity:500", "scarlett:tasks", mp::Writer().Nil().Take());
    seconds(0.6);
    Check(times("SetEntityAsNoLongerNeeded") == 2 && times("TaskVehicleDriveWander") == 1 && last("TaskVehicleDriveWander")[2] == car, "traffic: let go, it is traffic again");

    // A street without an edge that it can reach, and another game.
    wanted.clear();
    street = false;
    asked.clear();
    tell(3, {step(17, 77), step(8, 0)});
    seconds(0.6);
    Check(times("TaskVehicleDriveToCoord") == 0 && times("BringVehicleToHalt") == 1, "traffic: without an edge, it stops where it is");
    c.link.others = {500, 77};
    asked.clear();
    seconds(0.6);
    Check(times("SetEntityAsNoLongerNeeded") == 2 && times("TaskVehicleDriveWander") == 0, "traffic: what another game moves is not sent anywhere");
    c.link.others.clear();
    street = true;
    side = -6;  // the one of those that come from the front
    wanted.clear();
    speed = 8;
    asked.clear();
    seconds(0.6);
    Check(times("TaskVehicleDriveToCoord") == 0 && times("BringVehicleToHalt") == 1 && wanted.size() == 2, "traffic: whoever takes it over goes on stopping it, and never across the street");
    speed = 0;
    reached(3, 1);
    tell(4, {step(7, 0), step(13, 0)});
    asked.clear();
    seconds(0.6);
    Check(times("TaskLeaveAnyVehicle") == 1, "traffic: the driver gets out");
    inside = false;
    asked.clear();
    c.Bag("entity:500", "scarlett:tasks", mp::Writer().Nil().Take());
    seconds(0.6);
    Check(times("TaskWanderStandard") == 1 && times("SetEntityAsNoLongerNeeded") == 2, "traffic: and if nobody wants anything else, goes away walking");
}

static void CarriedBodies() {
    Client c(L"carried");
    std::vector<std::pair<std::string, std::vector<uint64_t>>> asked;
    bool held = false, limp = false, seated = false, away = false;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        asked.emplace_back(n, std::vector<uint64_t>(in.at, in.at + in.count));
        ret[0] = ret[1] = 0;
        if (n == "IsEntityAttachedToEntity") ret[0] = held;
        else if (n == "AttachEntityToEntity") held = true;
        else if (n == "DetachEntity") held = false;
        else if (n == "GetEntityCoords") ret[0] = Two(away && in.at[0] == c.link.other.lo ? 300.0f : 1.0f, 0);
        else if (n == "IsPedRagdoll") ret[0] = limp;
        else if (n == "IsPedInAnyVehicle") ret[0] = seated;
        else if (n == "GetPedBoneIndex") ret[0] = 41;
        else if (n == "DoesEntityExist" || n == "IsModelInCdimage") ret[0] = 1;
        return true;
    };
    const auto times = [&](const char* name) { return std::count_if(asked.begin(), asked.end(), [&](const auto& a) { return a.first == name; }); };
    const auto attached = [&](NativeHandle what, NativeHandle to) { return std::any_of(asked.begin(), asked.end(), [&](const auto& a) { return a.first == "AttachEntityToEntity" && a.second[0] == what.lo && a.second[2] == to.lo; }); };
    const auto tie = [](int thing, int number, double x = 0.3) { return mp::Writer().Array(9).Int(thing).Int(number).Text("0").Number(x).Number(0.1).Number(0.6).Number(0).Number(0).Number(180).Take(); };
    const auto shared = [&](const char* key) { const Message* last = nullptr; for (const Message& m : c.sent) if (m.kind == MessageKind::ClientBagSet && m.key == key) last = &m; return last ? last->data : mp::Bytes{}; };
    c.Join();
    c.Player(4, "her", "Her");
    c.Step(20);

    c.Bag("player:4", "scarlett:tied", tie(0, 3));
    c.Step(20);
    Check(attached(c.link.other, c.link.me) && times("AttachEntityToEntity") == 1 && c.link.tied == std::set<std::string>{"her"}, "bodies: who is carried hangs from who carries them, and nobody else moves that copy");
    held = false;
    c.Step(60);
    Check(times("AttachEntityToEntity") == 2, "bodies: again, if the game let go of them");
    held = false;
    away = true;
    c.Step(60);
    Check(times("AttachEntityToEntity") == 2 && c.link.tied.empty(), "bodies: but nobody is brought back from a hospital");
    away = false;
    c.Step(60);
    Check(times("AttachEntityToEntity") == 3, "bodies: once they are together again, yes");
    asked.clear();
    c.Bag("player:4", "scarlett:tied", tie(1, 77));
    c.Step(20);
    Check(attached(c.link.other, c.link.car), "bodies: and from a vehicle");
    seated = true;
    c.Step(60);
    Check(times("DetachEntity") == 1 && c.link.tied.empty(), "bodies: not while they sit in one");
    seated = false;
    c.Step(60);
    c.Bag("player:4", "scarlett:tied", tie(1, 77, 50));
    c.Step(20);
    Check(times("DetachEntity") == 2 && c.link.tied.empty(), "bodies: nor far from it");
    c.Bag("player:4", "scarlett:tied", mp::Writer().Nil().Take());
    asked.clear();
    c.Bag("player:3", "scarlett:tied", tie(0, 4));
    c.Step(20);
    Check(attached(c.link.me, c.link.other) && c.link.tied.empty(), "bodies: this player is carried too");
    c.sent.clear();
    c.Step(60);
    Check(shared("scarlett:tiedOwn").empty(), "bodies: and what the server says is not said again");
    c.Bag("player:3", "scarlett:tied", mp::Writer().Nil().Take());
    c.Step(20);
    Check(times("DetachEntity") == 1, "bodies: until the server lets them go");

    // What a resource of FiveM does in the game of one player alone.
    asked.clear();
    Check(c.Run("drag", "AttachEntityToEntity(PlayerPedId(), GetPlayerPed(GetPlayerFromServerId(4)), 11816, 0.5, 0.0, 0.0, 0.0, 0.0, 0.0, false, false, false, false, 2, true)"), "bodies: a resource ties its player to another one");
    c.Step(80);
    Check(shared("scarlett:tiedOwn") == mp::Writer().Array(9).Int(0).Int(4).Text("#11816").Number(0.5).Number(0).Number(0).Number(0).Number(0).Number(0).Take() && times("AttachEntityToEntity") == 1, "bodies: and the others are told");
    held = false;
    c.Step(80);
    Check(shared("scarlett:tiedOwn") == mp::Bytes{mp::kNil}, "bodies: also when it is over");

    Check(c.Run("falls", R"LUA(
        print('falls', SetPedToRagdoll(PlayerPedId(), 20, 90000, 0, true, true, false), SetPedToRagdoll(PlayerPedId(), 1000, 1000, 0), SetPedToRagdoll(GetPlayerPed(GetPlayerFromServerId(4)), 1000, 1000, 0))
    )LUA") && c.Said("falls\ttrue\ttrue\tfalse") && c.link.falls == std::vector<std::pair<int, int>>{{100, 10000}}, "bodies: a resource makes its player fall, once, and nobody else");
    seated = true;
    Check(c.Run("seated", "Wait(600) print('seated', SetPedToRagdollWithFall(PlayerPedId(), 1500, 2000, 1, 0.0, 1.0, 0.0, 1.0))") && c.Until([&] { return c.Said("seated\tfalse"); }), "bodies: not in a vehicle");
    seated = false;
    limp = true;
    asked.clear();
    Check(c.Run("stiff", "SetPedCanRagdoll(PlayerPedId(), false)") && times("SetPedCanRagdoll") == 0, "bodies: a body that lies limp is not made stiff");
    c.Step(120);
    Check(times("SetPedCanRagdoll") == 0, "bodies: not while it lies");
    limp = false;
    c.Step(120);
    Check(times("SetPedCanRagdoll") == 1, "bodies: and it is when it gets up");

    // The weapons that are put away.
    c.link.weapons[1] = {0x22, 0x11, 0x22};
    c.sent.clear();
    c.Step(120);
    Check(shared("scarlett:weapons") == mp::Writer().Array(2).Int(0x11).Int(0x22).Take(), "bodies: the others are told which weapons this player has");
    c.link.armed.clear();
    c.link.did.clear();
    c.link.weapons[2] = {0x55, 0x66};
    c.link.inHandNow = 0x66;
    c.Bag("player:4", "scarlett:weapons", mp::Writer().Array(2).Int(0x44).Int(0x66).Take());
    c.Step(120);
    Check(c.link.armed == "2 68 1" && c.link.did.empty(), "bodies: a copy gets what it does not have, put away");
    c.Step(300);
    Check(std::count(c.link.did.begin(), c.link.did.end(), "disarm 2 85") >= 1 && std::count(c.link.did.begin(), c.link.did.end(), "disarm 2 102") == 0, "bodies: and loses what its player does not have, but not what is in its hand");
    c.link.armed.clear();
    c.link.did.clear();
    c.link.parts = false;
    c.Step(300);
    Check(std::count(c.link.did.begin(), c.link.did.end(), "disarm 2 68") == 1 && c.link.did.size() == 1, "bodies: with that part off, the copies lose what they were given to be seen with");
    Check(c.link.armed.empty() && shared("scarlett:weapons") == mp::Bytes{mp::kNil}, "bodies: with that part off, nothing is told or given");
}

static void Doors() {
    Client c(L"doors");
    c.Join();
    const auto wait = [&] { c.Step(40); };
    wait();
    Check(c.link.doorRules.empty() && c.link.doorsOpen.empty(), "doors: nobody said anything, and they are as the game has them");
    c.Bag("global", "scarlett:doorRules", mp::Writer().Array(1).Array(5).Number(10).Number(20).Number(3).Number(15).Bool(true).Take());
    c.Bag("player:3", "scarlett:doorRules", mp::Writer().Array(1).Array(5).Number(10).Number(20).Number(3).Number(15).Bool(false).Take());
    c.Bag("global", "scarlett:openDoors", mp::Writer().Array(4).Int(-5).Int(9).Int(-80).Bool(true).Take());
    c.Bag("global", "scarlett:openDoors:4", mp::Writer().Array(4).Int(77).Int(2).Int(100).Bool(false).Take());
    wait();
    Check(c.link.doorRules.size() == 2 && c.link.doorRules[0].locked && !c.link.doorRules[1].locked && c.link.doorRules[1].metres == 15, "doors: what the server says for everybody, and after it what it says for this player");
    Check(c.link.doorsOpen.size() == 1 && c.link.doorsOpen[0].id == uint64_t(-5) && c.link.doorsOpen[0].by == 9 && c.link.doorsOpen[0].ratio == -0.8f && c.link.doorsOpen[0].forced, "doors: the ones that somebody has open");
    c.Bag("player:3", "scarlett:bucket", mp::Writer().Int(4).Take());
    wait();
    Check(c.link.doorsOpen.size() == 1 && c.link.doorsOpen[0].id == 77, "doors: in another dimension, the ones of that one");

    doors::Door a, b;
    a.id = 0xC1D696D9C00AFCACull; a.x = 100; a.y = 50; a.z = 7; a.flags = doors::kLock;
    b.id = 0x2BULL; b.x = 101; b.y = 50; b.z = 7; b.ratio = 1;
    c.link.doorsNear = {b, a};
    c.link.doorMoves = {{b, true}};
    c.Step(2);
    const Message* told = c.Sent(MessageKind::ClientEvent, "scarlett:doorMoved");
    Check(told && told->data == mp::Writer().Array(6).Int(0x2B).Number(101).Number(50).Number(7).Number(1).Bool(true).Take(), "doors: the server is told of the one that this player opens");
    Check(c.Run("lock", R"LUA(
        local door = GetHashKey('station')
        print('none', IsDoorRegisteredWithSystem(door), DoorSystemGetDoorState(door))
        AddDoorToSystem(door, GetHashKey('v_ilev_door'), vector3(100.2, 50.0, 7.0), false, false, false)
        DoorSystemSetDoorState(door, 4, false, false)
        DoorSystemSetDoorState(door, 1, false, false)
        print('there', IsDoorRegisteredWithSystem(door), DoorSystemGetDoorState(door))
        DoorSystemSetOpenRatio(door, 0.5, false, false)
        local found, number = DoorSystemFindExistingDoor(101.1, 50.0, 7.0, 0)
        print('found', found, number, (DoorSystemFindExistingDoor(500.0, 50.0, 7.0, 0)))
        DoorSystemSetDoorState(number, 0)
    )LUA") && c.Said("none\tfalse\t-1") && c.Said("there\ttrue\t1") && c.Said("found\ttrue\t43\tfalse") && c.link.turned == std::map<uint64_t, float>{{0xC1D696D9C00AFCACull, 0.5f}}, "doors: the functions of FiveM, over the door of this game that is there");
    wait();
    const auto rule = [&](float x, bool locked) { return std::count_if(c.link.doorRules.begin() + 2, c.link.doorRules.end(), [&](const doors::Rule& r) { return std::fabs(r.x - x) < 0.01f && r.locked == locked && r.metres < 2; }); };
    Check(c.link.doorRules.size() == 4 && rule(100.2f, true) == 1 && rule(101, false) == 1, "doors: and what they say goes last, so it is what counts");
    c.Stop("lock");
    wait();
    Check(c.link.doorRules.size() == 2, "doors: a resource that stops leaves none");
    c.world.OnNewSession("server-2");
    wait();
    Check(c.link.doorRules.empty() && c.link.doorsOpen.empty(), "doors: what a server said does not go to the next one");
}

/// Colours, parts and power of a vehicle, as the resources of FiveM ask for them. The one of this game has a kit, and is slow to change.
static void Workshop() {
    Client c(L"workshop");
    const auto slot = [](const char* name) { return detail::Joaat(name); };
    const uint32_t first = slot("paint1_colour"), second = slot("paint2_colour"), livery = slot("livery"), spoiler = slot("spoiler"), neon = slot("neon");
    std::map<uint32_t, uint32_t> paints = {{11, 0x101010}, {12, 0xC01020}, {13, 0x2050A0}, {14, 0xFFFFFF}, {21, 0x111111}, {22, 0xBB1122}, {23, 0x123456}, {51, 0xFF0000}, {52, 0x00FF00}};
    std::map<uint32_t, uint32_t> on = {{first, 13}, {second, 23}, {spoiler, 41}};
    std::vector<std::pair<int, std::function<void()>>> later;
    std::vector<std::string> did;
    uint32_t kit = 0;
    bool& gone = c.link.carGone;
    c.link.slots = {first, second, livery, spoiler, neon, 0xE68E11F7u};
    c.link.fits = {{first, {11, 12, 13, 14}}, {livery, {31, 32, 33}}, {spoiler, {41, 42}}, {neon, {51, 52}}};
    c.link.everywhere = {{second, {21, 22, 23}}};
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        ret[0] = 0;
        const uint32_t what = uint32_t(in.at[2]);
        if (n == "DoesEntityExist" || n == "IsEntityAVehicle") ret[0] = in.at[0] == c.link.car.lo && !gone;
        else if (n == "GetEntityModel") ret[0] = 0x1234567890ull;
        else if (n == "IsModelInCdimage" || n == "IsThisModelACar") ret[0] = 1;
        else if (n == "GetVehicleKit") ret[0] = kit;
        else if (n == "GetVehiclePart") ret[0] = on.count(what) ? on[what] : 0;
        else if (n == "GetVehiclePartColor") {
            const auto p = paints.find(uint32_t(in.at[0]));
            ret[0] = p != paints.end();
            for (int i = 0; i < 3 && p != paints.end(); ++i) *reinterpret_cast<uint32_t*>(in.at[1 + i]) = p->second >> (16 - 8 * i) & 0xFF;
        } else if (n == "SetVehiclePart") {
            did.push_back("set " + std::to_string(what));
            const uint32_t place = what < 20 ? first : what < 30 ? second : what < 40 ? livery : what < 50 ? spoiler : neon;
            later.push_back({3, [&on, place, what] { on[place] = what; }});
        } else if (n == "RemoveVehiclePart") { did.push_back("remove " + std::to_string(what)); for (auto& p : on) if (p.second == what) p.second = 0; }
        else if (n == "SetVehicleCheatPowerIncrease") { float f; const uint32_t bits = what; std::memcpy(&f, &bits, 4); char t[32]; std::snprintf(t, sizeof(t), "power %.2f", f); did.push_back(t); }
        else if (n == "SuppressNeonsOnVehicle") did.push_back(what ? "dark" : "lit");
        return true;
    };
    c.link.around = {Seen{c.link.me, 11, 1, 2, 3}, Seen{c.link.car, 0, 5, 0, 0}};
    const auto steps = [&](int n) { while (n-- > 0) { c.Step(1); for (size_t i = 0; i < later.size();) if (--later[i].first <= 0) { later[i].second(); later.erase(later.begin() + long(i)); } else ++i; } };
    const auto joined = [&] { std::string all; for (const std::string& d : did) all += d + "; "; did.clear(); return all; };
    c.Join();

    // The story of qb-core: a vehicle that was just made is given what it had when it was kept. Its kit comes a moment later.
    Check(c.Run("garage", R"LUA(
        car = GetGamePool('CVehicle')[1]
        function keep()
            local first, second = GetVehicleColours(car)
            if GetIsVehiclePrimaryColourCustom(car) then first = table.concat({GetVehicleCustomPrimaryColour(car)}, ',') end
            if GetIsVehicleSecondaryColourCustom(car) then second = table.concat({GetVehicleCustomSecondaryColour(car)}, ',') end
            return first, second, GetVehicleMod(car, 0), GetVehicleMod(car, 48), GetVehicleLivery(car)
        end
        SetVehicleModKit(car, 0)
        ClearVehicleCustomPrimaryColour(car)
        SetVehicleColours(car, 27, select(2, GetVehicleColours(car)))
        SetVehicleCustomSecondaryColour(car, 10, 15, 20)
        SetVehicleMod(car, 0, 1, false)
        SetVehicleMod(car, 48, 2, false) SetVehicleLivery(car, 2)
        SetVehicleMod(car, 7, 3, false)
        print('asked', keep())
        RegisterCommand('keep', function() print('kept', keep()) end)
        RegisterCommand('run', function(_, args) load(table.concat(args, ' '))() end)
    )LUA") && c.Said("asked\t27\t10,15,20\t1\t2\t2"), "workshop: what was asked for is what it says from that moment");
    steps(5);
    Check(did.empty(), "workshop: a vehicle without its kit waits");
    kit = 7;
    steps(12);
    std::string all = joined();
    Check(all == "set 12; set 21; set 32; set 42; " || (on[first] == 12 && on[second] == 21 && on[livery] == 33 && on[spoiler] == 42), "workshop: each slot is given one part: " + all);
    Check(on[first] == 12 && on[second] == 21 && on[livery] == 33 && on[spoiler] == 42 && std::count(all.begin(), all.end(), ';') == 4, "workshop: the paint that looks most like it, and the part with that number, asked for once: " + all);
    c.world.OfferCommand("/keep");
    steps(1);
    Check(c.Said("kept\t27\t10,15,20\t1\t2\t2"), "workshop: and it is kept as it was given");
    Check(c.Said("kit 00000007") && c.Said("E68E11F7=0"), "workshop: the log has the slots of the kit, also the ones without a name");

    const auto run = [&](const std::string& code, int n = 12) { c.link.log.clear(); c.world.OfferCommand("/run " + code); steps(n); };
    run("SetVehicleMod(car, 0, -1, false) SetVehicleMod(car, 0, 9, false) SetVehicleMod(car, 48, -1, false)");
    Check(on[spoiler] == 42 && on[livery] == 0, "workshop: -1 is what it came with, and a number that is not there changes nothing: " + joined());
    run("SetVehicleMod(car, 0, -1, false)");
    Check(on[spoiler] == 41, "workshop: the part that it came with is back: " + joined());
    run("SetVehicleColours(car, 0, 27)");
    Check(on[first] == 11 && on[second] == 21 && joined() == "set 11; ", "workshop: a colour of its own stays over the number");
    run("ClearVehicleCustomSecondaryColour(car)");
    Check(on[second] == 22 && joined() == "set 22; ", "workshop: until it is taken away");
    run("for i = 1, 30 do SetVehicleColours(car, i, i) end SetVehicleColours(car, 111, 27)");
    Check(on[first] == 14 && joined() == "set 14; ", "workshop: many changes in one frame are one");
    run("print([[count]], GetNumVehicleMods(car, 0), GetNumVehicleMods(car, 48), GetNumVehicleMods(car, 7), GetVehicleLiveryCount(car), GetVehicleWindowTint(car), GetVehicleType(car), GetVehicleType(0), #GetVehicleSlots(car), #GetVehicleSlotParts(car, [[livery]]), #GetVehicleSlots(0))");
    Check(c.Said("count\t2\t3\t0\t3\t-1\tautomobile\tnil\t6\t3\t0"), "workshop: how many parts there are of each kind");

    c.Event("scarlett:order", mp::Writer().Array(4).Text("SetVehicleColours").Array(2).Int(1).Int(77).Int(27).Int(0).Take());
    steps(12);
    all = joined();
    Check(on[first] == 12 && on[second] == 21, "workshop: a script of the server paints it too: " + all);

    // A paint that no number of GTA V gives: it is kept by its colour.
    on[first] = 13;
    run("print([[own]], GetIsVehiclePrimaryColourCustom(car), GetVehicleCustomPrimaryColour(car))");
    Check(c.Said("own\ttrue\t32\t80\t160") || c.Said("own\tfalse\t32\t80\t160"), "workshop: the colour that it has now");
    did.clear();
    run("SetVehicleCustomPrimaryColour(car, 32, 80, 160)");
    Check(did.empty() && on[first] == 13, "workshop: a vehicle that already has it is not touched");

    run("SetVehicleNeonLightsColour(car, 0, 250, 10) print([[neon]], IsVehicleNeonLightEnabled(car, 0)) for i = 0, 3 do SetVehicleNeonLightEnabled(car, i, true) end");
    Check(c.Said("neon\tfalse") && on[neon] == 52 && joined() == "lit; set 52; ", "workshop: neon is a part, with the colour that looks most like it");
    run("for i = 0, 3 do SetVehicleNeonLightEnabled(car, i, false) end print([[neon]], IsVehicleNeonLightEnabled(car, 0), GetVehicleNeonLightsColour(car))");
    Check(c.Said("neon\tfalse\t0\t250\t10") && on[neon] == 52 && joined() == "dark; ", "workshop: and turned off it keeps it");

    run("SetVehicleEnginePowerMultiplier(car, 50.0)", 3);
    Check(joined() == "power 0.50; ", "workshop: a percentage over the engine");
    run("SetVehicleEngineTorqueMultiplier(car, 9.0)", 3);
    Check(joined() == "power 2.00; ", "workshop: three times at most");
    c.now += 1200;
    steps(3);
    Check(joined() == "power 0.50; ", "workshop: and it ends when the script stops asking");
    run("SetVehicleEnginePowerMultiplier(car, 0.0)", 3);
    Check(joined() == "power 0.00; ", "workshop: zero is the engine that it came with");
    c.now += 3000;
    steps(3);
    Check(did.empty(), "workshop: and nobody touches it again");

    c.Convar("scarlett_natives_off", "setvehiclepart");
    run("SetVehicleColours(car, 0, 0)", 40);
    Check(did.empty() && on[first] == 13, "workshop: the server turns it off while people play");
    gone = true;
    steps(2);
    c.Convar("scarlett_natives_off", "");
    run("SetVehicleColours(car, 27, 27) print([[gone]], GetVehicleColours(car))");
    Check(did.empty() && c.Said("gone\t"), "workshop: a vehicle that is gone");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "workshop: no errors");
}

static void Weather() {
    // As the game keeps them: "rain" stands for "am_rain", and the one of GTA V is nowhere. What it reads back after rain was seen in the game.
    const weather::Short shorts[] = {{weather::HashOf("sunny"), weather::HashOf("am_sunny")}, {weather::HashOf("rain"), weather::HashOf("am_rain")}};
    const uint32_t types[] = {weather::HashOf("am_clear"), weather::HashOf("am_sunny"), weather::HashOf("am_rain")};
    const auto place = [&](const char* name) { return weather::PlaceOf(weather::HashOf(name), shorts, 2, 3, [&](uint32_t i) { return types[i]; }); };
    Check(place("rain") == 2 && place("RAIN") == 2 && place("am_clear") == 0 && place("FOGGY") == -1 && place("EXTRASUNNY") == -1 && weather::HashOf("rain") == 0x54A69840u && weather::HashOf("am_rain") == 0x2F55E2BEu,
        "weather: the game looks for a name in its two lists, and the ones of GTA V are in neither");
    const auto is = [](const char* said, const char* want) { const char* got = weather::Of(std::string(said)); return got && std::strcmp(got, want) == 0; };
    bool same = true;
    for (const weather::Name& n : weather::kNames) same = same && is(n.said, n.said) && is(n.own, n.said) && is(n.gtav, n.said) && weather::ForGtaV(weather::HashOf(n.own)) == weather::HashOf(n.gtav);
    Check(same && is("foggy", "fog") && is("ExtraSunny", "sunny") && is("sunset", "sunny") && is("SMOG", "overcast") && weather::Of(std::string("tiles")) == nullptr && weather::Of(std::string()) == nullptr,
        "weather: each name of the server and of GTA V has one of this game");

    Client c(L"weather");
    c.Join();
    std::vector<Cells> asked;
    std::vector<int> hours;
    c.link.play = [&](const std::string& name, const Cells& cells, uint64_t* ret) {
        if (name == "SetWeatherType") asked.push_back(cells);
        if (name == "GetPrevWeatherTypeHashName") ret[0] = weather::HashOf("am_fog");
        if (name == "SetClockTime") hours.push_back(int(cells.at[0]) * 100 + int(cells.at[1]));
        return true;
    };
    Check(c.Run("sky", R"LUA(
        SetWeatherTypeNowPersist('EXTRASUNNY')
        print('was', GetPrevWeatherTypeHashName() == GetHashKey('FOGGY'))
        RegisterCommand('rain', function() SetWeatherTypeOverTime('RAIN', 2.0) end)
        RegisterCommand('odd', function() SetWeatherTypeNow('CHEESE') SetWeatherTypeNow('CHEESE') end)
    )LUA") && asked.size() == 1 && uint32_t(asked[0].at[0]) == weather::HashOf("sunny") && asked[0].at[3] == 0 && c.Said("was\ttrue") && c.link.heldWeather == 1,
        "weather: a resource of FiveM asks for EXTRASUNNY and it is sunny, and the one of the server waits");
    c.world.OfferCommand("/rain");
    c.Step(2);
    const bool slowly = asked.size() == 2 && uint32_t(asked[1].at[0]) == weather::HashOf("rain") && asked[1].at[3] == 1 && uint32_t(asked[1].at[4]) == 0x40000000u;
    c.Step(130);
    Check(slowly && asked.size() == 3 && uint32_t(asked[2].at[0]) == weather::HashOf("rain") && asked[2].at[3] == 0, "weather: one that comes little by little stays when it has come");
    c.world.OfferCommand("/odd");
    c.Step(2);
    Check(asked.size() == 3 && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("no weather called CHEESE") != std::string::npos; }) == 1, "weather: a name that nobody knows is said once and changes nothing");
    c.Run("hours", R"LUA(
        NetworkOverrideClockTime(21, 30, 0)
        RegisterCommand('free', function() NetworkClearClockTimeOverride() end)
        RegisterCommand('night', function() NetworkOverrideClockTime(2, 15) end)
    )LUA");
    const bool evening = hours == std::vector<int>{2130} && c.link.heldClock == 1;
    c.world.OfferCommand("/free");
    c.Step(2);
    const bool free = c.link.heldClock == 0;
    c.world.OfferCommand("/night");
    c.Step(2);
    const bool night = hours == std::vector<int>{2130, 215} && c.link.heldClock == 1;
    c.Stop("hours");
    c.Step(3);
    Check(evening && free && night && c.link.heldClock == 0, "weather: a resource says what time it is, and the clock of the server waits until it leaves it or stops");
    c.Stop("sky");
    c.Step(3);
    Check(c.link.heldWeather == 0, "weather: when the resource stops, the server says again what weather there is");
}

/// The marks of the map: what a resource of FiveM says of them, with what this game has.
static void Map() {
    namespace mk = scarlett::marks;
    Check(mk::InkOf(0) == mk::kWhite && mk::InkOf(1) == mk::kRed && mk::InkOf(2) == mk::kGreen && mk::InkOf(3) == mk::kBlue && mk::InkOf(5) == mk::kYellow && mk::InkOf(85) == mk::kBlack && mk::InkOf(86) == mk::kWhite && mk::InkOf(-4) == mk::kWhite,
        "map: the colours of GTA V by their number");
    Check(mk::HashOf("blip_modifier_pulse_forever") == mk::kPulse && mk::HashOf("blip_modifier_hidden") == mk::kHidden && mk::HashOf("blip_style_companion") == mk::kBase && mk::HashOf("blip_style_friendly") == mk::kDot &&
        mk::HashOf("blip_style_store_priority") == mk::kOnAPin && mk::HashOf("blip_style_safehouse") == mk::kHouse && mk::HashOf("COLOR_RED") == mk::kPaints[mk::kRed].dot && mk::HashOf("color_waypoint") == 0x2799C363,
        "map: each style is the hash of its name");
    Check(mk::IconOf(52).hash == mk::HashOf("blip_store_convenience") && mk::IconOf(108).kind == mk::Kind::Icon && mk::IconOf(40).kind == mk::Kind::House && mk::IconOf(1).kind == mk::Kind::Dot && mk::IconOf(0x7FEC961B).hash == 0x7FEC961B,
        "map: an icon of GTA V has the one of this game, and what is not there is a dot");
    Check(mk::Label("~r~Shop~s~ <b>24/7") == "Shop b24/7" && mk::Label("  ~g~ ") == "" && mk::Label(std::string(63, 'a') + "\xC3\xB1") == std::string(63, 'a') && mk::Label("Caf\xC3\xA9") == "Caf\xC3\xA9",
        "map: a name without the orders of the texts, and without cutting a letter");

    {   // The object that gives the name, as the game reads it: the last word, its table, the fourth function.
        const mk::MarkText t(std::string(200, 'x'));
        const auto* giver = static_cast<const void* const*>(static_cast<const void* const*>(t.Object())[3]);
        const auto ask = reinterpret_cast<const char*(__fastcall*)(const void*, int)>(const_cast<void*>(static_cast<const void* const*>(giver[0])[3]));
        Check(std::strlen(ask(giver, 1)) == 71, "map: the game gets the text, and it always ends");
    }
    {   // With a script running, the destination would stop the game: it is taken away for that moment only.
        namespace turn = scarlett::turn;
        int script = 0, other = 0;
        void* slot = &script;
        {
            const uint8_t one[7] = {0x80, 0x3D, 0xCB, 0xC4, 0x10, 0x05, 1}, two[7] = {0x80, 0x3D, 0xB7, 0x0C, 0x00, 0x05, 1}, zero[7] = {0x80, 0x3D, 0xCB, 0xC4, 0x10, 0x05, 0};
            Check(camgate::TestsFlag(one, camgate::kTests[0]) && camgate::TestsFlag(two, camgate::kTests[1]) && !camgate::TestsFlag(zero, camgate::kTests[0]) && !camgate::TestsFlag(one, camgate::kTests[1]), "cameras: the flag is where the game tests it");
            uint8_t flag = 0;
            { const camgate::Open open(&flag); Check(flag == 1 && !open.WasUp(), "cameras: open for the call"); }
            Check(flag == 0, "cameras: and as it was afterwards");
            flag = 1;
            { const camgate::Open open(&flag); Check(open.WasUp(), "cameras: already open"); }
            Check(flag == 1 && camgate::IsKnown([&](uintptr_t at, void* to, size_t n) { std::memcpy(to, at == camgate::kTests[0] ? one : two, n); return true; }) && !camgate::IsKnown([&](uintptr_t, void* to, size_t n) { std::memcpy(to, one, n); return true; }) && camgate::Needs("RenderScriptCams") && camgate::Needs("CreateCameraWithParams") && !camgate::Needs("SetEntityCoords"), "cameras: only the ones of a camera");
        }
        turn::Begin(&script);
        { const turn::Nobody alone(&slot); Check(alone && slot == nullptr, "map: nobody is running while the destination is put"); const turn::Nobody again(&slot); Check(!again && slot == nullptr, "map: once"); }
        Check(slot == &script, "map: and afterwards, the same one as before");
        { slot = &other; const turn::Nobody alone(&slot); Check(!alone && slot == &other, "map: the script of somebody else is not touched"); }
        { const turn::Nobody alone(nullptr); Check(!alone, "map: in another build it is not done"); }
        slot = &script;
        turn::t_lent = {&slot, &script};
        slot = nullptr;
        turn::Restore();
        Check(slot == &script && turn::t_lent.slot == nullptr, "map: after a failure it comes back too");
    }

    Client c(L"map");
    c.Join();
    std::vector<std::string> did;
    int64_t next = 40;
    bool way = false;
    mp::Vec there{100, 200, 30};
    const auto f = [](uint64_t cell) { float v = 0; const uint32_t bits = uint32_t(cell); std::memcpy(&v, &bits, 4); return v; };
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        char t[160];
        if (name == "BlipAddForCoords" || name == "BlipAddForEntity" || name == "BlipAddForRadius") { ret[0] = uint64_t(++next); std::snprintf(t, sizeof(t), "%s %08X", name.c_str(), uint32_t(in.at[0])); did.push_back(t); }
        else if (name == "BlipAddModifier" || name == "BlipRemoveModifier") { std::snprintf(t, sizeof(t), "%c%d %08X", name == "BlipAddModifier" ? '+' : '-', int(in.at[0]), uint32_t(in.at[1])); did.push_back(t); }
        else if (name == "SetBlipSprite") { std::snprintf(t, sizeof(t), "sprite %d %08X %d", int(in.at[0]), uint32_t(in.at[1]), int(in.at[2] & 1)); did.push_back(t); }
        else if (name == "BlipOverrideColour") { std::snprintf(t, sizeof(t), "colour %d %d %08X", int(in.at[0]), int(in.at[1] & 1), uint32_t(in.at[2])); did.push_back(t); }
        else if (name == "SetNewWaypointAtCoord") { way = true; std::snprintf(t, sizeof(t), "go %.0f %.0f", f(in.at[0]), f(in.at[1])); did.push_back(t); }
        else if (name == "SetWaypointOff") { way = false; did.push_back("stay"); }
        else if (name == "IsWaypointActive") ret[0] = way;
        else if (name == "RemoveBlip") did.push_back("gone");
        else if (name == "GetBlipCoords") { const float v[3] = {float(there.x), float(there.y), float(there.z)}; std::memcpy(ret, v, 12); }
        return true;
    };
    const auto took = [&](const std::vector<std::string>& want) { const bool same = did == want; if (!same) for (const auto& d : did) std::printf("      %s\n", d.c_str()); did.clear(); return same; };
    const bool ran = c.Run("atlas", R"LUA(
        shop = AddBlipForCoord(10.0, 20.0, 30.0)
        SetBlipSprite(shop, 52) SetBlipColour(shop, 2)
        BeginTextCommandSetBlipName('STRING') AddTextComponentSubstringPlayerName('~g~Tienda') EndTextCommandSetBlipName(shop)
        print('sprite', GetBlipSprite(shop), GetBlipColour(shop), shop)
        RegisterCommand('dot', function() dot = AddBlipForCoord(vector3(1.0, 2.0, 3.0)) SetBlipColour(dot, 1) SetBlipColour(dot, 1) end)
        RegisterCommand('area', function() local a = AddBlipForRadius(1.0, 2.0, 3.0, 50.0) SetBlipColour(a, 1) SetBlipAlpha(a, 128) print('none', AddBlipForRadius(1.0, 2.0, 3.0, 0.0)) end)
        RegisterCommand('route', function() SetBlipRoute(shop, true) print('way', DoesBlipHaveGpsRoute(shop), DoesBlipHaveGpsRoute(dot)) end)
        RegisterCommand('noroute', function() SetBlipRoute(dot, false) SetBlipRoute(shop, false) print('way', DoesBlipHaveGpsRoute(shop)) end)
        RegisterCommand('point', function() SetNewWaypoint(70.5, -80.0) end)
        RegisterCommand('pulse', function() PulseBlip(dot) end)
        RegisterCommand('chase', function() prey = AddBlipForEntity(PlayerPedId()) SetBlipRoute(prey, true) end)
        RegisterCommand('drop', function() RemoveBlip(shop) print('left', GetBlipSprite(shop)) end)
        RegisterCommand('none', function() RemoveBlip(nil) SetBlipColour(nil, 1) SetBlipRoute(nil, true) print('went on', DoesBlipExist(nil)) end)
    )LUA");
    Check(ran && took({"BlipAddForCoords 19365607", "+41 FAAB68A9", "colour 41 1 41DD2EAF", "-41 FAAB68A9", "+41 B10E6543", "sprite 41 " + [] { char t[16]; std::snprintf(t, sizeof(t), "%08X", mk::HashOf("blip_store_convenience")); return std::string(t); }() + " 1",
        "colour 41 0 00000000", "+41 7CB769AB"}) && c.link.markNames[41] == "Tienda" && c.Said("sprite\t52\t2\t41"), "map: a shop of FiveM is the one of this game, green and with its name");
    const auto order = [&](const char* what, int steps = 2) { c.world.OfferCommand(what); c.Step(steps); };
    order("/dot");
    Check(took({"BlipAddForCoords 19365607", "+42 FAAB68A9", "colour 42 1 41DD2EAF", "colour 42 1 333FC632"}), "map: a dot with its colour, and nothing twice");
    order("/area");
    Check(took({"BlipAddForRadius 3ED1133E", "+43 6D6BE4B8"}) && c.Said("none\t0"), "map: an area of a red colour");
    order("/route");
    Check(took({"go 10 20"}) && c.Said("way\ttrue\tfalse"), "map: the way to a mark");
    order("/noroute");
    Check(took({"stay"}) && c.Said("way\tfalse"), "map: only the one that has the way takes it away");
    order("/point");
    Check(took({"go 70 -80"}) || took({"go 71 -80"}), "map: a destination by itself");
    order("/pulse", 1);
    const bool pulses = took({"+42 D34253F0"});
    c.Step(260);
    Check(pulses && took({"-42 D34253F0"}), "map: a pulse ends by itself");
    order("/chase");
    const bool after = took({"BlipAddForEntity 19365607", "+44 FAAB68A9", "colour 44 1 41DD2EAF", "go 100 200"});
    there.x = 110;
    c.Step(150);
    const bool quiet = did.empty();
    there.x = 400;
    c.Step(150);
    Check(after && quiet && took({"go 400 200"}), "map: the way follows who moves, and not for a few metres");
    way = false;
    c.Step(150);
    there.x = 900;
    c.Step(150);
    Check(did.empty(), "map: when the player arrives, it ends");
    order("/drop");
    Check(took({"gone"}) && c.Said("left\t0"), "map: one that goes away");
    order("/none");
    Check(did.empty() && c.Said("went on\tfalse"), "map: a mark that was never made is none, and the script goes on");
    c.Stop("atlas");
    c.Step(3);
    Check(took({"gone", "gone", "gone"}), "map: the marks of a resource go away with it");
}

/// The marks on the ground: objects of the game when they can be, drawn when not.
static void Ground() {
    namespace gr = scarlett::ground;
    namespace mk = scarlett::marks;
    Check(gr::ColourOf(0xFF0000) == mk::kPaints[mk::kRed].dot && gr::ColourOf(0x0096FF) == mk::kPaints[mk::kBlue].dot && gr::ColourOf(0xFFFF00) == mk::kPaints[mk::kYellow].dot && gr::ColourOf(0xFF86B4) == 0 && gr::ColourOf(0x000000) == 0,
        "ground: a colour that looks like one of the game, and one that does not");
    {
        gr::Spec s;
        s.at[0] = 10, s.at[1] = 20, s.at[2] = 30, s.size[2] = 0.5f, s.colour = 7, s.alpha = 0.25f;
        gr::Object o = gr::Object::Model(s);
        const auto* p = static_cast<const uint8_t*>(o.Get());
        const auto f = [&](size_t at) { float v; std::memcpy(&v, p + at, 4); return v; };
        const auto u = [&](size_t at) { uint32_t v; std::memcpy(&v, p + at, 4); return v; };
        const uint64_t* table = *reinterpret_cast<const uint64_t* const*>(p);
        Check(reinterpret_cast<uintptr_t>(p) % 16 == 8 && table[2] == 0x5BEAAD65474B79D6ull && u(0x08) == 0x94FDAE17 && f(0x18) == 10 && f(0x20) == 30 && u(0x28) == 7 && f(0x48) == 1 && f(0x50) == 0.5f && f(0x58) == 0.25f, "ground: the object of a mark, as the game reads it");
        gr::Object q = gr::Object::Point(1, 2, 3, true);
        const auto* d = static_cast<const uint8_t*>(q.Get());
        Check(reinterpret_cast<uintptr_t>(d) % 16 == 8 && (*reinterpret_cast<const uint64_t* const*>(d))[2] == 0xE13A804E0E7E7522ull && d[0x18] == 1 && d[0x19] == 1 && d[0x1A] == 1, "ground: and the one of a point of a race");
    }
    Client c(L"ground");
    c.Join();
    c.link.play = [&](const std::string& name, const Cells&, uint64_t* ret) {
        if (name == "GetEntityCoords") { const float v[3] = {1, 2, 3}; std::memcpy(ret, v, 12); }
        if (name == "GetScreenCoordFromWorldCoord") ret[0] = 1;
        return true;
    };
    c.Run("floor", R"LUA(
        red, pink, moves, n = true, false, false, 0
        CreateThread(function() while true do Wait(0)
            n = n + 1
            if red then DrawMarker(1, 1.0, 2.0, 2.0, 0,0,0, 0,0,0, 1.5, 1.5, 0.5, 255, 0, 0, 128) end
            if pink then DrawMarker(1, 1.0, 4.0, 2.0, 0,0,0, 0,0,0, 1.5, 1.5, 0.5, 255, 134, 180, 128) end
            if moves then DrawMarker(1, 1.0, 4.0 + n / 10, 2.0, 0,0,0, 0,0,0, 1.5, 1.5, 0.5, 255, 0, 0, 128) end
        end end)
        RegisterCommand('set', function(_, a) red, pink, moves = a[1] == 'red', a[1] == 'pink', a[1] == 'moves' end)
        RegisterCommand('tell', function() print('told', ScarlettGameNotice('big', 'You won', '1:23', 4.0), ScarlettGameNotice('big', 'Again'), (pcall(ScarlettGameNotice, 'huge', 'x'))) end)
        RegisterCommand('ask', function()
            one, two, three = ScarlettPrompt('Knock'), ScarlettPrompt('Open', vector3(5.0, 6.0, 7.0)), ScarlettPrompt('Jump', 22)
            print('asked', one, two, three, ScarlettPrompt(''), (pcall(ScarlettPrompt, 'x', 8)), (pcall(ScarlettPrompt, 'x', 9999)))
            CreateThread(function() while true do for _, p in ipairs({ one, two, three }) do if ScarlettPromptPressed(p) then print('down', p) end end Wait(0) end end)
        end)
        RegisterCommand('unask', function() ScarlettRemovePrompt(one) ScarlettRemovePrompt(77) end)
        RegisterCommand('race', function() first = CreateCheckpoint(0, 1.0, 2.0, 3.0, 9.0, 9.0, 9.0, 5.0, 255, 255, 0, 100, 0) last = CreateCheckpoint(4, vector3(5.0, 6.0, 7.0), vector3(0.0, 0.0, 0.0), 5.0, 255, 255, 0, 100, 0) print('points', first, last) DeleteCheckpoint(last) end)
    )LUA");
    c.Step(6);
    Check(c.link.standing.size() == 1 && c.link.standing.begin()->second.size[0] == 1.5f && c.link.standing.begin()->second.alpha > 0.49f, "ground: a red circle that stays is an object");
    c.Step(2000);
    Check(c.link.standing.size() == 1 && c.link.objectId == 2, "ground: and it is made again now and then, because the game may have taken it away");
    c.world.OfferCommand("/set moves");
    c.Step(20);
    Check(c.link.standing.empty(), "ground: one that moves is drawn, and one that nobody draws goes away");
    c.world.OfferCommand("/set pink");
    c.Step(20);
    Check(c.link.standing.empty(), "ground: a colour that the game does not have is drawn");
    c.link.noObjects = true;
    c.world.OfferCommand("/set red");
    c.Step(20);
    Check(c.link.standing.empty() && c.link.ground.There() == 0, "ground: when the game does not want it, it is drawn");
    c.link.noObjects = false;
    c.Step(400);
    const bool again = c.link.standing.size() == 1;
    c.world.OfferCommand("/race");
    c.Step(3);
    Check(again && c.Said("points\t901\t902") && c.link.points.size() == 1 && !c.link.points[0].second, "ground: the points of a race");
    c.link.buttonsDown = {2};
    c.world.OfferCommand("/ask");
    c.Step(2);
    const auto& shown = c.link.buttons;
    Check(shown.size() == 3 && shown.at(1).said == "Knock" && shown.at(1).control == scarlett::prompts::kUse && shown.at(2).stands && shown.at(2).at.y == 6.0f && shown.at(3).control != scarlett::prompts::kUse && shown.at(3).control != 0,
          "buttons: one in the corner, one that stands and one with another control");
    Check(c.Said("asked\t1\t2\t3\tfalse\tfalse\tfalse"), "buttons: none without words, and none with a control that is not there");
    c.link.buttonsDown = {1, 2};
    c.Step(5);  // what the game says at the end of a frame is heard in the next one
    Check(c.Times("down\t1") == 4 && c.Times("down\t2") == 0, "buttons: the corner says each press, and one that was down when it was put is not one");
    c.link.buttonsDown.clear();
    c.Step(2);
    c.link.buttonsDown = {2};
    c.Step(6);
    Check(c.Times("down\t2") == 1, "buttons: one that stands says it once while it stays down");
    c.link.buttonsDown.clear();
    c.link.buttons.erase(2);  // the game took it away
    c.Step(60);
    Check(shown.size() == 3 && shown.count(4) != 0 && shown.at(4).said == "Open", "buttons: and it is put again");
    c.world.OfferCommand("/unask");
    c.Step(2);
    Check(shown.size() == 2 && shown.count(1) == 0, "buttons: one goes when it is told");
    // The list of the game.
    uint32_t pressing = 0;
    const auto usual = c.link.play;
    c.link.play = [&, usual](const std::string& name, const Cells& cells, uint64_t* ret) {
        if (name == "IsControlJustPressed") { ret[0] = cells.at[1] == pressing && pressing != 0; return true; }
        return usual(name, cells, ret);
    };
    const auto press = [&](int button) { pressing = scarlett::lists::kButtons[button]; c.Step(1); pressing = 0; c.Step(2); };
    c.Run("shelf", R"LUA(
        RegisterCommand('shelf', function(_, a)
            print('open', ScarlettGameList({ 'Water', '~r~Bread~s~', 'Gum' }, tonumber(a[1]), a[2] and vector3(40.0, 5.0, 6.0) or nil), (pcall(ScarlettGameList, { '' })), (pcall(ScarlettGameList, { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13 })))
        end)
        RegisterCommand('shut', function() print('shut', ScarlettGameList()) end)
        CreateThread(function() while true do local got = ScarlettGameListAnswer() if got ~= nil then print('took', got) end Wait(0) end end)
    )LUA");
    c.world.OfferCommand("/shelf 2");
    c.Step(3);
    Check(c.link.listing == "Water|*Bread|Gum" && c.Said("open\ttrue\tfalse\tfalse"), "list: with its rows, and the one that is chosen");
    press(1);
    Check(c.link.listing == "Water|Bread|*Gum", "list: down");
    press(1);
    press(2);
    Check(c.link.listing == "*Water|Bread|Gum" && c.Said("took\t1"), "list: after the last comes the first, and the one that is taken is told");
    press(0);
    press(2);
    Check(c.link.listing == "Water|Bread|*Gum" && c.Said("took\t3"), "list: up, and the list stays open until its resource closes it");
    c.pages.forGame = false;
    press(2);
    c.pages.forGame = true;
    Check(c.Times("took\t") == 2, "list: not while somebody writes");
    press(3);
    Check(c.link.listing.empty() && c.Said("took\tfalse"), "list: back closes it");
    c.world.OfferCommand("/shelf 9 there");
    c.Step(3);
    Check(c.link.listing == "Water|Bread|*Gum@40", "list: standing at a place");
    c.Run("other", "RegisterCommand('other', function() ScarlettGameList({ 'One' }) end) RegisterCommand('othershut', function() ScarlettGameList() end)");
    c.world.OfferCommand("/other");
    c.Step(4);
    Check(c.link.listing == "*One" && c.Times("took\tfalse") == 2, "list: another resource opens its own, and the first hears it");
    c.world.OfferCommand("/shut");
    c.Step(3);
    Check(c.link.listing == "*One", "list: nobody closes the one of another");
    c.Stop("other");
    c.Step(3);
    Check(c.link.listing.empty(), "list: it goes with its resource");
    c.link.play = usual;

    c.world.OfferCommand("/tell");
    c.Step(3);
    Check(c.Said("told\ttrue\tfalse\tfalse") && c.link.gameNotices == std::vector<std::string>{"big|You won|1:23|4"}, "ground: a notice of the game, and not two at once");
    c.Stop("floor");
    c.Step(4);
    Check(c.link.standing.empty() && c.link.points.empty(), "ground: nothing stays when the resource stops");
}

/// The bones of a person by the numbers of GTA V, as every resource that hangs something from a hand has them.
static void Bones() {
    namespace bn = scarlett::bones;
    // The ones that the executable itself turns from a name, and some of GTA V that were always the hash of theirs.
    Check(bn::TagOf("SKEL_Head") == 21030 && bn::TagOf("skel_r_hand") == 22798 && bn::TagOf("SKEL_L_Hand") == 34606 && bn::TagOf("SKEL_Pelvis") == 56200, "bones: a number comes from the name");
    Check(bn::TagOf("IK_R_Hand") == 6286 && bn::TagOf("IK_Head") == 12844 && bn::TagOf("MH_L_Knee") == 46078, "bones: some are the same in both games");
    bool apart = true, ordered = true, comesBack = true;
    for (const bn::Old& o : bn::kOld) {
        for (const bn::Old& other : bn::kOld) apart = apart && (bn::TagOf(other.name) != o.tag || other.name == o.name);
        ordered = ordered && (&o == bn::kOld || (&o)[-1].tag < o.tag);
        comesBack = comesBack && bn::TagOf(bn::OldOf(bn::ToGtaV(bn::TagOf(o.name)))->name) == bn::TagOf(o.name);
    }
    Check(apart && ordered && comesBack, "bones: no number means one bone there and another one here");
    Check(bn::FromGtaV(31086).first == 21030 && bn::FromGtaV(777).first == 777 && bn::ToGtaV(21030) == 31086 && bn::ToGtaV(22798) == 57005, "bones: there and back");

    Client c(L"bones");
    c.Join();
    int64_t at = 0;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        if (name == "GetPedBoneIndex") { const int32_t t = int32_t(in.at[2]); ret[0] = uint64_t(t == 21030 ? 40 : t == 22798 ? 60 : t == 14414 ? 20 : t == 777 ? 7 : 0xFFFFFFFFull); return true; }
        if (name == "GetPedBoneCoords") { at = int64_t(in.at[2]); return true; }
        if (name == "GetPedLastDamageBone") { ret[0] = 1; *reinterpret_cast<uint64_t*>(in.at[2]) = 21030; return true; }
        return false;
    };
    Check(c.Run("bones", R"LUA(
        local ped = PlayerPedId()
        print('hand', GetPedBoneIndex(ped, 28422), GetPedBoneIndex(ped, 57005), GetPedBoneIndex(ped, 31086), GetPedBoneIndex(ped, 24818), GetPedBoneIndex(ped, 0), GetPedBoneIndex(ped, 60309), GetPedBoneIndex(ped, 777))
        local was, bone = GetPedLastDamageBone(ped)
        print('shot', was, bone)
        GetPedBoneCoords(ped, 0x796E, 0.0, 0.0, 0.1)
    )LUA") && c.Said("hand\t60\t60\t40\t20\t0\t-1\t7") && c.Said("shot\ttrue\t31086") && at == 21030, "bones: the hand, the head and where the shot went in, for a resource of FiveM");
    at = 0;
    Check(c.Run("here", "print('here', GetPedBoneIndex(PlayerPedId(), 31086), GetPedBoneIndex(PlayerPedId(), 21030))", "meta scarlett_dialect gta6\n") && c.Said("here\t-1\t40"), "bones: a resource of this game says the ones of this game");
}

static void FiveM() {
    // Controls by their number: keyboard and pad, with the chat open, and turned off by another resource.
    {
        Client c(L"controls");
        c.Join();
        Check(c.Run("controls", R"LUA(
            RegisterCommand('off', function() off = not off end)
            CreateThread(function() while true do
                if off then DisableControlAction(0, 38, true) end
                if IsControlJustPressed(0, 38) then print('E pressed') end
                if IsControlJustReleased(0, 38) then print('E released') end
                if IsDisabledControlJustPressed(0, 38) then print('E anyway') end
                if IsControlPressed(0, 24) then print('attack', GetControlNormal(0, 24), GetControlValue(0, 24)) end
                Wait(0)
            end end)
            print('button', GetControlInstructionalButton(0, 38, true), IsControlEnabled(0, 38), IsControlReleased(0, 38), GetControlNormal(0, 200))
            print('bad', pcall(IsControlPressed, 0))
        )LUA") && c.Said("button\tt_E\ttrue\ttrue\t0.0") && c.Said("bad\tfalse"), "fivem: controls by their number");
        c.Step(3);
        const auto count = [&](const std::string& what) { return std::count_if(c.link.log.begin(), c.link.log.end(), [&](const std::string& l) { return l.size() >= what.size() && l.compare(l.size() - what.size(), what.size(), what) == 0; }); };
        const auto press = [&](int key) { c.pages.down.insert(key); c.Step(4); c.pages.down.erase(key); c.Step(3); };
        press('E');
        Check(count("E pressed") == 1 && count("E released") == 1 && count("E anyway") == 1, "fivem: one press, one time");
        press(kPadCode + 8);
        Check(count("E pressed") == 2, "fivem: and with the button of the pad");
        press(VK_LBUTTON);
        Check(c.Said("attack\t1.0\t254"), "fivem: how much, of a button");
        c.world.OfferCommand("/off");
        c.Step(2);
        press('E');
        Check(count("E pressed") == 2 && count("E anyway") == 3 && c.link.called == "DisableControlAction" && c.link.last.at[1] == 0xE6360A8Eu, "fivem: turned off, also in the game, and still heard by who asks for it");
        c.world.OfferCommand("/off");
        c.Step(2);
        c.pages.forGame = false;
        press('E');
        Check(count("E pressed") == 2, "fivem: what is written in the chat is not a control");
        c.pages.forGame = true;
        c.link.answer[0] = 0x3F000000;
        Check(c.Run("look", "print('look', GetControlNormal(0, 1), IsControlPressed(0, 'INPUT_X'))") && c.Said("look\t0.5\ttrue"), "fivem: a stick and a name are the ones of the game");
        c.link.answer[0] = 0;
        // Nothing of this is there for the resources of VI-MP.
        Check(c.Run("vimp", "print('vimp', DrawRect, DoScreenFadeOut, SetBlipColour, Sin, pcall(IsControlPressed, 0, 38))", "meta scarlett_dialect gta6\n") && c.Said("vimp\tnil\tnil\tnil\tnil\ttrue"), "fivem: not for the resources of VI-MP");
    }
    // The screen goes dark and comes back.
    {
        Client c(L"fades");
        c.Join();
        Check(c.Run("fades", R"LUA(
            RegisterCommand('dark', function() DoScreenFadeOut(100) end)
            RegisterCommand('light', function() DoScreenFadeIn(100) end)
            RegisterCommand('how', function() print('how', IsScreenFadedOut(), IsScreenFadedIn(), IsScreenFadingOut(), IsScreenFadingIn()) end)
        )LUA"), "fivem: a resource with the screen");
        const auto how = [&] { c.link.log.clear(); c.world.OfferCommand("/how"); c.Step(1); for (const std::string& l : c.link.log) if (l.find("how\t") != std::string::npos) return l.substr(l.find("how\t") + 4); return std::string(); };
        Check(how() == "false\ttrue\tfalse\tfalse", "fivem: it begins with its light");
        c.world.OfferCommand("/dark");
        c.Step(4);
        const float half = c.link.shapes.empty() ? 0 : c.link.shapes.back().alpha;
        Check(half > 0.2f && half < 0.8f && c.link.shapes.back().fade && how() == "false\tfalse\ttrue\tfalse", "fivem: it goes dark little by little");
        c.Step(8);
        Check(!c.link.shapes.empty() && c.link.shapes.back().alpha == 1 && c.link.shapes.back().w == 1 && how() == "true\tfalse\tfalse\tfalse", "fivem: dark");
        c.world.OfferCommand("/light");
        c.Step(12);
        Check(c.link.shapes.empty() && how() == "false\ttrue\tfalse\tfalse", "fivem: and light again");
        c.world.OfferCommand("/dark");
        c.Step(12);
        c.now += 61000;
        c.Step(2);
        Check(c.Said("the screen was dark for 60 seconds"), "fivem: nobody stays blind");
        c.Step(40);
        Check(c.link.shapes.empty(), "fivem: the picture came back by itself");
        c.world.OfferCommand("/dark");
        c.Step(12);
        c.Stop("fades");
        c.Step(40);
        Check(c.link.shapes.empty(), "fivem: and when the resource that did it stops");

        // The server turns off one of the functions that are made here, or all of them, with /natives. A resource that has it already too.
        Check(c.Run("closed", "RegisterCommand('fade', function() print('fade', pcall(IsScreenFadedOut)) print('control', pcall(IsControlPressed, 0, 38)) print('idle', pcall(SetPedComponentVariation, 1, 1, 1, 1, 1)) end, false)"), "off: a resource with them");
        const auto ask = [&](const char* off) { c.link.log.clear(); c.link.called.clear(); c.Convar("scarlett_natives_off", off); c.world.OfferCommand("/fade"); c.Step(2); };
        ask("isscreenfadedout");
        Check(c.Said("fade\tfalse") && c.Said("IsScreenFadedOut is turned off in this server") && c.Said("control\ttrue") && c.Said("idle\ttrue") && c.link.called.empty(), "off: one of FiveM, by its name");
        ask("fivem");
        Check(c.Said("fade\ttrue") && c.Said("control\ttrue") && c.link.called == "IsControlPressed" && c.Said("SetPedComponentVariation is turned off in this server"), "off: all of FiveM, and the one of the game takes its place when there is one");
        ask("");
        Check(c.Said("fade\ttrue\tfalse") && c.Said("idle\ttrue"), "off: and back again");
    }
    // The places of GTA V: nobody falls because of them.
    {
        Client c(L"landing");
        float at[3] = {10, 20, 5}, ground = 3;
        bool frozen = false, loaded = true, under = true, car = false, posing = false;
        std::function<bool()> wet = [] { return false; };
        const auto number = [](uint64_t v) { return detail::CellFloat(v); };
        c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
            if (in.at[0] == c.link.other.lo && n == "GetEntityCoords") { ret[0] = 0; ret[1] = detail::FloatCell(190); }
            else if (in.at[0] == c.link.other.lo && n == "FreezeEntityPosition") posing = in.at[2] != 0;
            else if (n == "GetEntityCoords") { ret[0] = detail::FloatCell(at[0]) | detail::FloatCell(at[1]) << 32; ret[1] = detail::FloatCell(at[2]); }
            else if (n == "SetEntityCoords" || n == "SetEntityCoordsNoOffset") { at[0] = number(in.at[2]); at[1] = number(in.at[2] >> 32); at[2] = number(in.at[3]); }
            else if (n == "FreezeEntityPosition") frozen = in.at[2] != 0;
            else if (n == "HasCollisionLoadedAroundEntity") ret[0] = loaded;
            else if (n == "IsEntityInWater") ret[0] = wet();
            else if (n == "IsPedInAnyVehicle") ret[0] = car;
            else if (n == "GetGroundZFor_3dCoord") {
                const uint64_t found[2] = {detail::FloatCell(ground), 0};
                ret[0] = under && loaded && number(in.at[1]) >= ground;
                std::memcpy(reinterpret_cast<void*>(in.at[2]), found, sizeof(found));
            }
            return true;
        };
        const auto stands = [&](float x, float y, float z) { return std::fabs(at[0] - x) < 0.01f && std::fabs(at[1] - y) < 0.01f && std::fabs(at[2] - z) < 0.01f; };
        const auto go = [&](const char* order, int frames) { c.link.log.clear(); c.world.OfferCommand(order); c.Step(frames); };
        c.Join();
        Check(c.Run("spawn", R"(
            RegisterCommand('go', function(_, a) SetEntityCoords(PlayerPedId(), tonumber(a[1]) + 0.0, tonumber(a[2]) + 0.0, tonumber(a[3]) + 0.0, false, false, false, false) end, false)
            RegisterCommand('scene', function()
                FreezeEntityPosition(PlayerPedId(), true)
                SetEntityCoordsNoOffset(PlayerPedId(), 500.0, 500.0, 90.0, false, false, false)
                Wait(8000)
                FreezeEntityPosition(PlayerPedId(), false)
            end, false)
        )"), "landing: a resource that moves the player");
        go("/go 12 22 5", 60);
        Check(stands(12, 22, 5) && !frozen && c.link.log.empty(), "landing: a short step is left as it is");
        go("/go 222 -864 30", 3);
        Check(stands(222, -864, 30) && frozen, "landing: after a jump the player waits for the ground");
        c.Step(120);
        Check(stands(222, -864, 4.05f) && !frozen && c.Said("26 metres over the ground") && !c.Said("chat"), "landing: and is put on it");
        ground = 40;
        go("/go -500 0 10", 120);
        Check(stands(-500, 0, 41.05f) && !frozen && c.Said("31 metres under the ground"), "landing: also when the place is under it");
        ground = 9.2f;
        go("/go 300 300 10", 120);
        Check(stands(300, 300, 10) && !frozen && c.link.log.empty(), "landing: a place that is right is not touched");
        // The streets take their time.
        loaded = false;
        go("/go 900 900 30", 180);
        Check(stands(900, 900, 30) && frozen, "landing: it waits for the streets");
        loaded = true;
        c.Step(120);
        Check(stands(900, 900, 10.25f) && !frozen, "landing: until they are there");
        // Where there is nothing, or water: back.
        under = false;
        go("/go 5000 5000 30", 300);
        Check(at[0] == 900 && c.Said("there is no ground") && c.Said("chat spawn put you at a place of the map of GTA V"), "landing: no ground, so the player goes back and is told");
        under = true;
        c.Step(120);
        Check(stands(900, 900, 10.25f) && !frozen, "landing: and stands where it was");
        wet = [&] { return at[0] > 4000; };
        go("/go 6000 0 30", 30);
        Check(at[0] == 6000, "landing: the bottom of the sea looks like ground");
        c.Step(300);
        Check(stands(900, 900, 10.25f) && !frozen && c.Said("there is water") && !c.Said("chat"), "landing: but nobody is left there. It is told only once");
        wet = [] { return false; };
        // A scene that keeps the character still is not touched until it ends.
        ground = 70;
        go("/scene", 200);
        Check(stands(500, 500, 90) && frozen, "landing: a scene keeps its height");
        c.Step(500);
        Check(stands(500, 500, 71.05f) && !frozen, "landing: and when it ends the player is put on the ground");
        // The one of ESX: it does not keep the character still, but its camera is already there.
        Check(c.Run("film", R"(
            RegisterCommand('film', function()
                SetEntityCoords(PlayerPedId(), -200.0, 500.0, 170.0, false, false, false, false)
                RenderScriptCams(true, false, 1, true, true)
                Wait(3000)
                RenderScriptCams(false, false, 1, true, true)
            end, false)
            RegisterCommand('pose', function(_, a) RenderScriptCams(a[1] == 'on', false, 1, true, true) FreezeEntityPosition(GetPlayerPed(GetPlayerFromServerId(4)), false) end, false)
        )"), "landing: a resource with its own camera");
        go("/film", 100);
        Check(stands(-200, 500, 170) && frozen, "landing: the character stays where the camera looks");
        c.Step(250);
        Check(stands(-200, 500, 71.05f) && !frozen, "landing: and goes to the ground after it");
        c.Player(4, "ana", "Ana");
        go("/pose on", 2);
        Check(posing && !frozen, "landing: who poses for that camera does not fall out of the picture");
        go("/pose off", 2);
        Check(!posing, "landing: without a camera it is as the resource says");
        car = true;
        go("/go 0 0 200", 120);
        Check(stands(0, 0, 200) && !frozen, "landing: not in a car");
        car = false;
        c.Convar("scarlett_landing", "off");
        go("/go 800 0 200", 120);
        Check(stands(800, 0, 200) && !frozen && c.link.log.empty(), "landing: the server turns it off");
        c.Convar("scarlett_landing", "");
        loaded = false;
        go("/go -800 0 200", 20);
        Check(frozen, "landing: and on");
        c.Stop("spawn");
        loaded = true;
        c.Step(120);
        Check(stands(-800, 0, 71.05f) && !frozen, "landing: the resource stops, but the player is not left in the air");
        // Who kept the character still is no longer here.
        Check(c.Run("hold", "RegisterCommand('hold', function() FreezeEntityPosition(PlayerPedId(), true) SetEntityCoords(PlayerPedId(), 1500.0, 0.0, 95.0, false, false, false, false) end, false)"), "landing: one that never lets go");
        go("/hold", 200);
        Check(stands(1500, 0, 95) && frozen, "landing: it keeps the player");
        c.Stop("hold");
        c.Step(120);
        Check(stands(1500, 0, 71.05f) && !frozen, "landing: until it stops");
        c.Run("last", "SetEntityCoords(PlayerPedId(), -1500.0, 0.0, 95.0, false, false, false, false)");
        c.Step(2);
        Check(frozen, "landing: one more");
        c.world.StopAll();
        Check(!frozen, "landing: nobody stays still when the session ends");
    }
    // A resource that keeps the player still, or has its own camera, and stops without giving them back.
    {
        Client c(L"holds");
        c.Join();
        bool frozen = false, films = false;
        c.link.play = [&](const std::string& n, const Cells& in, uint64_t*) {
            if (n == "FreezeEntityPosition") frozen = in.at[2] != 0;
            else if (n == "RenderScriptCams") films = in.at[0] != 0;
            return true;
        };
        const char* const source = "FreezeEntityPosition(PlayerPedId(), true) RenderScriptCams(true, false, 1, true, true)";
        Check(c.Run("holds", source) && frozen && films, "holds: a resource keeps the player still, with its own camera");
        c.Stop("holds");
        c.Step(2);
        Check(!frozen && !films, "holds: it stops, and the player has both back");
        Check(c.Run("again", source) && frozen && films, "holds: another one");
        c.world.StopAll();
        Check(!frozen && !films, "holds: and so does the end of the session");
    }
    // Texts, help, notices and marks.
    {
        Client c(L"texts");
        c.Join();
        c.link.play = [](const std::string& n, const Cells& cells, uint64_t* ret) {
            if (n != "GetScreenCoordFromWorldCoord") return false;
            float x = 0, y = 0;
            const uint32_t lo = uint32_t(cells.at[0]), hi = uint32_t(cells.at[0] >> 32);
            std::memcpy(&x, &lo, 4); std::memcpy(&y, &hi, 4);
            const float sx = 0.5f + x / 100, sy = 0.5f + y / 100;
            std::memcpy(reinterpret_cast<void*>(cells.at[2]), &sx, 4);
            std::memcpy(reinterpret_cast<void*>(cells.at[3]), &sy, 4);
            ret[0] = x < 50;
            return true;
        };
        Check(c.Run("texts", R"LUA(
            AddTextEntry('HOLA', 'Hola ~g~~a~~s~, tienes ~1~')
            RegisterKeyMapping('garage', 'x', 'keyboard', 'F6')
            CreateThread(function() while true do
                SetTextFont(4) SetTextScale(0.0, 0.5) SetTextColour(255, 0, 0, 128) SetTextCentre(true) SetTextOutline()
                BeginTextCommandDisplayText('HOLA') AddTextComponentSubstringPlayerName('Ana') AddTextComponentInteger(5) EndTextCommandDisplayText(0.5, 0.25)
                SetTextEntry('STRING') AddTextComponentString('Una~n~Dos') DrawText(0.1, 0.1)
                SetDrawOrigin(10.0, 0.0, 0.0, 0) SetTextEntry('STRING') AddTextComponentString('Lejos') DrawText(0.0, 0.0) DrawRect(0.0, 0.0, 0.1, 0.05, 1, 2, 3, 255) ClearDrawOrigin()
                SetDrawOrigin(60.0, 0.0, 0.0, 0) SetTextEntry('STRING') AddTextComponentString('Detras') DrawText(0.0, 0.0) ClearDrawOrigin()
                DrawMarker(1, 5.0, 5.0, 0.0, 0, 0, 0, 0, 0, 0, 2.0, 2.0, 1.0, 0, 255, 0, 200, false, true, 2, false, nil, nil, false)
                DrawMarker(1, 500.0, 5.0, 0.0, 0, 0, 0, 0, 0, 0, 2.0, 2.0, 1.0, 0, 255, 0, 200)
                DrawLine(vector3(0, 0, 0), vector3(10, 0, 0), 255, 255, 255, 255)
                Wait(0)
            end end)
            RegisterCommand('help', function() BeginTextCommandDisplayHelp('STRING') AddTextComponentSubstringPlayerName('Pulsa ~INPUT_CONTEXT~ o ~INPUT_' .. ('%08X'):format((GetHashKey('garage') & 0xFFFFFFFF) | 0x80000000) .. '~') EndTextCommandDisplayHelp(0, false, true, 1000) end)
            RegisterCommand('note', function() BeginTextCommandThefeedPost('STRING') AddTextComponentSubstringPlayerName('Has cobrado') print('note', EndTextCommandThefeedPostMessagetext('CHAR', 'CHAR', false, 1, 'Banco', 'Nomina')) end)
            RegisterCommand('sub', function() BeginTextCommandPrint('STRING') AddTextComponentSubstringPlayerName('Ve al garaje') EndTextCommandPrint(1000, true) end)
            BeginTextCommandGetWidth('STRING') AddTextComponentString('iiii') local little = EndTextCommandGetWidth(true)
            BeginTextCommandGetWidth('STRING') AddTextComponentString('MMMM') print('wide', little < EndTextCommandGetWidth(true), GetLabelText('HOLA'), GetLabelText('NADA'))
        )LUA") && c.Said("wide\ttrue\tHola ~g~~a~~s~, tienes ~1~\tNULL"), "fivem: texts of the screen");
        c.Step(2);
        const Shape* t = TextNamed(c.link.shapes, "Hola Ana, tienes 5");
        Check(t && t->part && t->x == 0.5f && t->y == 0.25f && t->align == 1 && t->edge == 2 && t->colour == 0xFF0000 && std::fabs(t->alpha - 0.5f) < 0.01f && t->inks.size() == 2 && t->inks[0].first == 5 && t->inks[1].first == 8 && t->inks[1].second == 0xFF0000,
              "fivem: with its style, its parts and its colours");
        const Shape *one = TextNamed(c.link.shapes, "Una"), *two = TextNamed(c.link.shapes, "Dos"), *there = TextNamed(c.link.shapes, "Lejos");
        Check(one && two && one->align == 0 && one->colour == 0xFFFFFF && two->y > one->y, "fivem: the next text begins without a style, and in two lines");
        Check(there && std::fabs(there->x - 0.6f) < 0.001f && !TextNamed(c.link.shapes, "Detras") && std::count_if(c.link.shapes.begin(), c.link.shapes.end(), [](const Shape& s) { return s.kind == Shape::Box && s.colour == 0x010203; }) == 1, "fivem: over a place of the world, and nothing when it is behind");
        Check(std::count_if(c.link.shapes.begin(), c.link.shapes.end(), [](const Shape& s) { return s.kind == Shape::Area; }) == 3, "fivem: a mark on the ground, a line, and not the mark that is far");
        for (const char* order : {"/help", "/note", "/sub"}) c.world.OfferCommand(order);
        c.Step(2);
        Check(TextNamed(c.link.shapes, "Pulsa [E] o [F6]") && TextNamed(c.link.shapes, "Banco: Nomina") && TextNamed(c.link.shapes, "Has cobrado") && TextNamed(c.link.shapes, "Ve al garaje") && c.Said("note\t1"), "fivem: help with its keys, a notice and a line below");
        c.now += 1100;
        c.Step(2);
        Check(!TextNamed(c.link.shapes, "Pulsa [E] o [F6]") && !TextNamed(c.link.shapes, "Ve al garaje") && TextNamed(c.link.shapes, "Has cobrado"), "fivem: each one stays its time");
        c.Stop("texts");
        c.now += 6000;
        c.Step(2);
        Check(c.link.shapes.empty(), "fivem: nothing stays");
    }
    // The two of GTA Online, what does nothing, and what goes with another name.
    {
        Client c(L"names");
        c.Join();
        c.link.objects = {Seen{NativeHandle{9, 1}, 3, 0, 0, 0}};
        c.link.play = [](const std::string& n, const Cells& cells, uint64_t* ret) {
            if (n == "GetEntityModel") { ret[0] = cells.at[0] == 9 ? 0xE35F4C932B2E9C3Full : 0xFBF1DAE41545B75Dull; return true; }
            if (n == "DoesAnimDictExist" || n == "HasAnimDictLoaded") return true;
            if (n == "IsValidInterior") { ret[0] = cells.at[0] == 9; return true; }
            if (n == "IsInteriorReady") { ret[0] = 0; return true; }
            if (n == "IsModelInCdimage") { ret[0] = cells.at[0] != abi::ModelFromText("a_m_m_gta5") && cells.at[0] != abi::ModelFromText("car5"); return true; }
            return false;
        };
        c.link.log.clear();
        Check(c.Run("models", R"LUA(
            local name = 'sul' .. 'tan'
            print('known', joaat('sultan') == joaat(name), IsModelInCdimage(joaat(name)), IsModelInCdimage(`car5`), IsModelValid(joaat('a_m_m_gta5')))
            RequestModel(`a_m_m_gta5`) RequestModel(`a_m_m_gta5`)
            print('goes on', HasModelLoaded(`a_m_m_gta5`), GetVehicleModelNumberOfSeats(`car5`))
            print('mine', GetEntityModel(PlayerPedId()) == `mp_m_freemode_01`, SetPlayerModel(PlayerId(), `a_m_m_gta5`))
            CreateThread(function() print('car', CreateVehicle(`car5`, 1.0, 2.0, 3.0, 0.0, true, false)) end)
            CreateThread(function() CreatePed(4, `a_m_m_gta5`, 1.0, 2.0, 3.0, 0.0, true, false) end)
            print('vector', vector3(1.0, 2.0, 3.0).w, #vector3(3.0, 4.0, 0.0))
            local glm = require 'glm'
            local turn = glm.rad(vector3(0.0, 0.0, 90.0))
            local q = glm.quatEulerAngleZYX(turn.z, turn.y, turn.x)
            local ahead = glm.rayPicking(q * glm.forward(), q * glm.up(), glm.rad(50.0), 1.78, 0.1, 100.0, 0, 0)
            print('west', math.floor(ahead.x + 0.5), math.floor(ahead.y + 0.5), math.floor(ahead.z + 0.5), pcall(require, 'client.nothing'))
            RegisterKeyMapping('slot_1', 'Slot 1', 'keyboard', 1)
            print('room', IsInteriorReady(0), IsInteriorReady(9))
            SetEntityHeading(PlayerPedId(), nil)
            print('nil', json.decode(nil), pcall(SetEntityCoords, PlayerPedId(), nil, nil, nil), pcall(SetEntityHeading, PlayerPedId()))
            print('nobody', DoesEntityExist(nil), DoesEntityExist())
        )LUA"), "fivem: the models of GTA V");
        c.Step(3);
        Check(c.Said("known\ttrue\ttrue\tfalse\tfalse") && c.Said("goes on\ttrue\t0") && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("the model 'a_m_m_gta5' is not in this game: a person of the street takes the place") != std::string::npos; }) == 1, "fivem: the short number of a name is the model of this game with that name, and one that is not here does not stop anybody");
        Check(c.Said("mine\ttrue\tfalse") && c.Said("the player keeps the body") && c.Said("car\t0") && c.Said("'car5' is not in this game: it is not made"), "fivem: the player keeps the body, and a car that does not exist is not made");
        Check(!c.link.orders.empty() && c.link.orders.back().kind == script::SpawnKind::Ped && std::count(std::begin(abi::kPeopleOfTheStreet), std::end(abi::kPeopleOfTheStreet), c.link.orders.back().model) == 1, "fivem: a person of the street stands where one of GTA V should be");
        Check(c.Said("nil\tnil\tfalse\t"), "fivem: a nil is a zero, but not in a place, and what is not written is still told");
        Check(c.Said("room\ttrue\tfalse"), "fivem: nobody waits for a room that is not in this game");
        // Two that come at once: the first one calls the second as soon as its threads run. And a crowd that does not fit.
        c.Start("aa", c.offer.Resource("aa", {"CreateThread(function() print('aa hears', exports.bb:say()) end)"}));
        c.Start("bb", c.offer.Resource("bb", {"exports('say', function() return 'bb' end) CreateThread(function() local n = 0 for i = 1, 70 do if CreatePed(4, 0x3D4B2FC9141785F8, 1.0, 2.0, 3.0) ~= 0 then n = n + 1 end end print('made', n) end)"}));
        Check(c.Until([&] { return c.Said("aa hears\tbb") && c.Said("made\t"); }), "fivem: what comes together starts together");
        Check(c.Said("made\t64") && c.Said("the rest are not made"), "fivem: a crowd that does not fit leaves the script going on");
        c.Stop("aa");
        c.Stop("bb");
        Check(c.Said("vector\tnil\t5.0") && c.Said("west\t-1\t0\t0\tfalse\t") && c.Said("module 'client.nothing' was not found") && c.Said("nobody\tfalse\tfalse"), "fivem: vectors, the sums of glm, require, and nobody");
        Check(c.Run("names", R"LUA(
            print('him', SetPlayerModel(PlayerId(), GetHashKey('mp_m_freemode_01')), GetPlayerModelChangeState())
            print('her', SetPlayerModel(PlayerId(), `mp_f_freemode_01`), GetPlayerModelChangeState())
            print('idle', TaskPlayAnim(PlayerPedId(), 'a', 'b'), GetVehicleOilLevel(1), GetPedPropIndex(1, 0), HasScaleformMovieLoaded(RequestScaleformMovie('x')), GetDisplayNameFromVehicleModel(1), #GetAllVehicleModels(), DoorSystemFindExistingDoor(1, 2, 3, 4))
            TaskPlayAnim(1, 'a', 'b') TaskPlayAnim(2, 'a', 'b')
            print('none', NobodyHasThis, rawget(_G, 'NobodyHasThis'))
            print('anim', HasAnimDictLoaded('amb@x'), HasAnimSetLoaded('move'))
            print('sums', math.floor(Sin(90) + 0.5), math.floor(Cos(0) + 0.5), GetClosestObjectOfType(0.0, 0.0, 0.0, 5.0, 0xE35F4C932B2E9C3F, false) ~= 0, GetClosestObjectOfType(0.0, 0.0, 0.0, 5.0, GetHashKey('x'), false), IsNetworkLoadingScene(), UpdateOnscreenKeyboard())
        )LUA"), "fivem: a resource with the names of GTA V");
        Check(c.Said("him\ttrue\t0") && c.Said("her\ttrue\t1") && c.link.wantModel == 0xCBBE9E407F67D2CCull, "fivem: the two people of GTA Online are the two of this game, and nobody changes into who they are");
        Check(c.Said("idle\tnil\t100.0\t-1\ttrue\tCARNOTFOUND\t0\tfalse\t0") && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("the animation 'a/b' of GTA V is not in this game") != std::string::npos; }) == 1, "fivem: what does nothing answers something, and says so once");
        Check(c.Said("none\tnil\tnil") && c.Said("anim\ttrue\ttrue") && c.Said("sums\t1\t1\ttrue\t0\tfalse\t2"), "fivem: the rest");
    }
    // The same bytes are in CompatFunctionsTests.cs of the server.
    {
        Client c(L"orders");
        c.Join();
        c.Player(4, "ana", "Ana");
        std::vector<std::string> did;
        const auto asks = [](const std::string& n) { return n.compare(0, 2, "Is") == 0 || n == "GetEntityCoords"; };  // where it was, before it is moved
        c.link.play = [&](const std::string& n, const Cells& cells, uint64_t* ret) { if (!asks(n)) did.push_back(n + " " + std::to_string(cells.at[0])); if (n == "GetPedAmmoTypeFromWeapon") ret[0] = 9; return true; };
        c.Run("listens", "RegisterNetEvent('scarlett:order', function() print('leaked') end)");
        did.clear();
        c.Event("scarlett:order", Raw("99af536574456e74697479436f6f726473920003cb3ff8000000000000cb4000000000000000cb4008000000000000c2c2c2c3"));
        c.Event("scarlett:order", Raw("94b65461736b57617270506564496e746f56656869636c6592000392014dff"));
        c.Step(2);
        Check(did == std::vector<std::string>({"SetEntityCoords 1", "TaskWarpPedIntoVehicle 1"}) && c.link.last.at[2] == 3 && !c.Said("leaked"), "fivem: an order of the server on this player");
        did.clear();
        c.Event("scarlett:order", mp::Writer().Array(4).Text("SetPedAmmo").Array(2).Int(0).Int(4).Text("WEAPON_X").Int(30).Take());
        c.Event("scarlett:order", mp::Writer().Array(3).Text("SetEntityHeading").Array(2).Int(1).Int(99).Int(3).Take());
        c.Event("scarlett:order", mp::Writer().Array(2).Text("DeleteEntity").Array(2).Int(0).Int(3).Take());
        c.Event("scarlett:order", mp::Writer().Array(2).Text("SetEntityCoords").Array(2).Int(0).Int(3).Take());
        c.Step(2);
        Check(did == std::vector<std::string>({"GetPedAmmoTypeFromWeapon 2", "SetPedAmmoByType 2"}) && c.Said("the server asked for SetEntityCoords: argument"), "fivem: on another, on nobody, one that is not in the list, and one that is wrong");
    }
    // The table of what does nothing: every name once, and none of what is offered.
    {
        FakeLink link;
        World world(link, g_engine);
        std::set<std::string> offered, idle;
        for (const std::string& n : world.FunctionNames()) offered.insert(n);
        size_t words = 0;
        for (const Idle& i : kIdle) { const std::string names = i.names; words += size_t(std::count(names.begin(), names.end(), ' ')) + 1; }
        std::string both;
        for (const std::string& n : world.IdleNames()) { idle.insert(n); if (offered.count(n) != 0) both += n + " "; }
        std::string over;
        for (const std::string& n : world.FiveMNames()) for (const Native& x : kNatives) if (n == x.name) over += n + " ";
        std::printf("     instead of the ones of the game, for FiveM: %s\n", over.c_str());
        Check(both.empty() && idle.size() == words, "fivem: the table of what does nothing has " + std::to_string(words) + " names, each one once. Also offered: " + both);
    }
}

/// tools/compat of ScarlettServer crosses this list with what the resources of others call. After adding a function run selfcheck.ps1
/// with SCARLETT_WRITE_LISTS=1.
/// How a script of FiveM calls a function of the game, and what it gets: what docs/compat/REFERENCE-CLIENT.md says. The letters are in ScriptNatives.h.
static std::string Called(const Native& n) {
    const auto word = [](char letter, bool given) -> const char* {
        switch (letter) {
            case 'e': case 'E': case 'O': return "entity";
            case 'v': case 'V': return given ? "x, y, z" : "vector3";
            case 'r': return given ? "x, y, z in degrees" : "vector3 in degrees";
            case 't': return "scenario point";
            case 'd': return "heading";
            case 'g': return "degrees";
            case 'i': case 'I': case 'J': case 'n': return "whole";
            case 'b': return "yes/no";
            case 'h': case 'H': return "hash";
            case 'w': return "whole or name";
            case 'm': return "model";
            case 'p': case 'q': return "player";
            case '_': case 'z': return "anything";
            default: return "number";
        }
    };
    std::string in, out = n.result == '0' ? "" : word(n.result, false);
    std::istringstream all(n.args);
    for (std::string one; all >> one;) {
        if (one[0] == 'x' || one.find('#') != std::string::npos) continue;  // the script does not see it
        if (std::string_view("FVOHI").find(one[0]) != std::string_view::npos) { out += (out.empty() ? "" : ", ") + std::string(word(one[0], false)); continue; }
        in += (in.empty() ? "" : ", ") + std::string(word(one[0], true)) + (one.size() > 1 && one[1] == '=' ? " = " + one.substr(2) : "");
    }
    return std::string(n.name) + "(" + in + ")" + (out.empty() ? "" : " -> " + out);
}

static void Lists() {
    wchar_t folder[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"SCARLETT_LISTS", folder, MAX_PATH) == 0) { std::printf("     the list of functions was not checked: SCARLETT_LISTS says where it is\n"); return; }
    Client c(L"lists");
    c.Join();
    c.Run("list", "local names = {} for name, value in next, _G do local t = type(value) == 'table' and value ~= _G if t or type(value) == 'function' then names[#names + 1] = name end if t then for field, f in next, value do if type(f) == 'function' then names[#names + 1] = name .. '.' .. tostring(field) end end end end TriggerServerEvent('names', table.concat(names, '\\n') .. '\\n')");
    std::set<std::string> names;
    for (const std::string& n : c.world.FunctionNames()) names.insert(n);
    if (const Message* m = c.Sent(MessageKind::ClientEvent, "names")) {
        mp::Reader a(m->data);
        a.Array();
        std::string word;
        for (const char ch : a.Text()) if (ch == '\n') { names.insert(word); word.clear(); } else word += ch;
    }
    std::string text, own;  // no resource of others calls the ones of our own
    for (const std::string& n : names) (n.compare(0, 8, "Scarlett") != 0 ? text : own) += n + "\n";
    wchar_t write[4]{};
    const bool writes = GetEnvironmentVariableW(L"SCARLETT_WRITE_LISTS", write, 4) != 0;
    const auto same = [&](const wchar_t* name, const std::string& want) {
        const std::wstring file = std::wstring(folder) + L"\\" + name;
        if (writes)
            if (HANDLE f = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); f != INVALID_HANDLE_VALUE) { DWORD n = 0; WriteFile(f, want.data(), DWORD(want.size()), &n, nullptr); CloseHandle(f); }
        std::string had;
        if (HANDLE f = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); f != INVALID_HANDLE_VALUE) {
            char part[8192];
            for (DWORD n = 0; ReadFile(f, part, sizeof(part), &n, nullptr) && n > 0;) had.append(part, n);
            CloseHandle(f);
        }
        had.erase(std::remove(had.begin(), had.end(), '\r'), had.end());
        return !want.empty() && had == want;
    };
    Check(same(L"functions-idle-client.txt", World::IdleList()), "lists: docs/compat/functions-idle-client.txt is what answers and does nothing");
    Check(same(L"functions-own-client.txt", own), "lists: docs/compat/functions-own-client.txt is what only Scarlett has");
    std::set<std::string> calls;
    for (const Native& n : kNatives) calls.insert(Called(n));
    std::string called;
    for (const std::string& one : calls) called += one + "\n";
    Check(same(L"calls-client.txt", called), "lists: docs/compat/calls-client.txt is how the functions of the game are called (" + std::to_string(calls.size()) + ")");
    Check(names.size() > 2200 && same(L"functions-client.txt", text), "lists: docs/compat/functions-client.txt is what this client offers (" + std::to_string(names.size()) + ")");
}

/// The same pairs as CompatFunctionsTests.cs of the server.
static void ModelNames() {
    Check(abi::MurmurHash3_x64_128_Lo("prop_am_rub_litter_33a") == 0x0000B9523A38520Dull && abi::MurmurHash3_x64_128_Lo("PROP_AM_CARWASH_WAX_01A") == 0x0002211C5409A72Aull &&
          abi::MurmurHash3_x64_128_Lo("prefab_am_sign_ramp2_b2_01e") == 0x0004951B2498EF89ull && abi::MurmurHash3_x64_128_Lo("player_story000_00") == 0x6B13B6B43F959856ull, "models: a name is the number of the game");
    Check(abi::ModelFromText("0xE35F4C932B2E9C3F") == 0xE35F4C932B2E9C3Full && abi::ModelFromText("E35F4C932B2E9C3F") == 0xE35F4C932B2E9C3Full && abi::ModelFromText("0x77") == 0x77 &&
          abi::ModelFromText("player_story000_00") == 0x6B13B6B43F959856ull && abi::ModelFromText("") == 0, "models: written as a number, or by name");
}

/// The game that makes things, with its cells that are used again.
static void Making() {
    abi::World game(5);
    const uintptr_t base = reinterpret_cast<uintptr_t>(&game);
    Spawner s;
    Spawner::Made made;
    uint64_t now = 1000;
    std::set<uint64_t> others;
    const auto run = [&](uint64_t ticket, int type = 3) {
        SpawnAnswer a;
        for (int i = 0; i < 900 && a.state == SpawnAnswer::Waiting; ++i) { now += 16; game.Step(0.016); s.Step(base, type, now, [&](NativeHandle h) { return others.count(h.lo) != 0; }, made); a = s.Answer(ticket); }
        return a;
    };
    SpawnOrder o;
    o.model = abi::kFakeCars[0]; o.x = 5; o.heading = 1;
    SpawnAnswer a = run(s.Ask(o, now));
    const abi::Ent* e = game.Get(a.entity.lo);
    Check(a.state == SpawnAnswer::Made && e && e->vehicle && e->mission && made.size() == 1, "making: a car, that the game does not take back");
    o.kind = SpawnKind::Ped; o.model = abi::kFakePeds[1];
    a = run(s.Ask(o, now));
    Check(a.state == SpawnAnswer::Made && game.Get(a.entity.lo) && !game.Get(a.entity.lo)->vehicle, "making: somebody");
    Check(run(s.Ask(o, now), -1).state == SpawnAnswer::Failed, "making: without the script that may create it ends with a no");
    game.failRate = 1;
    Check(run(s.Ask(o, now)).state == SpawnAnswer::Failed, "making: the game says no");
    game.failRate = 0;
    const int before = int(game.ents.size());
    const uint64_t gone = s.Ask(o, now);
    s.Drop(gone);
    for (int i = 0; i < 600; ++i) { now += 16; game.Step(0.016); s.Step(base, 3, now, [](NativeHandle) { return false; }, made); }
    Check(int(game.ents.size()) == before && s.Waiting() == 0, "making: nobody waits for it, nothing stays");
    room::TheRoom().Tell(4, {540, 600});
    a = run(s.Ask(o, now));
    Check(a.state == SpawnAnswer::Failed && a.why == "the game has no room for more" && int(game.ents.size()) == before, "making: with the tables of the game almost full it waits, and then it says why");
    room::TheRoom().Tell(4, {20, 600});
    for (size_t i = 0; i < Spawner::kMaxWaiting; ++i) s.Ask(o, now);
    Check(s.Ask(o, now) == 0, "making: with a limit");
}

static void Painting() {
    std::vector<uint32_t> px(320 * 180);
    ShapePainter p;
    Shape box, text, half;
    box.x = 60; box.y = 60; box.w = 600; box.h = 120; box.colour = 0x102030;
    half = box; half.y = 600; half.alpha = 0.5f; half.kind = Shape::Slanted;
    text.kind = Shape::Text; text.x = 960; text.y = 300; text.h = 120; text.align = 1; text.text = "\xC3\x91" "andu"; text.colour = 0xFF0000;
    p.Paint(px.data(), 320, 180, {box, half, text});
    const auto at = [&](int x, int y) { return px[size_t(y) * 320 + size_t(x)]; };
    int red = 0, left = 320, right = 0;
    for (int y = 48; y < 80; ++y) for (int x = 0; x < 320; ++x) if ((at(x, y) >> 16 & 0xFF) > 100) { ++red; left = (std::min)(left, x); right = (std::max)(right, x); }
    Check(at(15, 15) == 0xFF102030 && at(5, 15) == 0 && at(111, 15) == 0 && (at(15, 105) >> 24) == 128 && at(108, 118) == 0 && at(108, 101) != 0, "painting: a box, and one with its end cut");
    Check(red > 60 && std::abs((left + right) / 2 - 160) <= 3, "painting: a text in the middle of where it says");
    Shape area;
    area.kind = Shape::Area; area.part = true; area.colour = 0x00FF00;
    area.points = Around({{0.5f, 0.5f}, {1.0f, 0.5f}, {0.75f, 0.6f}, {0.5f, 1.0f}, {1.0f, 1.0f}, {0.75f, 0.75f}});
    text.part = true; text.x = 0.5f; text.y = 0; text.h = 0.2f; text.align = 0; text.edge = 2; text.text = "MMMM"; text.colour = 0xFFFFFF; text.inks = {{2, 0x0000FF}};
    std::fill(px.begin(), px.end(), 0u);
    p.Paint(px.data(), 320, 180, {area, text});
    int white = 0, blue = 0, black = 0;
    for (int y = 0; y < 60; ++y) for (int x = 0; x < 320; ++x) { const uint32_t v = at(x, y); if (v == 0xFFFFFFFF) white = (std::max)(white, x); if (v == 0xFF0000FF) blue = blue == 0 ? x : (std::min)(blue, x); black += v == 0xFF000000; }
    Check(area.points.size() == 8 && at(240, 135) == 0xFF00FF00 && at(150, 135) == 0 && at(240, 80) == 0, "painting: an area, by its corners");
    Check(white > 160 && blue > white - 4 && black > 20, "painting: a text with two colours and a line around it");
    text.part = false; text.y = 300; text.x = 960; text.inks.clear(); text.edge = 0;
    Shape out = text; out.x = -5000; out.y = -40;
    p.Paint(px.data(), 320, 180, {out, box});
    for (int i = 1; i < 60; ++i) { text.h = float(6 + i * 3); p.Paint(px.data(), 320, 180, {text}); }
    Check(true, "painting: outside of the screen, and with many sizes");
}

/// A Discord that only listens.
static void DiscordCheck() {
    Presence p;
    p.app = "42"; p.text = "A \"b\"\n"; p.large = "logo"; p.buttons[0] = {"Join", "https://example.com"};
    Check(PresenceOrder(p, 7, 9, 1) == "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":7,\"activity\":{\"details\":\"A \\\"b\\\"\\u000a\",\"timestamps\":{\"start\":9},\"assets\":{\"large_image\":\"logo\"},\"buttons\":[{\"label\":\"Join\",\"url\":\"https://example.com\"}]}},\"nonce\":\"1\"}" &&
          PresenceOrder(Presence{}, 7, 9, 2) == "{\"cmd\":\"SET_ACTIVITY\",\"args\":{\"pid\":7,\"activity\":null},\"nonce\":\"2\"}", "discord: the order");
    const std::wstring name = L"\\\\.\\pipe\\scarlett-check-" + std::to_wstring(GetCurrentProcessId()) + L"-";
    HANDLE pipe = CreateNamedPipeW((name + L"0").c_str(), PIPE_ACCESS_DUPLEX, PIPE_TYPE_BYTE | PIPE_NOWAIT, 1, 65536, 65536, 0, nullptr);
    DiscordLink link;
    link.pipe = name;
    link.Show(p);
    std::string got;
    const auto until = [&](const char* what) {
        for (int i = 0; i < 700; ++i) {
            ConnectNamedPipe(pipe, nullptr);
            char part[4096];
            DWORD n = 0;
            if (ReadFile(pipe, part, sizeof(part), &n, nullptr) && n > 0) got.append(part, n);
            if (got.find(what) != std::string::npos) return true;
            Sleep(10);
        }
        return false;
    };
    Check(until("SET_ACTIVITY") && got.find("{\"v\":1,\"client_id\":\"42\"}") == 8 && got[0] == 0, "discord: says which application it is and then what is shown");
    got.clear();
    link.Allow(false);
    Check(until("\"activity\":null"), "discord: the player says no, and it goes away");
    link.Stop();
    CloseHandle(pipe);
}

/// What was waiting for a function of the game: weapons away, fires and the radio.
static void Things() {
    Client c(L"things");
    bool heli = false;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        ret[0] = 0;
        if (n == "DoesEntityExist") ret[0] = in.at[0] != 0;
        else if (n == "IsEntityAVehicle") ret[0] = in.at[0] == c.link.car.lo;
        else if (n == "IsModelInCdimage") ret[0] = in.at[0] == 0x1234567890ull;
        else if (n == "GetEntityModel") ret[0] = 0x1234567890ull;
        else if (n == "GetVehiclePedIsIn") { ret[0] = c.link.car.lo; ret[1] = c.link.car.hi; }
        else if (n == "IsThisModelAHeli") ret[0] = heli;
        else if (n == "IsThisModelAPlane") ret[0] = !heli;
        else if (n == "StopFireInRange") { float f; const uint32_t bits = uint32_t(in.at[0]); std::memcpy(&f, &bits, 4); c.link.did.push_back("out " + std::to_string(int(f))); }
        else if (n == "GetEntityCoords") { const float f[2] = {0, 0}; std::memcpy(ret, f, 8); }
        return true;
    };
    c.link.around = {Seen{c.link.me, 11, 1, 2, 3}, Seen{c.link.other, 6, 4, 0, 0}, Seen{c.link.car, 0, 5, 0, 0}};
    const auto joined = [&] { std::string all; for (const std::string& d : c.link.did) all += d + "; "; c.link.did.clear(); return all; };
    const char* const shell = "RegisterCommand('run', function(_, args) load(table.concat(args, ' '))() end)";
    c.Join();
    Check(c.Run("town", shell), "things: it starts");
    const auto run = [&](const std::string& code) { c.world.OfferCommand("/run " + code); c.Step(2); };

    run("RemoveWeaponFromPed(PlayerPedId(), GetHashKey([[WEAPON_PISTOL]])) RemoveAllPedWeapons(PlayerPedId(), true)");
    Check(joined() == "disarm 1 " + std::to_string(weapons::Named("WEAPON_PISTOL")) + "; disarm 1 0; ", "things: a weapon away by the name of FiveM, and all of them");
    run("RemoveWeaponFromPed(PlayerPedId(), GetHashKey([[WEAPON_UNARMED]])) RemoveWeaponFromPed(PlayerPedId(), 0) for _, p in ipairs(GetGamePool([[CPed]])) do if p ~= PlayerPedId() then RemoveAllPedWeapons(p, true) end end");
    Check(c.link.did.empty(), "things: the empty hand is not a weapon, and nobody takes the ones of somebody else: " + joined());
    c.Event("scarlett:order", mp::Writer().Array(3).Text("RemoveAllPedWeapons").Array(2).Int(0).Int(3).Bool(true).Take());
    c.Step(2);
    Check(joined() == "disarm 1 0; ", "things: a script of the server can");

    run("fire = StartScriptFire(30.0, 0.0, 0.0, 99, true) print([[fire]], fire) RemoveScriptFire(fire) RemoveScriptFire(fire) StartScriptFire(40.0, 0.0, 0.0, 3, false)");
    Check(c.Said("fire\t1") && joined() == "fire 30 25 gas; out 30; fire 40 3; ", "things: a fire, and out with it once");
    c.Stop("town");
    c.Step(2);
    Check(joined() == "out 40; ", "things: with the resource go its fires");

    Check(c.Run("town", shell), "things: and again");
    run("for i = 1, 70 do last = StartScriptFire(1.0, 0.0, 0.0, 0, false) end print([[last]], last)");
    Check(c.Said("last\t-1") && c.link.did.size() == 64, "things: 64 fires for each resource");
    c.link.did.clear();
    run("car = GetGamePool([[CVehicle]])[1] SetVehRadioStation(car, [[OFF]]) SetVehRadioStation(car, [[radio_one]]) SetVehRadioStation(0, [[OFF]])");
    Check(joined() == "radio 3 0; radio 3 " + std::to_string(detail::Joaat("radio_one")) + "; ", "things: the radio of a vehicle");
    run("print([[flies]], IsPedInAnyHeli(PlayerPedId()), IsPedInAnyPlane(PlayerPedId()))");
    Check(c.Said("flies\tfalse\ttrue"), "things: what the player flies");
    heli = true;
    run("print([[flies]], IsPedInAnyHeli(PlayerPedId()), IsPedInAnyPlane(PlayerPedId()))");
    Check(c.Said("flies\ttrue\tfalse"), "things: and when it is the other");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "things: no errors");
    c.Convar("scarlett_natives_off", "startscriptfire");
    c.link.did.clear();
    run("StartScriptFire(1.0, 0.0, 0.0, 0, false)");
    Check(c.link.did.empty() && c.Said("turned off in this server"), "things: the server turns it off while people play");
}

/// The maps of objects: the ones of a file, in a resource without scripts, and the ones that a script writes.
static void Places() {
    Client c(L"places");
    float where[3] = {100, 200, 30};
    std::map<uint64_t, std::vector<std::string>> done;  // to each thing, by its number
    std::set<uint64_t> unknown;
    int lights = 0;
    std::string light;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        char t[120]{};
        if (name == "GetEntityCoords") { ret[0] = Two(where[0], where[1]); ret[1] = detail::FloatCell(where[2]); }
        else if (name == "IsModelInCdimage") ret[0] = unknown.count(in.at[0]) == 0;
        else if (name == "IsModelAVehicle") ret[0] = in.at[0] == abi::ModelFromText("sultan");
        else if (name == "FreezeEntityPosition") done[in.at[0]].push_back(in.at[2] ? "still" : "loose");
        else if (name == "SetEntityCoordsNoOffset") { std::snprintf(t, sizeof(t), "at %.1f %.1f %.1f", F(in.at[2]), F(in.at[2] >> 32), F(in.at[3])); done[in.at[0]].push_back(t); }
        else if (name == "SetEntityRotation") { std::snprintf(t, sizeof(t), "turn %.3f %.3f %.3f", F(in.at[2]), F(in.at[2] >> 32), F(in.at[3])); done[in.at[0]].push_back(t); }
        else if (name == "SetEntityCollision") done[in.at[0]].push_back(in.at[2] ? "solid" : "air");
        else if (name == "SetEntityLodDist") done[in.at[0]].push_back("far " + std::to_string(in.at[2]));
        else if (name == "DrawLightWithRange") { ++lights; std::snprintf(t, sizeof(t), "%.1f %.1f %.1f %llu,%llu,%llu %.1f %.1f", F(in.at[0]), F(in.at[0] >> 32), F(in.at[1]), (unsigned long long)in.at[2], (unsigned long long)in.at[3], (unsigned long long)in.at[4], F(in.at[5]), F(in.at[6])); light = t; }
        return true;
    };
    c.Join();
    const auto with = [&](const std::string& map, const std::vector<std::string>& scripts = {}) {
        return c.offer.Resource("square", scripts, "file " + c.offer.Put(B(map)) + " " + std::to_string(map.size()) + " maps/square.map\nmeta scarlett_map maps/square.map\n");
    };
    c.Start("square", with("scarlett-map 1\nobject prop_am_bench_01a 101 201 30.5 heading 90 solid no distance 80\nobject prop_am_table_01a 102 200 30\nobject nobody 1 1 1\nobject sultan 1 1 1\nbroken\nobject prop_am_bench_01a 900 900 30\nlight 100 200 33 color 255 0 10 range 12 power 4\n"));
    unknown.insert(abi::ModelFromText("nobody"));
    Check(c.Until([&] { return c.Reported("square") == 1 && done.size() == 2; }), "places: a resource with a map and no script puts what is near");
    const std::vector<std::string> bench = {"still", "at 101.0 201.0 30.5", "turn 0.000 0.000 1.571", "air", "far 80"}, table = {"still", "at 102.0 200.0 30.0", "turn 0.000 0.000 0.000"};
    Check(c.link.orders.size() == 2 && !c.link.orders[0].shared && ((done.begin()->second == bench && done.rbegin()->second == table) || (done.begin()->second == table && done.rbegin()->second == bench)), "places: each one where the map says, still, turned and solid or not");
    Check(c.Why("square").find("maps/square.map: the game does not find the object of line 4, 5") == 0 && c.Said("1 script:square maps/square.map: line 6: 'broken' is not known"), "places: what does not exist goes to the log of the server, and a car is not an object: " + c.Why("square"));
    lights = 0;
    c.Step(10);
    Check(lights == 10 && light == "100.0 200.0 33.0 255,0,10 12.0 4.0", "places: its light, in each frame");

    c.Send([] { Message m; m.kind = MessageKind::Convar; m.name = "scarlett_maps"; m.text = "off"; return m; }());
    c.Step(20);
    lights = 0;
    c.Step(5);
    Check(c.link.unmade.size() == 2 && lights == 0, "places: the server turns the maps off without stopping anybody");
    c.Convar("scarlett_maps", "on");
    Check(c.Until([&] { return done.size() == 4; }), "places: and on");
    c.world.OfferCommand("/maps off");
    c.Step(20);
    Check(c.link.unmade.size() == 4 && c.Said("The maps of this server are off for you") && c.Said("Objects near: "), "places: and a player, for them");
    c.world.OfferCommand("/maps on");
    Check(c.Until([&] { return done.size() == 6; }), "places: /maps on");
    c.Stop("square");
    c.Step(3);
    Check(c.link.unmade.size() == 6, "places: the things go with their resource");

    done.clear();
    c.link.unmade.clear();
    const std::string code = R"(
        print('put', ScarlettMapPut('built', 'scarlett-map 1\nobject prop_am_bench_01a 101 201 30'))
        print('bad', ScarlettMapPut('bad', 'nothing'))
        print('half', ScarlettMapPut('half', 'scarlett-map 1\nobject a 1\nlight 100 200 30'))
        RegisterNetEvent('more', function() print('more', ScarlettMapPut('built', 'scarlett-map 1\nobject prop_am_table_01a 103 201 30\nobject prop_am_bench_01a 101 201 30')) end)
        RegisterNetEvent('less', function() print('state', ScarlettMapState()) print('less', ScarlettMapRemove('built'), ScarlettMapRemove('built')) end))";
    Check(c.Run("builder", code) && c.Said("put\ttrue") && c.Said("bad\tfalse\tline 1: a map begins with the line: scarlett-map 1") && c.Said("half\ttrue\tline 2: 'y' needs a number"), "places: a script writes a map, and is told what is wrong");
    Check(c.Until([&] { return done.size() == 1; }), "places: and it is there");
    c.Event("more", mp::Writer().Array(0).Take());
    Check(c.Until([&] { return done.size() == 2; }) && c.link.unmade.empty(), "places: one more thing does not touch the others");
    c.Event("less", mp::Writer().Array(0).Take());
    c.Step(5);
    Check(c.Said("state\t2\t2\t1\t1") && c.Said("less\ttrue\tfalse") && c.link.unmade.size() == 2, "places: and it takes it away");
    c.Start("square", with("scarlett-map 1\nobject prop_am_bench_01a 101 201 30.5\n"));
    Check(c.Until([&] { return done.size() == 3; }), "places: a map again");
    c.world.OnSessionEnd();
    c.Step(2);
    Check(c.link.unmade.size() == 3, "places: when the player leaves the server nothing stays");
}

/// The pieces of the city that a map or a script hides, and its parts that come and go.
static void City() {
    Client c(L"city");
    c.link.play = [&](const std::string& name, const Cells&, uint64_t* ret) { ret[0] = ret[1] = 0; if (name == "GetEntityCoords") { ret[0] = Two(100, 200); ret[1] = detail::FloatCell(30); } else if (name == "IsModelInCdimage") ret[0] = 1; return true; };
    const uint64_t ufo = abi::ModelFromText("int_ufo_1"), ship = abi::ModelFromText("ship"), street = abi::ModelFromText("street");
    c.link.cityParts = {{ufo, false}, {ship, false}, {street, true}};
    c.Join();
    const std::string map = "scarlett-map 1\nhide 0x3505FBFE0F42198F 101 201 30 radius 0.5\nhide prop_am_bench_01a 5000 200 30\nshow int_ufo_1\nshow nothing_like_this\nshow street\n";
    c.Start("square", c.offer.Resource("square", {}, "file " + c.offer.Put(B(map)) + " " + std::to_string(map.size()) + " maps/square.map\nmeta scarlett_map maps/square.map\n"));
    Check(c.Until([&] { return c.link.cityParts[ufo] && !c.link.cityDid.empty(); }) && c.link.cityDid.front() == "hide 101.0 201.0 30.0 0.5", "city: a map hides what is near and shows a part");
    Check(c.Why("square").find("maps/square.map: the game has no part of the city with the name of line 5") == 0 && c.link.cityDid.size() == 1, "city: a part that does not exist is told, and what is far stays: " + c.Why("square"));
    Check(c.Run("script", "CreateModelHide(120.0, 200.0, 30.0, 2.0, 'prop_am_bench_01a', false) RequestIpl('ship') RemoveIpl('street') RequestIpl('hei_carrier') RequestIpl('other') CreateThread(function() Wait(200) print('is', IsIplActive('ship'), IsIplActive('street'), IsIplActive('hei_carrier')) end)"), "city: with the names of FiveM");
    Check(c.Until([&] { return c.Said("is\ttrue\tfalse\tfalse"); }), "city: and what they say");
    const auto told = std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("RequestIpl: this game has no part") != std::string::npos; });
    Check(told == 1, "city: names of another game are told once");
    c.link.cityDid.clear();
    c.Stop("script");
    Check(c.Until([&] { return !c.link.cityParts[ship] && c.link.cityParts[street]; }) && std::count(c.link.cityDid.begin(), c.link.cityDid.end(), "give 120.0 200.0 30.0 2.0") == 1, "city: when it stops, all of it is as it was");
    c.world.OfferCommand("/piece");
    c.Step(2);
    Check(c.Said("There is no piece of the city in front of you"), "city: nothing in front");
    c.link.ahead = {0x3505FBFE0F42198Full, 12, {101, 201, 30.5f}, {0.5f, 0.5f, 0.7f}, 3.2f, 1};
    c.world.OfferCommand("/piece");
    c.world.OfferCommand("/piece ship");
    c.Step(2);
    Check(c.Said("hide 0x3505FBFE0F42198F 101.00 201.00 30.50 radius 0.5") && c.Said("ship: the game has it, and it is hidden. In a map: show ship"), "city: the piece in front, as a map writes it, and a part by its name");
    Check(c.Run("ask", "print('front', ScarlettPieceInFront(10.0)) print('near', ScarlettPieceInFront(1.0)) print('screens', (select(5, ScarlettPieceInFront(10.0))))") && c.Said("front\t0x3505FBFE0F42198F\tvector3(101, 201, 30.5)") && c.Said("near\tnil") && c.Said("screens\t1"), "city: for a script too");
    c.Convar("scarlett_maps", "off");
    Check(c.Until([&] { return !c.link.cityParts[ufo] && c.link.cityDid.back() == "give 101.0 201.0 30.0 0.5"; }), "city: off, the city is the one of the game");
    c.Convar("scarlett_maps", "on");
    Check(c.Until([&] { return c.link.cityParts[ufo]; }), "city: and on");
    c.link.cityDid.clear();
    c.world.StopAll();
    Check(!c.link.cityParts[ufo] && c.link.cityParts[street] && !c.link.cityDid.empty() && c.link.cityDid.back() == "give 101.0 201.0 30.0 0.5", "city: out of the server nothing of it stays");
}

/// Sounds of a resource, with the real scripts and an invented pair of ears.
static std::string WaveText(double seconds, int16_t v) {
    std::string b = "RIFF....WAVEfmt ";
    const auto put = [&](uint32_t n, int size) { for (int i = 0; i < size; ++i) b += char(n >> (8 * i)); };
    const uint32_t frames = uint32_t(seconds * 48000);
    put(16, 4); put(1, 2); put(1, 2); put(48000, 4); put(96000, 4); put(2, 2); put(16, 2);
    b += "data"; put(frames * 2, 4);
    for (uint32_t i = 0; i < frames; ++i) put(uint16_t(v), 2);
    return b;
}
/// A PNG without packing: a clear corner and the rest full.
static std::string PngText(uint32_t w, uint32_t h, bool clear = true) {
    std::string raw;
    for (uint32_t y = 0; y < h; ++y) { raw += '\0'; for (uint32_t x = 0; x < w; ++x) raw += std::string("\x20\x80\xC0", 3) + char(clear && x < w / 2 && y < h / 2 ? 0 : 0xFF); }
    const auto big = [](uint32_t v) { std::string s; for (int i = 3; i >= 0; --i) s += char(v >> (8 * i)); return s; };
    const auto piece = [&](const std::string& name, const std::string& body) { const std::string all = name + body; return big(uint32_t(body.size())) + all + big(scarlett::picture::detail::Crc(reinterpret_cast<const uint8_t*>(all.data()), all.size())); };
    std::string packed = "\x78\x01";
    for (size_t at = 0; at < raw.size(); at += 60000) {
        const size_t n = (std::min)(raw.size() - at, size_t(60000));
        packed += char(at + n == raw.size());
        for (const size_t v : {n, n ^ 0xFFFF}) { packed += char(v); packed += char(v >> 8); }
        packed += raw.substr(at, n);
    }
    uint32_t a = 1, b = 0;
    for (const char v : raw) { a = (a + uint8_t(v)) % 65521; b = (b + a) % 65521; }
    return std::string("\x89PNG\r\n\x1a\n", 8) + piece("IHDR", big(w) + big(h) + std::string("\x08\x06\0\0\0", 5)) + piece("IDAT", packed + big(b << 16 | a)) + piece("IEND", "");
}

/// A PNG of the resource where a name of the game can go.
static void Drawings() {
    Client c(L"drawings");
    c.Join();
    std::vector<std::string> did;
    int64_t next = 40;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        char t[80];
        if (name == "BlipAddForCoords") ret[0] = uint64_t(++next);
        else if (name == "SetBlipSprite") { std::snprintf(t, sizeof(t), "%d %08X", int(in.at[0]), uint32_t(in.at[1])); did.push_back(t); }
        return true;
    };
    const auto took = [&](const std::vector<std::string>& want) { const bool same = did == want; if (!same) for (const auto& d : did) std::printf("      %s\n", d.c_str()); did.clear(); return same; };
    const auto file = [&](const std::string& data, const std::string& path) { return "file " + c.offer.Put(B(data)) + " " + std::to_string(data.size()) + " " + path + "\n"; };
    const std::string good = PngText(96, 64), full = PngText(40, 40, false);
    const std::string files = file(good, "img/taxi.png") + file(full, "img/full.png") + file(good.substr(0, 900), "img/cut.png") + file("GIF89a", "img/gif.png") + file(std::string(600 * 1024, 'x'), "img/big.png");
    c.Start("cab", c.offer.Resource("cab", {R"LUA(
        print('add', ScarlettPhoneAdd('cab', 'Taxi', 'cab:open', 'img/taxi.png'), ScarlettPhoneAdd('bad', 'Mal', 'cab:open', 'img/cut.png'))
        shop = AddBlipForCoord(10.0, 20.0, 30.0)
        SetBlipSprite(shop, 52)
        RegisterCommand('draw', function() SetBlipSprite(shop, 'img/taxi.png') end)
        RegisterCommand('plain', function() SetBlipSprite(shop, 361) end)
        RegisterCommand('full', function() SetBlipSprite(shop, './img/full.png') end)
        RegisterCommand('bad', function() SetBlipSprite(shop, 'img/gif.png') SetBlipSprite(shop, 'img/big.png') SetBlipSprite(shop, 'img/none.png') SetBlipSprite(shop, 'img/none.png') end)
    )LUA"}, files));
    namespace mk = scarlett::marks;
    const auto code = [](const char* name) { char t[16]; std::snprintf(t, sizeof(t), "41 %08X", mk::HashOf(name)); return std::string(t); };
    Check(c.Until([&] { return c.Said("add\ttrue\ttrue"); }) && c.Said("drawing img/cut.png: it is cut short"), "drawings: a PNG that is broken is said, and the icon stays with the usual one");
    Check(c.Until([&] { return c.link.inPhone.icons.size() == 2 && c.link.inPhone.icons[0].picture == 0x7700000000000060ull; }) && c.link.inPhone.icons[1].picture == 0, "drawings: an icon of the phone has its own");
    did.clear();
    const auto order = [&](const char* what, int steps = 4) { c.world.OfferCommand(what); c.Step(steps); };
    order("/draw");
    Check(took({"41 ABC00000"}), "drawings: and a mark of the map");
    order("/full");
    Check(took({"41 ABC00001"}) && c.Said("it will be a full square"), "drawings: another one, and that it is a full square is said");
    c.link.log.clear();
    order("/bad");
    Check(did.empty() && c.Said("img/gif.png: it is not a PNG") && c.Said("img/big.png: it is bigger than 512 KB") && std::count_if(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l.find("img/none.png: it is not in the files") != std::string::npos; }) == 1,
        "drawings: what is not one leaves the mark as it was, and it is said once");
    c.Convar("scarlett_pictures", "off");
    c.Step(4);
    Check(took({code("blip_store_convenience")}) && c.link.inPhone.icons[0].picture == 0, "drawings: the server turns them off, and all is as before");
    c.Convar("scarlett_pictures", "on");
    c.Step(8);
    Check(!did.empty() && did.back() == "41 ABC00001" && c.link.inPhone.icons[0].picture == 0x7700000000000060ull, "drawings: and on again");
    did.clear();
    order("/plain");
    Check(took({code("blip_store_gas_station")}), "drawings: a mark goes back to one of the game");
    c.link.wall.did.clear();
    c.Stop("cab");
    c.Step(3);
    Check(c.link.wall.did.size() == 2 && c.link.wall.did[0].compare(0, 4, "back") == 0, "drawings: the map has its own again when the resource stops");
}

/// The plates with letters on the big map: which ones are seen, their drawing, and what reaches the game.
static void Plates() {
    namespace pl = scarlett::plates;
    std::vector<pl::Plate> city;  // one each 256 metres, as the codes of a city
    for (int column = 0; column < 40; ++column) for (int row = 0; row < 40; ++row) city.push_back({column * 256.0f + 128, row * 256.0f + 128, std::to_string(1000 + column * 100 + row)});
    pl::View v;
    v.zoom = true;
    v.most = 12;
    const auto gap = [&](float closer) { v.closer = closer; return pl::Gap(v, 1024); };
    Check(gap(1) == 1024 && gap(1.9f) == 1024 && gap(2) == 512 && gap(5) == 256 && gap(11.5f) == 0 && pl::Gap(v, 0) == 0, "plates: twice as near, half the metres between them, and all of them when it cannot be nearer");
    v.zoom = false;
    Check(gap(9) == 1024, "plates: with a map that nobody knows, always as far apart");
    const auto some = pl::Thin(city, 1024), more = pl::Thin(city, 512);
    bool stay = true, apart = true;
    for (const uint32_t a : some) for (const uint32_t b : some) if (a != b) apart = apart && std::hypot(city[a].x - city[b].x, city[a].y - city[b].y) >= 1000;
    for (const uint32_t a : some) stay = stay && std::count(more.begin(), more.end(), a) == 1;
    Check(some.size() == 100 && more.size() == 400 && pl::Thin(city, 256).size() == 1600 && pl::Thin(city, 0).size() == 1600 && apart && stay, "plates: from far away fewer and far from each other, and they stay when the map comes nearer");
    Check(pl::Thin({{510, 510, "1"}, {514, 514, "2"}, {900, 900, "3"}}, 512).size() == 1, "plates: two that touch each other are not seen together");
    pl::Board board;
    board.Set(city, 1024);
    v = {5120, 5120, 4, 12, true};
    Check(board.Look(v, 200) && board.Seen().size() == 200 && std::hypot(city[board.Seen()[0]].x - 5120, city[board.Seen()[0]].y - 5120) < 200, "plates: as many as there is room for, around what is looked at");
    v.x += 60;
    Check(!board.Look(v, 200), "plates: they do not change with each move of the map");
    v.x += 400;
    Check(board.Look(v, 200), "plates: and they follow it");
    std::string low = "a-7", bad = "12 4", tall = "123456";
    Check(pl::Good(low) && low == "A-7" && !pl::Good(bad) && !pl::Good(tall), "plates: digits, letters and a dash, up to five");
    const auto drawn = pl::Draw("4512"), other = pl::Draw("4513");
    const auto clear = [&](uint32_t x, uint32_t y) { return drawn.rgba[(y * 64 + x) * 4 + 3]; };
    Check(drawn.rgba.size() == 64 * 64 * 4 && clear(0, 0) == 0 && clear(32, 2) == 0 && clear(32, 32) == 255 && clear(5, 32) == 255 && drawn.rgba != other.rgba, "plates: a dark plate in the middle with its letters, and nothing around it");

    Client c(L"plates");
    c.Join();
    std::map<int64_t, std::vector<uint32_t>> marks;  // each one with its icon and its styles
    int64_t next = 500;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        if (name == "BlipAddForCoords") { ret[0] = uint64_t(++next); marks[next] = {uint32_t(in.at[0])}; return true; }
        if (name == "SetBlipSprite" || name == "BlipAddModifier") { marks[int64_t(in.at[0])].push_back(uint32_t(in.at[1])); return true; }
        if (name == "RemoveBlip") { int32_t id = 0; std::memcpy(&id, reinterpret_cast<const void*>(in.at[0]), 4); marks.erase(id); return true; }
        return false;
    };
    c.link.grid = "01?0";
    Check(c.Run("post", R"LUA(
        print('grid', ScarlettGetStreetGrid(-512, 256.0, 256, 2, 2), pcall(ScarlettGetStreetGrid, 0, 0, 256, 1000, 1000))
        local all = {}
        for i = 0, 29 do for j = 0, 29 do all[#all + 1] = { i * 256 + 128.0, j * 256 + 128.0, 1000 + i * 100 + j } end end
        print('put', ScarlettMapPlates(all, { label = 'Postal' }))
        RegisterCommand('few', function() print('few', ScarlettMapPlates({ { x = 100.0, y = 200.0, code = 'b-2' }, { 3000, 200, '7' } }, { apart = 0 })) end)
        RegisterCommand('none', function() print('none', ScarlettMapPlates()) end)
        RegisterCommand('wrong', function() print('wrong', pcall(ScarlettMapPlates, { { 1, 2, 'a b' } })) print('wrong', pcall(ScarlettMapPlates, { { 1, 2 } })) print('wrong', pcall(ScarlettMapPlates, { { 90000, 2, '1' } })) end)
    )LUA") && c.Said("grid\t01?0\tfalse") && c.link.gridAsked == "-512 256 256 2 2" && c.Said("put\ttrue"), "plates: a resource says its list, and asks where there are streets");
    c.Step(20);
    Check(marks.empty() && c.link.plateIcons.empty(), "plates: with the map closed there is nothing in the game");
    c.link.menu = true;
    c.link.map = {3840, 3840, 4, 12, true, 0};
    c.Step(3);
    Check(!marks.empty() && marks.size() <= 18 && c.link.plateIcons.size() <= 6, "plates: when it opens they come a few in each frame: " + std::to_string(marks.size()));
    c.Step(200);
    const auto sample = marks.empty() ? std::vector<uint32_t>{} : marks.begin()->second;
    Check(marks.size() == pl::kMostShown && sample.size() == 4 && sample[0] == pl::kStyle && sample[1] >= 0xFFF00000u && sample[2] == scarlett::marks::kOnlyNear && sample[3] == pl::kPlain, "plates: up to 200, each one with its icon and its styles: " + std::to_string(marks.size()));
    Check(!marks.empty() && c.link.markNames[marks.begin()->first].compare(0, 8, "Postal 2") == 0, "plates: and the map says what each one is");
    c.link.map.closer = 1;
    c.Step(60);
    Check(marks.size() > 30 && marks.size() <= 64, "plates: from farther away there are fewer: " + std::to_string(marks.size()));
    c.Convar("scarlett_plates", "off");
    c.Step(20);
    Check(marks.empty(), "plates: the server turns them off");
    c.link.marksLeft = 80;
    c.link.map.closer = 4;
    c.Convar("scarlett_plates", "on");
    c.Step(60);
    Check(marks.size() == 20, "plates: never more than a part of the marks that the game has left");
    c.link.menu = false;
    c.link.map.ago = 60000;
    c.Step(10);
    Check(marks.empty(), "plates: and all of them go away with the map");
    c.link.menu = true;
    c.link.marksLeft = 2000;
    const auto order = [&](const char* what, int steps = 10) { c.link.log.clear(); c.world.OfferCommand(what); c.Step(steps); };
    order("/few");
    Check(c.Said("few\ttrue") && marks.size() == 2 && c.link.plateIcons.count("B-2") == 1, "plates: another list takes the place of the one before");
    order("/wrong");
    Check(c.Said("from 1 to 5 digits") && c.Said("each one is { x, y, text }") && c.Said("not of this map") && marks.size() == 2, "plates: what is wrong is said, and the ones of before stay");
    order("/none");
    Check(c.Said("none\ttrue") && marks.empty(), "plates: without a list there are none");
    order("/few");
    const size_t had = marks.size();
    c.Stop("post");
    c.Step(3);
    Check(had == 2 && marks.empty(), "plates: they go away with their resource");
    c.link.noPlates = "this is another build of the game";
    Check(c.Run("again", "print('again', ScarlettMapPlates({ { 1, 2, '3' } }))") && c.Said("again\tfalse") && c.Said("there are no plates on the map: this is another build"), "plates: a game that cannot says so");
    c.Step(10);
    Check(marks.empty(), "plates: and nothing is asked of it");
}

/// The resource of the postal codes, in the game of a player: the map, the corner of the screen and the way to one.
static void PostalCodes() {
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   postals: ScarlettServer is not beside this repository, not checked\n"); return; }
    const auto of = [&](const wchar_t* file) { return FileText((std::wstring(bazaar) + L"\\scarlett-postals\\" + file).c_str()); };
    const std::vector<std::string> code = {FileText((std::wstring(base) + L"\\scarlett\\lib.lua").c_str()), of(L"config.lua"), of(L"codes.lua"), of(L"client.lua")};
    Client c(L"postals");
    c.link.language = "en";
    c.Join();
    float where[3] = {100, 100, 5}, way[2] = {0, 0};
    bool going = false;
    std::map<int64_t, std::string> marks;
    int64_t next = 500;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        if (name == "GetEntityCoords") { ret[0] = Two(where[0], where[1]); ret[1] = detail::FloatCell(where[2]); return true; }
        if (name == "DoesEntityExist") { ret[0] = 1; return true; }
        if (name == "SetNewWaypointAtCoord") { going = true; for (int i = 0; i < 2; ++i) std::memcpy(&way[i], &in.at[i], 4); return true; }
        if (name == "SetWaypointOff") { going = false; return true; }
        if (name == "IsWaypointActive") { ret[0] = going; return true; }
        if (name == "GetWaypointCoords") { ret[0] = Two(way[0], way[1]); ret[1] = 0; return true; }
        if (name == "BlipAddForCoords") { ret[0] = uint64_t(++next); marks[next] = ""; return true; }
        if (name == "RemoveBlip") { int32_t id = 0; std::memcpy(&id, reinterpret_cast<const void*>(in.at[0]), 4); marks.erase(id); return true; }
        return false;
    };
    Check(c.Run("scarlett", "exports('bar', function(id, b) print('bar', id, b and Scarlett_read(b.label), b and b.line) end) exports('notify', function(t) print('said', Scarlett_read(t)) end) function Scarlett_read(t) return type(t) == 'table' and t.en or t end"), "postals: a core that says what it is asked");
    const auto run = [&] {
        const size_t before = c.sent.size();
        c.Start("scarlett-postals", c.offer.Resource("scarlett-postals", code, "meta provide nearest-postal\n"));
        return c.Until([&] { return c.sent.size() > before && c.Reported("scarlett-postals") >= 0; }) && c.Reported("scarlett-postals") == 0;
    };
    const auto wait = [&](int ms) { for (int i = 0; i < ms; i += 250) { c.now += 250; c.Step(2); } };
    // The streets of this game: two squares to each side of the middle. Some are loaded and the others are not.
    std::string streets(45 * 50, '0'), known = streets;
    for (int row = 18; row < 22; ++row) for (int column = 21; column < 25; ++column) { streets[size_t(row * 45 + column)] = column < 23 ? '?' : row < 20 ? '.' : '1'; known[size_t(row * 45 + column)] = '1'; }
    Check(run() && !c.Sent(MessageKind::ClientEvent, "scarlett-postals:here"), "postals: it starts, and waits for the game to know the city");
    c.link.grid = streets;
    wait(3000);
    const auto here = std::find_if(c.sent.rbegin(), c.sent.rend(), [](const Message& m) { return m.kind == MessageKind::ClientEvent && m.name == "scarlett-postals:here"; });
    Check(here != c.sent.rend() && c.link.gridAsked == "-11776 -10240 512 45 50" && mp::Reader(here->data).Array() == 1 && std::search(here->data.begin(), here->data.end(), known.begin(), known.end()) != here->data.end(), "postals: it tells the server which squares have streets, whether they are loaded or not");
    c.Event("scarlett-postals:codes", mp::Writer().Array(2).Bool(false).Text(known).Take());
    wait(1500);
    Check(c.Said("bar\tpostal\tPostal 5640\ttrue"), "postals: the code of where the player is, in the corner");
    Check(marks.empty(), "postals: nothing on the map while it is closed");
    c.link.menu = true;
    c.link.map = {100, 100, 1, 12, true, 0};
    c.Step(40);
    Check(marks.size() == 4 && std::any_of(c.link.markNames.begin(), c.link.markNames.end(), [](const auto& m) { return m.second.rfind("Postal code ", 0) == 0; }), "postals: a few plates with the map far away: " + std::to_string(marks.size()));
    c.link.map.closer = 12;
    c.Step(120);
    Check(marks.size() == 64 && c.link.plateIcons.count("5640") == 1, "postals: and all of them from near: " + std::to_string(marks.size()));
    c.link.menu = false;
    c.link.map.ago = 60000;
    c.Step(10);

    Check(c.Run("other", R"LUA(
        local near, place = exports['scarlett-postals']:NearestPostal(vector3(400.0, 100.0, 0.0)), exports['scarlett-postals']:FindPostal(5741)
        print('mine', near.code, math.floor(near.metres), place.x, place.y, exports['scarlett-postals']:NearestPostal().code, exports['scarlett-postals']:FindPostal('1000'))
        local theirs = exports['nearest-postal']
        print('theirs', theirs:getPostal(), math.floor(theirs:getDistance()), theirs:getNearest().code, math.floor(theirs:getNearest().dist))
    )LUA") && c.Said("mine\t5740\t32\t384.0\t384.0\t5640\tnil") && c.Said("theirs\t5640\t39\t5640\t39"), "postals: the other resources ask, also the ones written for nearest-postal");

    const auto go = [&](const char* which, double x, double y) { c.link.log.clear(); c.Event("scarlett-postals:way", mp::Writer().Array(3).Text(which).Number(x).Number(y).Take()); wait(1000); };
    const auto off = [&] { c.link.log.clear(); c.Event("scarlett-postals:way", mp::Writer().Array(0).Take()); c.Step(3); };
    go("5840", 640, 128);
    Check(going && way[0] == 640 && way[1] == 128, "postals: the way to one");
    off();
    Check(!going && c.Said("said\tThe way is no longer on your map"), "postals: and it is taken away");
    off();
    Check(c.Said("said\tYou have no way to a postal code"), "postals: only once");
    go("5840", 640, 128);
    way[0] = -700;
    off();
    Check(going && way[0] == -700, "postals: a mark that the player put since then stays");
    go("5840", 640, 128);
    where[0] = 560;
    wait(1500);
    Check(!going && c.Said("said\tYou are at 5840") && c.Said("bar\tpostal\tPostal 5840\ttrue"), "postals: it ends when they arrive");

    c.link.log.clear();
    c.Event("scarlett-postals:screen", mp::Writer().Array(1).Bool(false).Take());
    wait(1500);
    Check(c.Said("bar\tpostal\tnil"), "postals: each player takes it from their screen");
    c.Event("scarlett-postals:screen", mp::Writer().Array(1).Bool(true).Take());
    wait(1500);
    Check(c.Said("bar\tpostal\tPostal 5840"), "postals: and brings it back");

    // The ones of the owner take their place, and the server turns all of it off.
    c.link.log.clear();
    c.Event("scarlett-postals:codes", mp::Writer().Array(2).Array(2).Array(3).Number(500.0).Number(100.0).Text("512").Array(3).Number(5000.0).Number(0.0).Text("B-2").Bool(false).Take());
    c.link.menu = true;
    c.link.map.ago = 0;
    wait(3000);
    Check(c.Said("bar\tpostal\tPostal 512") && marks.size() == 2 && c.link.plateIcons.count("B-2") == 1, "postals: the codes of the owner take the place of these ones");
    c.link.log.clear();
    c.Convar("scarlett_postals", "off");
    wait(1500);
    Check(c.Said("bar\tpostal\tnil") && marks.empty(), "postals: the server turns them off");
    c.Convar("scarlett_postals", "on");
    wait(3000);
    Check(c.Said("bar\tpostal\tPostal 512") && marks.size() == 2, "postals: and on again");
    c.Stop("scarlett-postals");
    c.Step(10);
    Check(marks.empty(), "postals: nothing is left behind");
    for (const std::string& line : c.link.log) if (line.find("scarlett-postals") != std::string::npos && line.find(".lua:") != std::string::npos) Check(false, "postals: " + line);
}

/// The models that a resource brings, with each way of putting one in the world.
static void OwnModels() {
    Client c(L"ownmodels");
    const std::string flat = "piece\ncorner 0 0 0 0 0 1 0 0\ncorner 1 0 0 0 0 1 1 0\ncorner 0 1 0 0 0 1 0 1\nface 1 2 3\n", head = "scarlett-model 1\n";
    const uint64_t arrow = abi::ModelFromText("arrow"), tower = abi::ModelFromText("tower");
    std::vector<uint64_t> gameAsked;
    c.link.wait = 1;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        if (name == "GetEntityCoords") { ret[0] = Two(100, 200); ret[1] = detail::FloatCell(30); }
        else if (name == "RequestModel" || name == "HasModelLoaded" || name == "IsModelInCdimage") { gameAsked.push_back(in.at[0]); ret[0] = (in.at[0] != arrow && in.at[0] != tower) || c.link.ownModels.IsReady(in.at[0]); }
        else if (name == "DoesEntityExist") ret[0] = 1;
        return true;
    };
    c.Join();
    const auto file = [&](const std::string& data, const std::string& path) { return "file " + c.offer.Put(B(data)) + " " + std::to_string(data.size()) + " " + path + "\n"; };
    const auto count = [&](uint64_t model) { return std::count_if(c.link.orders.begin(), c.link.orders.end(), [&](const SpawnOrder& o) { return o.model == model; }); };

    // A resource with what it should not have: each one is said, and the good one works.
    const std::string bad = file(head + flat + "face 1 2 9\n", "m/broken.model") + file("RSC8....", "m/game.model") + file(head + "picture none.png\n" + flat, "m/none.model") + file(head + "picture odd.png\n" + flat, "m/odd.model")
        + file(PngText(24, 24), "m/odd.png") + file(head + "picture cut.png\n" + flat, "m/cut.model") + file(PngText(64, 64).substr(0, 300), "m/cut.png") + file(head + flat, "m/0x1122334455667788.model");
    std::string metas;
    for (const char* n : {"broken", "game", "none", "odd", "cut", "0x1122334455667788", "absent"}) metas += std::string("meta scarlett_model m/") + n + ".model\n";
    c.Start("bad", c.offer.Resource("bad", {}, bad + metas));
    Check(c.Until([&] { return c.Said("m/absent.model: it did not come"); }) && c.Said("m/broken.model: line 7: a face needs three corners") && c.Said("m/game.model: line 1: a model begins with the line") && c.Said("m/none.model: its picture none.png did not come")
          && c.Said("m/odd.model: its picture odd.png needs sides of 16") && c.Said("m/cut.model: its picture cut.png: it is cut short") && c.Said("a model has a name that cannot be used") && c.link.clay.did.empty() && c.link.ownModels.Empty(),
        "own models: what is not one is said in words, and the game does not hear of it");
    c.Stop("bad");

    const std::string code = R"LUA(
        local arrow = GetHashKey('arrow')
        print('is', IsModelInCdimage(arrow), IsModelValid(arrow), HasModelLoaded(arrow))
        RegisterCommand('want', function() CreateThread(function()
            RequestModel(arrow)
            print('first', HasModelLoaded(arrow))
            while not HasModelLoaded(arrow) do Wait(0) end
            thing = CreateObject(arrow, 101.0, 201.0, 30.0, false, false, false)
            print('made', thing ~= 0)
        end) end)
        RegisterCommand('ask', function() print('now', IsModelInCdimage(arrow), HasModelLoaded(arrow)) end)
    )LUA";
    const auto arrows = [&](const std::string& more) { return c.offer.Resource("arrows", {code}, file(head + flat + more, "models/arrow.model") + file(head + "picture sky.png\n" + flat, "models/tower.model") + file(PngText(64, 32), "models/sky.png")
        + file("scarlett-map 1\nobject tower 103 203 30\n", "maps/a.map") + "meta scarlett_model models/arrow.model\nmeta scarlett_model models/tower.model\nmeta scarlett_map maps/a.map\n"); };
    c.Start("arrows", arrows("color 200 10 10\n"));
    Check(c.Until([&] { return c.Said("is\ttrue\ttrue\tfalse"); }), "own models: a script finds it as one of the game, and it is not loaded yet");
    Check(c.Until([&] { return count(tower) == 1 && c.link.clay.in.size() == 1; }) && c.link.clay.has.begin()->second->image->width == 64 && c.link.clay.has.begin()->second->name == "tower", "own models: a map has one, with its picture, and only that one is read");
    c.world.OfferCommand("/want");
    Check(c.Until([&] { return c.Said("made\ttrue"); }) && c.Said("first\tfalse") && count(arrow) == 1, "own models: a script asks for it, waits, and puts it in the world");
    const auto plain = std::find_if(c.link.clay.has.begin(), c.link.clay.has.end(), [](const auto& h) { return h.second->name == "arrow"; });
    Check(plain != c.link.clay.has.end() && plain->second->image->rgba.size() == 16 * 16 * 4 && plain->second->image->rgba[0] == 200 && plain->second->image->rgba[3] == 255, "own models: one color is a small picture");
    Check(std::find(gameAsked.begin(), gameAsked.end(), arrow) == gameAsked.end() || c.link.ownModels.IsReady(arrow), "own models: the game is not asked before it is ready");

    mp::Writer placed;
    placed.Array(1);
    placed.Array(13).Int(1).Bool(false).Int(int64_t(arrow)).Number(105).Number(205).Number(30).Number(0).Number(0).Number(0).Bool(true).Number(100).Text("").Text("");
    c.Bag("global", "scarlett:placed:0:0:1", placed.Take());
    Check(c.Until([&] { return count(arrow) == 2; }), "own models: and the server puts one for everybody");
    c.Step(40);

    c.link.log.clear();
    const size_t gone = c.link.unmade.size();
    c.Convar("scarlett_models", "off");
    c.Step(80);
    Check(c.link.unmade.size() == gone + 3 && c.Said("the models of the resources are off"), "own models: turned off in the server, everything that wears one goes");
    c.world.OfferCommand("/ask");
    c.Step(3);
    Check(c.Said("now\tfalse\ttrue"), "own models: and the scripts do not find it, nor wait for it");
    c.Step(600);
    Check(c.link.clay.in.empty(), "own models: and the game gets its memory back");
    c.Convar("scarlett_models", "on");
    Check(c.Until([&] { return count(tower) == 2 && count(arrow) == 3; }), "own models: turned on, the map and the server put theirs again");
    c.world.OfferCommand("/models off");
    c.Step(5);
    Check(c.Said("The models of this server are off") && c.link.ownModels.Is(arrow) == -1, "own models: and a player turns them off for them");
    c.world.OfferCommand("/models on");
    Check(c.Until([&] { return count(tower) == 3; }) && c.Said("Models in the game: ") && c.link.retried == 1, "own models: /models on");

    c.Stop("arrows");
    c.Step(3);
    Check(c.link.ownModels.Is(arrow) == -1, "own models: without its resource it cannot be used");
    c.link.clay.did.clear();
    c.Start("arrows", arrows("color 10 200 10\n"));
    Check(c.Until([&] { return c.link.ownModels.IsReady(tower); }, 15000) && std::find(c.link.clay.did.begin(), c.link.clay.did.end(), "add tower") == c.link.clay.did.end(), "own models: it starts again, and its name is not written twice");
    c.world.OfferCommand("/want");
    Check(c.Until([&] { return c.link.ownModels.IsReady(arrow); }, 15000) && std::any_of(c.link.clay.has.begin(), c.link.clay.has.end(), [](const auto& h) { return h.second->name == "arrow" && h.second->shape.color[1] == 200; }), "own models: with what its file says now");

    c.link.clay.taken.insert("sultan2");
    c.Start("other", c.offer.Resource("other", {}, file(head + flat, "sultan2.model") + file(head + flat + "box 0 0 0 1 1 1\n", "arrow.model") + "meta scarlett_model sultan2.model\nmeta scarlett_model arrow.model\n"));
    Check(c.Until([&] { return c.Said("the game has one with that name") && c.Said("arrow.model: the resource arrows has another model with the same name"); }), "own models: a name of the game, or of another resource, stays with who had it");
    c.world.OnSessionEnd();
    c.Step(3);
    Check(c.link.ownModels.Is(arrow) == -1 && c.link.ownModels.Is(tower) == -1, "own models: after the server nobody has them");
}

/// The resource "heldphones" of the server: the phone of each player, in the hand of that player in the games of the others.
static void PhonesInHand() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) { std::printf("--   phones: ScarlettServer is not beside this repository, not checked\n"); return; }
    Client c(L"phones");
    std::vector<std::string> did;
    int mine = -1, theirs = -1, loads = 2;
    bool dead = false;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        const bool other = NativeHandle{in.at[0], in.at[1]} == c.link.other;
        if (n == "GetMobilePhoneStateForPed") ret[0] = uint64_t(int64_t(other ? theirs : mine));
        else if (n == "CreateMobilePhoneForPed") { theirs = int32_t(uint32_t(in.at[3])); did.push_back(std::string(other ? "" : "own ") + "create " + std::to_string(theirs)); }
        else if (n == "SetMobilePhoneStateForPed") { theirs = int32_t(uint32_t(in.at[2])); did.push_back(std::string(other ? "" : "own ") + "state " + std::to_string(theirs)); }
        else if (n == "DestroyMobilePhoneForPed") { theirs = -1; did.push_back(other ? "destroy" : "own destroy"); }
        else if (n == "DoesEntityExist" || n == "IsModelInCdimage") ret[0] = 1;
        else if (n == "IsEntityDead") ret[0] = other && dead;
        else if (n == "HasModelLoaded") ret[0] = --loads < 0;
        else if (n == "SetModelAsNoLongerNeeded") did.push_back("forget");
        return true;
    };
    const auto joined = [&] { std::string all; for (const std::string& d : did) all += d + " "; return all; };
    const auto says = [&](const Bytes& v) { did.clear(); c.Bag("player:4", "scarlettPhone", v); c.Step(70); };
    const auto number = [](int64_t v) { return mp::Writer().Int(v).Take(); };
    const auto told = [&] { const Message* m = c.Sent(MessageKind::ClientBagSet, "player:3"); return m ? m->key + " " + Hex(m->data) : std::string(); };
    c.Join();
    c.Player(4, "you", "You");
    c.Step(2);
    Check(c.Run("heldphones", FileText(std::wstring(folder) + L"\\heldphones\\client.lua")), "phones: the resource of the server starts " + c.Why("heldphones"));
    c.Step(40);
    Check(told().empty() && did.empty(), "phones: without one in the hand nothing is said and nothing is done: " + told() + joined());
    mine = 9;
    Check(c.Until([&] { return told() == "scarlettPhone 09"; }), "phones: the one of this player is told: " + told());
    c.sent.clear();
    c.Step(70);
    Check(told().empty(), "phones: and only when it changes");
    mine = 5;
    Check(c.Until([&] { return told() == "scarlettPhone C0"; }) || told() == "scarlettPhone c0", "phones: also that it goes: " + told());
    says(number(9));
    Check(joined() == "create 9 ", "phones: another player has one in the hand: " + joined());
    says(number(13));
    Check(joined() == "state 13 ", "phones: and it follows: " + joined());
    for (const Bytes& bad : {number(77), number(-1), number(5), mp::Writer().Text("9").Take(), mp::Writer().Array(1).Int(9).Take(), mp::Writer().Number(9.5).Take()}) {
        says(number(9));
        says(bad);
        Check(joined() == "destroy forget ", "phones: what is not one of its states is none: " + joined());
    }
    says(number(9));
    dead = true;
    c.Step(40);
    Check(joined() == "create 9 destroy forget ", "phones: a dead player has none: " + joined());
    dead = false;
    c.Step(40);
    did.clear();
    for (int i = 0; i < 4000; ++i) { theirs = -1; c.Step(); }  // a minute in which the game ends it each time
    const size_t again = did.size();
    Check(again >= 3 && again <= 6, "phones: one that the game ends is put again a few times and no more: " + std::to_string(again));
    says(number(4));
    Check(joined() == "create 4 ", "phones: until its player does something else with it: " + joined());
    did.clear();
    c.Stop("heldphones");
    Check(c.Until([&] { return !c.world.IsRunning("heldphones"); }) && joined() == "destroy forget ", "phones: stopping it takes them away: " + joined());
}

static void Photos() {
    Client c(L"photos");
    c.Join();
    const char* const shot = R"LUA(
        function shot(how, form)
            local number, no = ScarlettTakePhoto(how)
            if not number then print('no', no) return end
            CreateThread(function()
                local photo
                repeat Wait(0) photo = ScarlettPhoto(number, form) until photo
                print('photo', photo.width, photo.height, photo.data and #photo.data, photo.why, form and photo.data)
                print('again', ScarlettPhoto(number).why)
            end)
            return number
        end
        RegisterCommand(GetCurrentResourceName(), function(_, args) last = shot({ width = tonumber(args[1]), quality = tonumber(args[2]) }, args[3]) end)
        RegisterCommand('peep', function(_, args) print('peep', ScarlettPhoto(tonumber(args[1])).why) end)
    )LUA";
    c.Start("cam", c.offer.Resource("cam", {shot}));
    c.Start("other", c.offer.Resource("other", {shot}));
    const auto order = [&](const std::string& what, int steps = 6) { c.link.log.clear(); c.world.OfferCommand(what); c.Step(steps); };
    const auto later = [&](int ms) { c.Step(ms / 16 + 1); };
    Check(c.Until([&] { return c.world.IsRunning("cam") && c.world.IsRunning("other"); }), "photos: they start");
    order("/cam 800 0.5");
    Check(c.link.eye.wide == 800 && c.link.eye.quality == 0.5f && c.Said("photo\t800\t400\t5\tnil\tnil") && c.Said("again\tthere is no photo with that number"), "photos: the bytes of the file, once");
    Check(c.Said("cam takes photos of the game"), "photos: and the log of the player says who");
    order("/cam 800");
    Check(c.Said("no\tone each second for each resource"), "photos: one each second");
    later(1100);
    order("/cam 99999 9 uri");
    Check(c.link.eye.wide == 1920 && c.link.eye.quality == 1.0f && c.Said("data:image/jpeg;base64,/9j/AHo="), "photos: never wider than the limit, and as a page takes it");
    later(1100);
    c.link.eye.answers = false;
    order("/cam 100");
    order("/other 200");
    Check(c.link.eye.wide == 100 && !c.Said("photo\t"), "photos: one after another");
    order("/peep 3", 2);
    Check(c.Said("peep\tthere is no photo with that number"), "photos: one of another resource cannot be seen");
    c.link.eye.answers = true;
    c.Step(8);
    Check(c.link.eye.wide == 200 && c.Said("photo\t100\t50\t5") && c.Said("photo\t200\t100\t5"), "photos: and the other one has its turn");
    later(1100);
    c.link.eye.answers = false;
    order("/cam 300");
    Check(c.Until([&] { return c.Said("photo\tnil\tnil\tnil\tthe game is not showing frames"); }, 9000), "photos: a game without frames does not leave anybody waiting");
    c.link.eye.why.clear();
    order("/photos");
    Check(c.Said("Taken here: cam (4), other (1). /photos on|off") || c.Said("cam (4), other (1). /photos on|off"), "photos: who took them");
    order("/photos off");
    Check(!c.link.photosWanted, "photos: the player can turn them off");
    later(1100);
    order("/cam 300");
    Check(c.Said("no\tthe player has the photos off"), "photos: and then there are none");
    order("/photos on");
    c.Convar("scarlett_photos", "off");
    c.Step(2);
    order("/cam 300");
    Check(c.link.photosWanted && c.Said("no\tthis server has the photos off"), "photos: the server too");
    c.Convar("scarlett_photos", "on");
    // What nobody picks up is not kept, and one that stops leaves nothing.
    Check(c.Run("lazy", "print('first', (ScarlettTakePhoto())) for i = 1, 3 do Wait(1050) print('n', (ScarlettTakePhoto())) end Wait(1050) print('fifth', ScarlettTakePhoto())", "") && c.Until([&] { return c.Said("fifth\tnil\tthere are already 4"); }, 9000), "photos: four that nobody picks up are the limit");
    c.Stop("lazy");
    c.Step(3);
    order("/cam 320");
    Check(c.Said("photo\t320\t160\t5"), "photos: and when it stops there is room again");
    // With the names of screenshot-basic, from BaseResources/photos.
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) return;
    Check(c.Run("photos", FileText(std::wstring(folder) + L"\\photos\\client.lua"), "meta provide screenshot-basic\n"), "photos: the resource of the server starts");
    Check(c.Run("phone", "exports['screenshot-basic']:requestScreenshot(function(data) print('basic', data) end) exports['screenshot-basic']:requestScreenshotUpload('https://example.org', 'files[]', function(data) print('upload', data) end)")
        && c.Until([&] { return c.Said("basic\tdata:image/jpeg;base64,/9j/AHo="); }) && c.Said("upload\t{}") && c.Said("does not send files to the internet"), "photos: a script that asks screenshot-basic");
    c.link.eye.jpeg.assign(60000, 'x');
    c.sent.clear();
    c.Step(70);
    c.Event("photos:ask", mp::Writer().Array(3).Int(7).Int(240000).Number(0.7).Take());
    std::string whole;
    int pieces = 0;
    Check(c.Until([&] {
        for (const Message& m : c.sent) if (m.name == "photos:piece") { mp::Reader a(m.data); a.Array(); const bool mine = a.Int() == 7 && a.Int() == ++pieces; if (mine && a.Int() == 3) whole += a.Text(); }
        c.sent.clear();
        return pieces == 3;
    }) && whole.size() == 23 + 80000 && whole.compare(0, 23, "data:image/jpeg;base64,") == 0, "photos: for the server, in pieces that fit in an event");
    c.link.eye.jpeg.assign(200000, 'x');
    c.Step(70);
    c.Event("photos:ask", mp::Writer().Array(3).Int(8).Int(240000).Number(0.7).Take());
    std::string why;
    Check(c.Until([&] { for (const Message& m : c.sent) if (m.name == "photos:piece") { mp::Reader a(m.data); a.Array(); a.Int(); if (a.Int() == 0) { a.Int(); why = a.Text(); } } c.sent.clear(); return !why.empty(); }, 12000) && why == "it is too big to be sent" && c.link.eye.wide == 320, "photos: smaller and smaller, and then it says it");
}

/// Pages on the objects of the world.
static void Boards() {
    Client c(L"boards");
    std::map<uint64_t, float> away{{5000, 10.0f}, {5001, 20.0f}, {5002, 30.0f}, {5003, 40.0f}, {5004, 50.0f}, {5005, 60.0f}};
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        if (name == "GetPedInVehicleSeat") { ret[0] = uint32_t(in.at[2]); ret[1] = 7; }  // a way for a script of the check to have each thing
        if (name == "GetEntityCoords") { const auto it = away.find(in.at[0]); ret[0] = Two(it == away.end() ? 0.0f : it->second, 0); ret[1] = detail::FloatCell(30); }
        return true;
    };
    for (const auto& kv : away) c.link.withScreen[kv.first] = 2;
    c.Join();
    const std::string things = "local o = {} for i = 1, 6 do o[i] = GetPedInVehicleSeat(PlayerPedId(), 4999 + i) end o[7] = GetPedInVehicleSeat(PlayerPedId(), 77) ";
    const std::string page = "file " + c.offer.Put(B("<p>")) + " 3 html/tv.html\n";
    const auto resource = [&](const std::string& id, const std::string& lua) { return c.Start(id, c.offer.Resource(id, {things + lua}, page)); };
    const auto saw = [&](const std::string& s) { return c.pages.Saw(s); };
    const auto run = [&](const std::string& order, int steps = 20) { c.link.log.clear(); c.pages.log.clear(); c.link.gaveScreen.clear(); c.world.OfferCommand(order); c.Step(steps); };
    resource("tv", R"LUA(
        local d
        RegisterCommand('tv', function(_, a) d = CreateDui(a[1] or 'html/tv.html?x=1', 1280, 720) print('made', d, IsDuiAvailable(d)) SendDuiMessage(d, '{"n":1}') SendDuiMessage(d, '{"n":2}') end)
        RegisterCommand('put', function(_, a) print('put', ScarlettDuiOnObject(d, o[tonumber(a[1])], tonumber(a[2]))) end)
        RegisterCommand('off', function(_, a) print('off', ScarlettDuiOffObject(d, a[1] and o[tonumber(a[1])])) end)
        RegisterCommand('touch', function() SendDuiMouseMove(d, 100, 50) SendDuiMouseDown(d, 'left') SendDuiMouseUp(d, 'left') SendDuiMouseWheel(d, 120, 0) SendDuiMessage(d, '{"n":3}') end)
        RegisterCommand('url', function(_, a) SetDuiUrl(d, a[1]) end)
        RegisterCommand('state', function() local s = ScarlettDuiState(d) print('state', s.on, s.near, s.loaded, s.drawn) end)
        RegisterCommand('end', function() DestroyDui(d) print('ended', IsDuiAvailable(d), ScarlettDuiState(d)) end)
        RegisterNUICallback('hello', function(body, cb) print('called', body.a) cb('hi') end)
    )LUA");
    Check(c.Until([&] { return c.world.IsRunning("tv"); }), "boards: it starts");
    run("/tv");
    Check(c.Said("made\t1\ttrue") && !saw("board"), "boards: a page that is on nothing does not open anything");
    run("/put 7");
    Check(c.Said("put\tfalse\tthat object has no screen") && !saw("board"), "boards: an object without a screen says why, and nothing is opened");
    run("/put 1 2");
    Check(c.Said("put\tfalse\tthat object has no screen") && !saw("board"), "boards: nor in a screen that it does not have");
    run("/put 1");
    Check(c.Said("put\ttrue") && saw("board 0 open tv html/tv.html?x=1 1280x720") && saw("board 0 say {\"n\":1}") && saw("board 0 say {\"n\":2}") && saw("board 0 seen") && c.link.gaveScreen == std::vector<std::string>{"5000.0 1000x500"},
        "boards: on an object it opens, with what was said to it before");
    run("/put 2 1");
    Check(c.Said("put\ttrue") && !saw("open") && c.link.gaveScreen == std::vector<std::string>{"5001.1 1000x500"}, "boards: the same page on another object, in its second screen");
    run("/touch");
    Check(saw("board 0 mouse 201 1 0 100 50") && saw("board 0 mouse 202 0 0 100 50") && saw("board 0 mouse 20A 0 120 100 50") && saw("board 0 say {\"n\":3}"), "boards: its mouse, its wheel and its messages");
    int64_t n = c.pages.Call("tv", "hello", R"({"a":5})");
    c.Step(2);
    Check(c.Said("called\t5") && saw("answer " + std::to_string(n) + " 200 \"hi\""), "boards: its page calls its resource, that has no ui_page");

    // Only while somebody is near, and the game is asked again when it does not draw.
    away[5000] = away[5001] = 300;
    c.pages.log.clear();
    c.link.gaveScreen.clear();
    c.Step(20);
    const bool left = saw("board 0 unseen");
    run("/state");
    Check(left && c.link.gaveScreen.empty() && c.Said("state\t2\tfalse\ttrue\t0"), "boards: far from all its objects it is not drawn");
    away[5001] = 70;
    c.pages.log.clear();
    c.Step(20);
    const bool back = saw("board 0 seen");
    run("/state");
    Check(back && c.Said("state\t2\ttrue\ttrue\t0"), "boards: and near one of them it is");
    c.link.gaveScreen.clear();
    for (int i = 0; i < 400; ++i) { ++c.pages.boards[0].copies; c.Step(); }
    Check(c.link.gaveScreen.empty(), "boards: while the game draws it, it is not asked again");
    c.link.log.clear();
    c.Step(60000 / 16);
    Check(c.link.gaveScreen.size() == 12 && !c.Said("does not draw"), "boards: if it stops, it is asked six times for each object and no more: " + std::to_string(c.link.gaveScreen.size()));
    ++c.pages.boards[0].copies;
    c.Step(30);
    c.link.gaveScreen.clear();
    c.Step(6000 / 16);
    Check(c.link.gaveScreen.size() == 2, "boards: and after it was drawn again, too");

    run("/url https://example.org/a");
    Check(saw("board 0 open tv https://example.org/a 1280x720") && saw("board 0 seen"), "boards: another address in the same place");
    for (const char* bad : {"file:///c:/x.html", "nui://other/html/tv.html", "javascript:alert(1)", "html/none.html", "http://example.org", "https://cfx-nui-other/x", "data:text/html,a"}) {
        run(std::string("/url ") + bad);
        Check(!saw("open") && c.Said("SetDuiUrl: "), std::string("boards: not ") + bad);
    }
    run("/url nui://TV/html/tv.html");
    Check(saw("board 0 open tv html/tv.html "), "boards: and its own file with its whole address");

    // The places are for all the resources.
    const char* const many = R"LUA(
        local all = {}
        RegisterCommand('more', function(_, a) local d = CreateDui('html/tv.html', 800, 600) all[#all + 1] = d print('more', ScarlettDuiOnObject(d, o[tonumber(a[1])])) end)
        RegisterCommand('drop', function(_, a) print('drop', ScarlettDuiOffObject(all[tonumber(a[1])])) end)
        RegisterCommand('lots', function() local n = 0 for i = 1, 40 do if CreateDui('html/tv.html', 64, 64) ~= 0 then n = n + 1 end end print('lots', n) end)
        RegisterCommand('steal', function() print('steal', ScarlettDuiOnObject(1, o[3]), IsDuiAvailable(1)) SendDuiMessage(1, '{}') DestroyDui(1) SetDuiUrl(1, 'html/tv.html') end)
    )LUA";
    resource("many", many);
    c.Until([&] { return c.world.IsRunning("many"); });
    run("/steal");
    Check(c.Said("steal\tfalse\tfalse") || (c.Said("steal\tfalse") && !saw("board")), "boards: the page of another resource is not touched");
    run("/more 1");
    Check(c.Said("more\tfalse\tthat screen already has another page") && !saw("open"), "boards: a screen has one page");
    run("/more 3");
    run("/more 4");
    run("/more 5");
    Check(c.Said("more\ttrue") && saw("board 3 open many"), "boards: four at once");
    run("/more 6");
    Check(c.Said("more\tfalse\tthere are already 4 pages on objects") && !saw("open"), "boards: and no more");
    run("/drop 2");
    run("/more 3");
    Check(c.Said("more\ttrue") && saw("board 1 close") && saw("board 1 open many"), "boards: one that is on nothing leaves its place, and the object that it had takes another page of the same measures");
    run("/lots");
    Check(c.Said("lots\t10"), "boards: sixteen for each resource");

    run("/screens");
    Check(c.Said("tv (2 objects, loading)") || c.Said("tv (2 objects, the game does not draw it)"), "boards: who has one");
    run("/screens off");
    Check(!c.link.screensWanted && saw("board 0 unseen") && saw("board 1 unseen"), "boards: the player can turn them off");
    run("/put 6");
    Check(c.Said("put\tfalse\tthe player has the screens off"), "boards: and then none is put");
    run("/screens on");
    Check(saw("board 0 seen"), "boards: on again");
    c.Convar("scarlett_screens", "off");
    c.pages.log.clear();
    c.Step(20);
    Check(saw("board 0 unseen"), "boards: the server too");
    c.Convar("scarlett_screens", "on");
    c.Convar("scarlett_pages", "off");
    c.pages.log.clear();
    c.Step(20);
    Check(saw("board 0 close") && saw("board 3 close"), "boards: without pages there is none");
    c.Convar("scarlett_pages", "on");
    c.pages.log.clear();
    c.Step(20);
    Check(saw("board 0 open tv") && saw("board 0 seen"), "boards: and they come back");

    // What goes away.
    c.link.gone.insert(5002);
    c.pages.log.clear();
    c.Step(20);
    Check(saw("board 1 unseen"), "boards: the object was deleted");
    c.pages.log.clear();
    c.Stop("many");
    c.Step(2);
    Check(saw("board 1 close") && saw("board 3 close") && !saw("board 0 close"), "boards: a resource that stops leaves nothing");
    run("/end");
    Check(saw("board 0 close") && c.Said("ended\tfalse\tnil"), "boards: one that ends by itself");
}

static void Motions() {
    Client c(L"motions");
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        if (name == "GetPedBoneIndex") { ret[0] = uint32_t(-1); for (size_t i = 0; i < scarlett::motion::kBones; ++i) if (int32_t(in.at[2]) == scarlett::bones::TagOf(scarlett::motion::kWanted[i].name) && i != 5) ret[0] = i + 1; return true; }
        if (name == "IsPedRagdoll") { ret[0] = c.link.limp ? 1 : 0; return true; }
        return false;
    };
    c.Join();
    scarlett::motion::Film film;
    for (int f = 0; f < 31; ++f) film.frames[film.Add({0.5f, 0, 1.0f})][0] = scarlett::motion::Round({0, 0, 1}, 1.0);
    const std::string wave = film.Text(), lamp = "HIERARCHY\nROOT lamp\n{ OFFSET 0 0 0 CHANNELS 3 Zrotation Xrotation Yrotation } MOTION Frames: 1 Frame Time: 0.03 0 0 0";
    const auto file = [&](const std::string& data, const std::string& path) { return "file " + c.offer.Put(B(data)) + " " + std::to_string(data.size()) + " " + path + "\n"; };
    c.Start("moves", c.offer.Resource("moves", {"print('moves is here')"}, file(wave, "motions/Wave.bvh") + file(lamp, "motions/lamp.bvh")));
    c.Until([&] { return c.Said("moves is here"); });
    Check(c.Run("dance", "CreateThread(function() local m repeat m = ScarlettMotion('@moves/motions/Wave.bvh') Wait(0) until m ~= nil print('info', ('%.2f %d %.2f %.2f %.0f'):format(m.length, m.frames, m.x, m.y, m.heading)) end)")
        && c.Until([&] { return c.Said("info\t1.00 31 0.47 0.00 57"); }), "motions: what a file has, in metres and degrees");
    Check(c.Run("play", "print('asked', ScarlettPlayMotion(PlayerPedId(), '@moves/motions/Wave.bvh', { again = true, speed = 9, only = 'upper', from = 0.5, fade = 100, ms = 5000 }), ScarlettMotionNow(PlayerPedId()).loading)")
        && c.Said("asked\ttrue\ttrue") && c.Until([&] { return c.link.moving.size() == 1; }), "motions: a script asks for one on its player");
    const auto& how = c.link.moving.front().how;
    Check(c.link.moving.front().who == c.link.me && how.again && how.speed == 4 && how.only == scarlett::motion::Only::Upper && how.from == 0.5 && how.fadeIn == 100 && how.ms == 5000 && c.link.moving.front().where[0] == 1 && c.link.moving.front().where[5] == -1,
          "motions: with what it said, and the bones of that body");
    Check(c.Run("now", "local n = ScarlettMotionNow(PlayerPedId()) print('now', n.file, n.at, ('%.2f'):format(n.length), n.loading, ScarlettMotionNow(12345))") && c.Said("now\t@moves/motions/Wave.bvh\t0.5\t1.00\tfalse\tnil"), "motions: how far it is");
    c.link.limp = true;
    Check(c.Until([&] { return c.link.moving.empty(); }), "motions: who falls stops doing it");
    c.link.limp = false;
    Check(c.Run("none", "print('no', ScarlettPlayMotion(PlayerPedId(), 'motions/none.bvh'), ScarlettPlayMotion(987654, '@moves/motions/Wave.bvh'), pcall(ScarlettPlayMotion))") && c.Said("no\tfalse\tfalse\tfalse")
        && c.Said("motions/none.bvh: it is not in the files of its fxmanifest.lua"), "motions: what is not there, or is of nobody, is not done");
    // It may be told before the resource has finished starting: another thread reads it.
    c.Run("lamp", "print('lamp', ScarlettPlayMotion(PlayerPedId(), '@moves/motions/lamp.bvh'))");
    Check(c.Until([&] { return c.Said("lamp\ttrue") && c.Said("@moves/motions/lamp.bvh: no joint is called Hips"); }), "motions: and a file that has nobody in it is told");
    c.Run("last", "ScarlettPlayMotion(PlayerPedId(), '@moves/motions/Wave.bvh')");
    c.Until([&] { return c.link.moving.size() == 1; });
    Check(c.Run("stop", "print('stops', ScarlettStopMotion(PlayerPedId(), 50), ScarlettStopMotion(4))") && c.Said("stops\ttrue\tfalse") && c.link.moving.empty(), "motions: it stops when it is told");
    c.Run("last", "ScarlettPlayMotion(PlayerPedId(), '@moves/motions/Wave.bvh')");
    c.Until([&] { return c.link.moving.size() == 1; });
    c.Stop("last");
    Check(c.Until([&] { return c.link.moving.empty(); }), "motions: and with its resource");
    c.link.postures = false;
    c.Run("off", "ScarlettPlayMotion(PlayerPedId(), '@moves/motions/Wave.bvh')");
    Check(c.Until([&] { return c.Said("without them nobody would see it"); }), "motions: without the postures it is said why it is not done");
}

/// The stations of the server, in the game of each player: bazaar/scarlett-radio.
static void RadioOfTheServer() {
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   radio: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring mine = std::wstring(bazaar) + L"\\scarlett-radio\\";
    Client c(L"radio");
    c.link.language = "en";
    c.link.mix.Listen({100, 200, 30}, 0);
    const NativeHandle other{0x9A, 1};
    bool sits = true, drives = true, own = true;
    float away = 10;
    c.link.around = {Seen{c.link.car, 0, 100, 200, 30}, Seen{other, 0, 110, 200, 30}};
    c.link.numbers[other.lo] = 78;
    c.link.bodies[78] = other;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        const auto give = [&](const NativeHandle& h) { ret[0] = h.lo; ret[1] = h.hi; };
        if (name == "GetEntityCoords") { ret[0] = Two(in.at[0] == other.lo ? 100 + away : 100, 200); ret[1] = detail::FloatCell(30); }
        else if (name == "GetVehiclePedIsIn" && sits) give(c.link.car);
        else if (name == "GetPedInVehicleSeat" && drives && in.at[0] == c.link.car.lo) give(c.link.me);
        else if (name == "IsVehicleRadioOn") ret[0] = own && in.at[0] == c.link.car.lo;
        else if (name == "DoesEntityExist" || name == "IsEntityAVehicle") ret[0] = 1;
        return true;
    };
    c.Join();
    const auto hear = [&](int pieces = 40) { double loud = 0; for (int k = 0; k < pieces; ++k) { int32_t l[480]{}, r[480]{}; c.link.mix.Pull(l, r, 480); loud = (std::max)(std::fabs(double(l[479])), std::fabs(double(r[479]))); } return loud; };
    const auto sounds = [&](size_t n) { return c.Until([&] { hear(4); return c.link.mix.Count().sounds == n; }); };
    const auto asked = [&] { const Message* m = c.Sent(MessageKind::ClientEvent, "scarlett-radio:tune"); return m ? Hex(m->data) : std::string("nothing"); };
    std::string files;
    for (const auto& [path, loud] : {std::pair<std::string, int16_t>{"songs/a.wav", int16_t(9000)}, {"songs/b.wav", int16_t(3000)}, {"songs/rock/c.wav", int16_t(6000)}}) {
        const std::string wave = WaveText(20, loud);
        files += "file " + c.offer.Put(B(wave)) + " " + std::to_string(wave.size()) + " " + path + "\n";
    }
    c.Start("scarlett-radio", c.offer.Resource("scarlett-radio", {FileText(std::wstring(base) + L"\\scarlett\\lib.lua"), FileText(mine + L"config.lua"), FileText(mine + L"client.lua")}, files));
    Check(c.Until([&] { return c.Reported("scarlett-radio") >= 0; }) && c.Reported("scarlett-radio") == 0 && c.Sent(MessageKind::ClientEvent, "scarlett-radio:here"), "radio: it starts, and asks for the stations");
    c.world.OfferCommand("/radio");
    c.Step(3);
    Check(c.Said("no songs of its own"), "radio: until they come there is nothing to choose");
    {
        mp::Writer w;
        w.Array(2).Array(2);
        const auto station = [&](const char* id, const char* name, std::initializer_list<const char*> songs) {
            w.Map(3).Text("id").Text(id).Text("name").Text(name).Text("songs").Array(songs.size());
            for (const char* s : songs) w.Map(3).Text("file").Text(s).Text("title").Text(std::string("Song ") + s[std::strlen(s) - 5]).Text("seconds").Number(20);
        };
        station("radio", "Scarlett FM", {"songs/a.wav", "songs/b.wav"});
        station("rock", "Rock", {"songs/rock/c.wav"});
        w.Int(25'000);  // it began so long ago: the second song, in its second 5
        c.Event("scarlett-radio:stations", w.Take());
    }
    c.Step(40);
    Check(c.link.mix.Count().sounds == 0 && c.link.did.empty(), "radio: with nothing tuned nothing is heard, and the radio of the game is left alone");

    c.Bag("entity:77", "scarlettRadio", mp::Writer().Text("radio").Take());
    Check(sounds(1) && hear() > 1900 && hear() < 2300, "radio: in the car that is tuned, the song of now: " + std::to_string(hear()));
    Check(c.Said("Scarlett FM: Song b"), "radio: and its name");
    Check(c.Until([&] { return !c.link.did.empty(); }) && c.link.did.back() == "radio " + std::to_string(c.link.car.lo) + " 0", "radio: the one of the game goes off");
    own = false;
    c.Step(30);
    c.link.log.clear();
    c.now += 16'000;
    Check(c.Until([&] { return c.Said("Scarlett FM: Song a"); }) && c.Until([&] { return hear() > 6000 && hear() < 6600; }) && sounds(1), "radio: after the last one comes the first one: " + std::to_string(hear()));
    c.Step(200);
    c.sent.clear();
    c.world.OfferCommand("/radio ro");
    c.Step(3);
    Check(asked() == "91a4726f636b", "radio: /radio with how a station begins: " + asked());
    c.world.OfferCommand("/radio jazz");
    c.Step(3);
    Check(c.Said("The stations are: Scarlett FM, Rock"), "radio: and which ones there are");
    c.sent.clear();
    own = true;  // the player chose one in the wheel of the game
    Check(c.Until([&] { return asked() != "nothing"; }) && asked() == "91c0", "radio: who turns on the one of the game wants that one: " + asked());
    c.Bag("entity:77", "scarlettRadio", mp::Writer().Nil().Take());
    Check(sounds(0), "radio: and this one ends");

    // Somebody else's, from outside.
    sits = false;
    c.Bag("entity:78", "scarlettRadio", mp::Writer().Text("rock").Take());
    Check(sounds(1) && hear() > 300 && hear() < 2100, "radio: the one of a car that is near is heard lower: " + std::to_string(hear()));
    c.world.OfferCommand("/radio rock");
    c.Step(3);
    Check(c.Said("From one of the front seats"), "radio: on foot there is none to choose");
    away = 40;
    Check(sounds(0), "radio: and not from far");
    c.Event("scarlett-radio:speaker", mp::Writer().Array(1).Map(6).Text("name").Text("bar").Text("x").Number(100).Text("y").Number(205).Text("z").Number(30).Text("reach").Number(30).Text("station").Text("rock").Take());
    Check(sounds(1) && hear() > 1500, "radio: a speaker: " + std::to_string(hear()));
    c.Event("scarlett-radio:speaker", mp::Writer().Array(0).Take());
    Check(sounds(0), "radio: until one goes away");
    sits = true;
    drives = false;
    c.Bag("entity:77", "scarlettRadio", mp::Writer().Text("rock").Take());
    c.sent.clear();
    Check(sounds(1), "radio: who sits behind hears it too");
    c.Step(300);
    Check(asked() == "nothing", "radio: and does not choose for the others");
    c.Stop("scarlett-radio");
    Check(sounds(0), "radio: with the resource it ends");
    Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "radio: no errors");
}

static void Sounds() {
    Client c(L"sounds");
    float carX = 100;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) { ret[0] = ret[1] = 0; if (name == "GetEntityCoords") { ret[0] = Two(in.at[0] == c.link.car.lo ? carX : 100, 200); ret[1] = detail::FloatCell(30); } return true; };
    c.Join();
    const auto hear = [&](int pieces = 12) { double loud = 0; for (int k = 0; k < pieces; ++k) { int32_t l[480]{}, r[480]{}; c.link.mix.Pull(l, r, 480); loud = (std::max)(std::fabs(double(l[479])), std::fabs(double(r[479]))); } return loud; };
    const std::string wave = WaveText(2, 9000), mp3 = "ID3 this is not for here";
    const auto file = [&](const std::string& data, const std::string& path) { return "file " + c.offer.Put(B(data)) + " " + std::to_string(data.size()) + " " + path + "\n"; };
    c.Start("bar", c.offer.Resource("bar", {"print('bar is here')"}, file(wave, "sounds/Bell.wav") + file(mp3, "sounds/song.mp3") + file(mp3, "sounds/bad.ogg")));
    c.Until([&] { return c.Said("bar is here"); });
    c.link.mix.Listen({100, 200, 30}, 0);
    Check(c.Run("club", "bell = ScarlettPlaySound('@bar/sounds/Bell.wav', { at = vector3(103.0, 200.0, 30.0), range = 20.0, volume = 0.5 }) print('number', bell, ScarlettSoundState(bell).state, ScarlettPlaySound('sounds/none.ogg'), ScarlettFindSound('bell'), ScarlettFindSound('song'))")
        && c.Said("number\t1\tloading\tnil\t@bar/sounds/Bell.wav\tnil") && c.Said("sounds/none.ogg: it is not in the files of its fxmanifest.lua"), "sounds: a script asks for one, also by its name");
    Check(c.Until([&] { return c.link.mix.Count().sounds == 1; }) && hear() > 3000 && hear() < 4501, "sounds: it is heard in its place");
    Check(c.Run("more", "print('mine', ScarlettStopSound(1), ScarlettChangeSound(1, { volume = 1.0 })) print('wrong', pcall(ScarlettPlaySound, '@bar/sounds/Bell.wav', { at = vector3(1e9, 0.0, 0.0) }))") && c.Said("mine\tfalse\tfalse") && c.Said("wrong\tfalse"), "sounds: each one with its own");
    c.Run("bad", "ScarlettPlaySound('@bar/sounds/bad.ogg')");
    Check(c.Until([&] { return c.Said("@bar/sounds/bad.ogg: it is neither a WAV nor an Opus. Make it again with ffmpeg"); }), "sounds: what is not one is told");
    c.world.OfferCommand("/sounds 50%");
    c.Step(2);
    Check(c.Said("The sounds of the resources are at 50%. Now: club (1). /sounds 0-100") && c.link.kept == 50 && hear() < 2251, "sounds: the player lowers them");
    c.world.OfferCommand("/sounds on");
    // With the names of FiveM, from BaseResources/sounds.
    wchar_t folder[MAX_PATH]{};
    if (GetEnvironmentVariableW(L"SCARLETT_BASE", folder, MAX_PATH)) {
        c.Stop("club");
        c.Until([&] { hear(1); return c.link.mix.Count().sounds == 0; });
        Check(c.Run("sounds", FileText(std::wstring(folder) + L"\\sounds\\client.lua"), "meta provide xsound\nmeta provide interact-sound\n"), "sounds: the resource of the server starts");
        Check(c.Run("shop", "exports.xsound:PlayUrlPos('till', './sounds/bell.ogg', 0.5, vector3(100.0, 203.0, 30.0), true, { onPlayStart = function(s) print('begins', s.id, s.loop) end }) exports['xsound']:Distance('till', 15) exports.xsound:PlayUrl('web', 'https://example.org/song.mp3', 1.0)"
            " CreateThread(function() Wait(300) local i = exports.xsound:getInfo('till') print('till', i.playing, i.distance, i.maxDuration, exports.xsound:soundExists('web'), exports.xsound:isPlayerCloseToAnySound()) exports.xsound:Pause('till') Wait(200) print('then', exports.xsound:isPaused('till'), exports.xsound:isPlaying('till')) exports.xsound:Destroy('till') end)"), "sounds: a script that asks xsound");
        Check(c.Until([&] { hear(1); return c.Said("till\ttrue\t15.0\t2.0\tfalse\ttrue"); }) && c.Said("begins\ttill\ttrue") && c.Said("the sounds of the internet are not heard"), "sounds: it is heard with its names, and not the internet");
        Check(c.Until([&] { hear(1); return c.Said("then\ttrue\tfalse") && c.link.mix.Count().sounds == 0; }), "sounds: it waits and ends");
        c.Event("InteractSound_CL:PlayWithinDistance", mp::Writer().Array(4).Vector(mp::Vec{101, 200, 30}).Number(8).Text("bell").Number(1).Take());
        c.Event("InteractSound_CL:PlayOnOne", mp::Writer().Array(2).Text("nothing").Number(1).Take());
        c.Event("sounds:do", mp::Writer().Array(5).Text("PlayUrl").Text("all").Text("nui://bar/sounds/Bell.wav").Number(1).Bool(false).Take());
        Check(c.Until([&] { hear(1); return c.link.mix.Count().sounds == 2; }) && c.Said("'nothing': no resource has a sound with that name"), "sounds: the events of interact-sound, and the server");
        c.Stop("sounds");
        c.Until([&] { hear(1); return c.link.mix.Count().sounds == 0; });
    }
    c.link.around = {Seen{c.link.car, 0, 100, 200, 30}};
    c.Run("radio", "radio = ScarlettPlaySound('@bar/sounds/Bell.wav', { entity = GetGamePool('CVehicle')[1], range = 20.0, loop = true, fade = 0 }) CreateThread(function() while true do Wait(50) local s = ScarlettSoundState(radio) print('radio', s and s.state, s and s.length) end end)");
    Check(c.Until([&] { return c.Said("radio\tplaying\t2.0"); }) && hear(260) > 7000, "sounds: a radio in a car, when the bell is over");
    Check(c.Until([&] { c.Step(1); return c.link.mix.Count().sounds == 1; }), "sounds: what is over leaves");
    carX = 130;
    c.Step(3);
    Check(hear() == 0, "sounds: the car goes away with it");
    carX = 100;
    c.Step(3);
    c.link.gone = {c.link.car.lo};
    Check(c.Until([&] { hear(1); return c.link.mix.Count().sounds == 0 && c.Said("radio\tnil"); }), "sounds: and without the car there is none");
    c.Run("last", "for i = 1, 40 do ScarlettPlaySound('@bar/sounds/Bell.wav', { loop = true }) end");
    Check(c.Until([&] { return c.link.mix.Count().sounds == 32; }) && c.Said("there are already 32 sounds of this resource"), "sounds: no resource fills it");
    c.Stop("last");
    Check(c.Until([&] { hear(1); return c.link.mix.Count().sounds == 0; }), "sounds: with the resource they end");
    c.Run("again", "ScarlettPlaySound('@bar/sounds/Bell.wav', { loop = true })");
    c.Until([&] { return c.link.mix.Count().sounds == 1; });
    c.Convar("scarlett_sounds", "off");
    Check(c.Until([&] { return c.link.mix.Count().sounds == 0; }), "sounds: the server turns them off");
    c.Convar("scarlett_sounds", "on");
    c.Run("once", "ScarlettPlaySound('@bar/sounds/Bell.wav', { loop = true })");
    c.Until([&] { return c.link.mix.Count().sounds == 1; });
    c.world.StopAll();
    Check(c.link.mix.Count().sounds == 0, "sounds: out of the server there is silence");
}

/// bazaar/scarlett-builder in the game of an admin.
static void Builder() {
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   builder: ScarlettServer is not beside this repository, not checked\n"); return; }
    std::vector<std::string> code;
    for (const wchar_t* n : {L"config.lua", L"texts.lua", L"client.lua"}) code.push_back(FileText(std::wstring(folder) + L"\\scarlett-builder\\" + n));
    Client c(L"builder");
    std::string last;
    int drawn = 0, deleted = 0;
    bool there = true;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = ret[1] = 0;
        if (name == "GetEntityCoords") { ret[0] = Two(100, 200); ret[1] = detail::FloatCell(31); }
        else if (name == "GetFrameTime") ret[0] = detail::FloatCell(0.1f);
        else if (name == "IsModelInCdimage") ret[0] = there;
        else if (name == "DoesEntityExist") ret[0] = 1;
        else if (name == "DrawLightWithRange") ++drawn;
        else if (name == "DeleteEntity") ++deleted;
        else if (name == "SetEntityCoordsNoOffset") { char t[60]; std::snprintf(t, sizeof(t), "%.1f %.1f %.1f", F(in.at[2]), F(in.at[2] >> 32), F(in.at[3])); last = t; }
        return true;
    };
    c.Join();
    const auto text = [](const std::string& s) { return mp::Writer().Array(1).Text(s).Take(); };
    const auto sent = [&](const char* name) { const Message* m = c.Sent(MessageKind::ClientEvent, std::string("scarlett-builder:") + name); return m ? Hex(m->data) : std::string(); };
    const auto press = [&](int key) { c.pages.down.insert(key); c.Step(2); c.pages.down.erase(key); c.Step(2); };
    c.Start("scarlett-builder", c.offer.Resource("scarlett-builder", code));
    Check(c.Until([&] { return c.Reported("scarlett-builder") == 0 && !sent("ready").empty(); }), "builder: it starts and asks for what there is");
    c.Event("scarlett-builder:all", mp::Writer().Array(2).Int(4).Text("object prop_am_bench_01a 101.00 200.00 30.00 heading 0.0\nlight 100.00 200.00 33.00 color 255 0 0").Take());
    Check(c.Until([&] { return drawn > 0 && c.link.orders.size() == 1 && !last.empty(); }) && last == "101.0 200.0 30.0", "builder: and it is there");
    c.Event("scarlett-builder:hold", text("prop_am_table_01a"));
    Check(c.Until([&] { return c.link.orders.size() == 2 && last == "100.0 203.0 30.0"; }), "builder: what is being put is in front of the player: " + last);
    c.pages.down.insert(0x49);
    c.Step(5);
    c.pages.down.erase(0x49);
    press(0x42);
    Check(last != "100.0 203.0 30.0" && sent("put").find(Hex(B("prop_am_table_01a"))) != std::string::npos, "builder: I takes it farther and B puts it");
    const int kept = deleted;
    press(0x08);
    Check(kept == 0 && deleted == 1, "builder: Backspace ends, and the one that was being put goes");
    c.Event("scarlett-builder:one", mp::Writer().Array(3).Int(5).Int(3).Text("object prop_am_table_01a 100.00 205.00 30.00").Take());
    Check(c.Until([&] { return c.link.orders.size() == 3; }), "builder: the new thing comes for everybody, and only that one");
    c.Event("scarlett-builder:nearest", mp::Writer().Array(0).Take());
    c.Step(3);
    Check(sent("remove").find(Hex(B("object prop_am_bench_01a 101.00"))) != std::string::npos, "builder: the nearest one is the one that is removed");
    c.sent.clear();
    c.Event("scarlett-builder:one", mp::Writer().Array(2).Int(9).Int(1).Take());
    c.Step(3);
    Check(!sent("ready").empty(), "builder: who missed something asks for all of it");
    c.link.ahead = {0x3505FBFE0F42198Full, 12, {101, 201, 30.5f}, {2, 2, 3}, 3.2f};
    c.Event("scarlett-builder:ahead", mp::Writer().Array(1).Number(0.5).Take());
    c.Step(3);
    Check(sent("hide").find(Hex(B("0x3505FBFE0F42198F"))) != std::string::npos, "builder: the piece of the city in front goes to the server");
    c.sent.clear();
    c.link.ahead.size = {400, 300, 5};
    c.Event("scarlett-builder:ahead", mp::Writer().Array(1).Number(0.5).Take());
    c.Step(3);
    Check(sent("hide").empty() && c.Said("it may be the ground"), "builder: but not a whole street");
    there = false;
    c.link.log.clear();
    c.Event("scarlett-builder:hold", text("nobody"));
    Check(c.Until([&] { return c.Said("This game has no object called 'nobody'"); }), "builder: a name that does not exist is told");
}

/// Without words, all. With them, only those: several of these can go at the same time.
/// What moves a body: the clips of the game, and what the resources of FiveM ask for with the names of GTA V.
static void Gestures() {
    namespace cl = scarlett::clips;
    {
        cl::Blocks blocks;
        cl::Clip c;
        c.set = 0x11, c.name = 0x22;
        const auto* p = static_cast<const uint8_t*>(blocks.Next(c));
        const auto u = [&](size_t at) { uint32_t v; std::memcpy(&v, p + at, 4); return v; };
        const auto f = [&](size_t at) { float v; std::memcpy(&v, p + at, 4); return v; };
        Check(reinterpret_cast<uintptr_t>(p) % 16 == 0 && u(0x08) == 0x11 && u(0x0C) == 0x22 && f(0x14) == 1 && u(0x1C) == 0 && u(0x28) == 0xFFFFFFFF && u(0x38) == 0x4000 && p[0x40] == 0, "gestures: a clip with the whole body, as the game reads it");
        cl::ReadFlags(49, c);
        c.ms = 1500;
        const auto* before = p;
        p = static_cast<const uint8_t*>(blocks.Next(c));
        Check(p != before && u(0x1C) == scarlett::script::detail::Joaat("bonemask_upperonly") && u(0x28) == 1500 && u(0x38) == (0x4000u | 1u | 48u) && p[0x40] == 1 && before[0x40] == 0, "gestures: and one of the upper body, that starts again, while they walk");
    }
    Client c(L"gestures");
    c.Join();
    bool hands = false;
    std::vector<std::pair<std::string, uint32_t>> names;
    c.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        names.emplace_back(name, in.count > 2 ? uint32_t(in.at[2]) : 0u);
        if (name == "DoesAnimDictExist" || name == "HasAnimDictLoaded") ret[0] = in.at[0] == scarlett::script::detail::Joaat("this@game");
        else if (name == "TaskHandsUp") hands = true;
        else if (name == "IsPedUsingScenarioHash") ret[0] = 1;
        return true;
    };
    const auto asked = [&](const char* what) { return std::count_if(names.begin(), names.end(), [&](const auto& n) { return n.first == what; }); };
    Check(c.Run("own", R"LUA(
        local me = PlayerPedId()
        print('own', ScarlettPlayClip(me, 'this@game', 'wave', { ms = 900, only = 'arms', speed = 2 }), ScarlettPlayClip(me, 'this@game', 'wave', 49), ScarlettPlayClip(me, 'not@loaded', 'wave'), ScarlettPlayClip(0, 'this@game', 'wave'), (pcall(ScarlettPlayClip, me)))
    )LUA") && c.Said("own\ttrue\ttrue\tfalse\tfalse\tfalse") && c.link.clips.size() == 3 && c.link.clips[0].second.part == cl::Part::Arms && c.link.clips[0].second.ms == 900 && c.link.clips[0].second.speed == 2 && c.link.clips[1].second.again,
        "gestures: a resource plays a clip of the game");
    c.link.clips.clear();
    Check(c.Run("five", R"LUA(
        local me = PlayerPedId()
        RequestAnimDict('this@game') while not HasAnimDictLoaded('this@game') do Wait(0) end
        TaskPlayAnim(me, 'this@game', 'wave', 8.0, -8.0, 700, 49, 0, false, false, false)
        RequestAnimDict('mp_player_intdrink') while not HasAnimDictLoaded('mp_player_intdrink') do Wait(0) end
        print('before', IsEntityPlayingAnim(me, 'mp_player_intdrink', 'loop_bottle', 3))
        TaskPlayAnim(me, 'mp_player_intdrink', 'loop_bottle', 1.0, -1.0, 2000, 49, 0, 0, 0, 0)
        print('drinks', IsEntityPlayingAnim(me, 'mp_player_intdrink', 'loop_bottle', 3), IsEntityPlayingAnim(me, 'mp_player_intdrink', 'other', 3))
        CreateThread(function() Wait(2500) print('later', IsEntityPlayingAnim(me, 'mp_player_intdrink', 'loop_bottle', 3)) end)
    )LUA") && c.Said("before\tfalse") && c.Said("drinks\ttrue\tfalse") && c.link.clips.size() == 1 && c.link.clips[0].second.ms == 700 && asked("TaskStartScenarioInPlaceHash") == 1,
        "gestures: an animation of this game is that one, and one of GTA V is the scene that looks like it");
    const auto ended = asked("ClearPedTasks");
    c.now += 2600;
    c.Step(3);
    Check(c.Said("later\tfalse") && asked("ClearPedTasks") == ended + 1, "gestures: it ends when it was said");
    Check(c.Run("six", R"LUA(
        local me = PlayerPedId()
        TaskPlayAnim(me, 'missminuteman_1ig_2', 'handsup_base', 8.0, 8.0, -1, 50, 0, false, false, false)
        print('hands', IsEntityPlayingAnim(me, 'missminuteman_1ig_2', 'handsup_base', 3))
        StopAnimTask(me, 'missminuteman_1ig_2', 'handsup_base', 1.0)
        print('down', IsEntityPlayingAnim(me, 'missminuteman_1ig_2', 'handsup_base', 3))
        TaskPlayAnim(me, 'nobody@knows', 'this', 8.0, 8.0, -1, 1, 0, false, false, false)
        print('unknown', IsEntityPlayingAnim(me, 'nobody@knows', 'this', 3))
        ClearPedTasks(me)
        print('cleared', IsEntityPlayingAnim(me, 'nobody@knows', 'this', 3))
        TaskStartScenarioInPlace(me, 'WORLD_HUMAN_SMOKING', 0, true)
        print('smokes', IsPedUsingScenario(me, 'WORLD_HUMAN_SMOKING'))
    )LUA") && hands && c.Said("hands\ttrue") && c.Said("down\tfalse") && c.Said("unknown\ttrue") && c.Said("cleared\tfalse") && c.Said("smokes\ttrue") && asked("TaskStartScenarioInPlaceHash") == 2 && std::count(names.begin(), names.end(), std::make_pair(std::string("TaskStartScenarioInPlaceHash"), 0x53C5566Fu)) == 1 && std::count(names.begin(), names.end(), std::make_pair(std::string("IsPedUsingScenarioHash"), 0x53C5566Fu)) == 1,
        "gestures: hands up, one that nobody knows, and the scenes of GTA V");

    // The resource that every server has: its menu on the page of the core, and its orders.
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   gestures: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring core = std::wstring(base) + L"\\scarlett\\", mine = std::wstring(bazaar) + L"\\scarlett-gestures\\";
    Client d(L"gestures2");
    d.Join();
    d.link.language = "es";
    uint32_t scene = 0, cleared = 0;
    bool knows = true, man = true, driving = false, bench = false, sits = false;
    mp::Vec at;
    double heading = 0;
    float stick = 0;
    d.link.play = [&](const std::string& name, const Cells& in, uint64_t* ret) {
        ret[0] = 0;
        if (name == "DoesEntityExist") ret[0] = 1;
        else if (name == "IsPedMale") ret[0] = man;
        else if (name == "IsPedInAnyVehicle") ret[0] = driving;
        else if (name == "GetEntityCoords") { ret[0] = Two(float(at.x), float(at.y)); ret[1] = Two(float(at.z), 0); }
        else if (name == "TaskGoToCoordAnyMeans" || name == "SetEntityCoordsNoOffset") at = {detail::CellFloat(in.at[2]), detail::CellFloat(in.at[2] >> 32), detail::CellFloat(in.at[3])};
        else if (name == "SetEntityHeading") heading = detail::CellFloat(in.at[2]);
        else if (name == "GetPedBoneIndex") ret[0] = 1;
        else if (name == "GetEntityHealth") ret[0] = 200;
        else if (name == "TaskStartScenarioInPlaceHash") scene = knows ? uint32_t(in.at[2]) : 0;
        else if (name == "IsPedUsingScenarioHash") ret[0] = scene != 0 && scene == uint32_t(in.at[2]);
        else if (name == "ClearPedTasks") { scene = 0; ++cleared; }
        else if (name == "GetControlNormal") ret[0] = detail::FloatCell(stick);
        else if (name == "FindScenarioOfTypeHash") ret[0] = bench ? 0xB1 : 0;
        else if (name == "GetScenarioPointType") ret[0] = 0xD764A948u;
        else if (name == "TaskUseScenarioPoint") sits = true;
        else if (name == "IsPedUsingThisScenario") ret[0] = sits;
        if (name == "ClearPedTasks") sits = false;
        return true;
    };
    const auto run = [&](const std::string& id, const std::vector<std::string>& code, const std::string& more = "") {
        d.Start(id, d.offer.Resource(id, code, more));
        return d.Until([&] { return d.Reported(id) >= 0; }) && d.Reported(id) == 0;
    };
    const auto type = [&](const std::string& line) { d.link.log.clear(); d.pages.log.clear(); d.world.OfferCommand("/" + line); d.Step(8); };
    const auto pick = [&](int token, int index) { d.pages.log.clear(); d.pages.Call("scarlett", "pick", "{\"token\":" + std::to_string(token) + ",\"index\":" + std::to_string(index) + "}"); d.Step(8); };
    const auto motion = [&](const std::wstring& name) { const std::string t = FileText(mine + L"motions\\" + name + L".bvh"); return "file " + d.offer.Put(B(t)) + " " + std::to_string(t.size()) + " motions/highfive_" + (name.back() == L'a' ? "a" : "b") + ".bvh\n"; };
    Check(run("scarlett", {FileText(core + L"lib.lua"), FileText(core + L"client.lua")}, "file " + d.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n") &&
        run("scarlett-gestures", {FileText(core + L"lib.lua"), FileText(mine + L"config.lua"), FileText(mine + L"list.lua"), FileText(mine + L"two.lua"), FileText(mine + L"client.lua")},
            motion(L"highfive_a") + motion(L"highfive_b")), "gestures: the resource starts");
    d.pages.Call("scarlett", "ready");
    d.Step(4);
    type("e sit");
    Check(scene == 0xA1D77BBF, "gestures: /e sit");
    d.now += 400;
    d.Step(8);
    type("e Brazos cruzados");
    Check(scene == 0x03F4C5C7, "gestures: by its name in the other language, one after another");
    d.now += 400;
    d.Step(8);
    d.pages.down = {'W'};
    d.Step(8);
    d.pages.down.clear();
    Check(scene == 0 && cleared == 1, "gestures: walking ends it");
    type("e wait");
    d.now += 400;
    d.Step(8);
    const bool waits = scene == 0x27800188;
    stick = -0.8f;
    d.Step(8);
    stick = 0;
    Check(waits && scene == 0 && cleared == 2, "gestures: also with the stick of a gamepad");
    type("e fumarp");
    const bool begins = scene == 0x4226A092;
    type("e parar");
    Check(begins && scene == 0 && cleared == 3, "gestures: the beginning of a word is enough, and a word to stop");
    type("e baila");
    const bool several = scene == 0 && d.pages.Saw("bailarmal");
    type("e nada de esto");
    Check(several && scene == 0 && d.pages.Saw("nada de esto"), "gestures: when there are several it says which, and when there is none, that");
    type("e flirt");
    const bool notHis = scene == 0 && d.pages.Saw("no tiene ese gesto");
    type("e stretch");
    const bool his = scene == 0xD9FB3C93;
    type("e stop");
    man = false;
    type("e stretch");
    Check(notHis && his && scene == 0x65591ABB, "gestures: each body has its own");
    type("e stop");
    man = true;
    knows = false;
    type("e wait");
    d.now += 2600;
    d.Step(10);
    Check(d.pages.Saw("no sabe hacer eso"), "gestures: if the game does not want it, it is said");
    knows = true;
    driving = true;
    type("e wait");
    Check(scene == 0 && d.pages.Saw("a pie"), "gestures: not in a vehicle");
    driving = false;
    // For two: this player is asked, says yes, goes to their side and begins when the server says so.
    const auto told = [&](const std::string& name) { return std::count_if(d.sent.begin(), d.sent.end(), [&](const Message& m) { return m.name == "scarlett-gestures:" + name; }); };
    type("e hug");
    Check(told("two") == 1 && scene == 0, "gestures: one for two is asked to the server");
    type("e yes");
    Check(told("answer") == 0, "gestures: there is nothing to answer yet");
    d.Event("scarlett-gestures:asked", mp::Writer().Array(1).Int(12000).Take());
    type("e si");
    type("e si");
    Check(told("answer") == 1, "gestures: yes, once");
    type("e wait");
    d.Event("scarlett-gestures:prepare", mp::Writer().Array(4).Text("highfive").Text("b").Vector({0, 0, 0}).Number(90).Take());
    const bool ready = d.Until([&] { return told("ready") == 1; });
    Check(ready && scene == 0 && std::hypot(at.x + 0.96, at.y) < 0.02 && std::fabs(heading - 4.7124) < 0.01, "gestures: what was being done ends, and they go in front of who asked, looking at them");
    Check(d.link.moving.empty(), "gestures: they wait for each other");
    d.Event("scarlett-gestures:begin", mp::Writer().Array(0).Take());
    Check(d.Until([&] { return d.link.moving.size() == 1; }) && !d.link.moving.front().how.again && d.link.moving.front().length > 1.5, "gestures: and begin");
    d.now += 400;
    d.Step(8);
    d.pages.down = {'W'};
    d.Step(8);
    d.pages.down.clear();
    Check(told("end") == 1, "gestures: walking ends it for both");
    d.Event("scarlett-gestures:over", mp::Writer().Array(1).Text("left").Take());
    d.Step(8);
    Check(d.link.moving.empty() && d.pages.Saw("se ha ido"), "gestures: and it is over");
    d.Event("scarlett-gestures:prepare", mp::Writer().Array(4).Text("hug").Text("a").Vector({0, 0, 0}).Number(90).Take());
    Check(d.Until([&] { return told("ready") == 2; }), "gestures: one whose files are not there is not begun");
    d.Event("scarlett-gestures:over", mp::Writer().Array(0).Take());
    d.Step(4);
    // The benches of the city: none near, one that the server gives, and one that somebody else has.
    type("e asiento");
    Check(!sits && d.pages.Saw("ningún sitio libre"), "gestures: no seat near");
    bench = true;
    const auto answers = [&](bool yes) {
        int64_t number = 0;
        for (const Message& m : d.sent) if (m.name == "scarlett:seatAsked") { mp::Reader a(m.data); a.Array(); number = a.Int(); }
        mp::Writer w;
        if (yes) w.Array(4).Int(number).Bool(true).Vector({0, 0, 0}).Int(0); else w.Array(3).Int(number).Bool(false).Text("taken");
        d.Bag("player:3", "scarlett:seat", w.Take());
        d.Step(30);
    };
    type("e seat");
    answers(true);
    const bool seated = sits;
    const uint32_t before = cleared;
    d.pages.down = {'W'};
    d.Step(8);
    d.pages.down.clear();
    Check(seated && !sits && cleared == before + 1, "gestures: in a bench of the city, until they walk");
    type("e seat");
    answers(false);
    Check(!sits && d.pages.Saw("acaba de ocuparlo"), "gestures: another player has that one");
    d.now += 400;
    d.Step(8);
    type("e");
    Check(d.pages.hold.keyboard && d.pages.Saw("\"title\":\"Gestos\"") && d.pages.Saw("Bailar") && d.pages.Saw("Hacer deporte"), "gestures: the menu");
    d.pages.Call("scarlett", "seen", "{\"token\":1}");
    pick(1, 6);
    const bool dances = d.pages.Saw("Perreo") == false && d.pages.Saw("/e bailar");
    pick(2, 1);
    Check(dances && scene != 0 && !d.pages.hold.keyboard, "gestures: one of the menu, that closes to see it");
    d.Stop("scarlett-gestures");
    d.Step(4);
    Check(scene == 0, "gestures: nothing stays when the resource stops");
}

/// What the scripts do to the screen of the game: its panels, its effects, its filters, and whose camera is on.
static void Sight() {
    Client c(L"sight");
    std::vector<std::string> fx;
    c.link.play = [&](const std::string& n, const Cells& in, uint64_t* ret) {
        ret[0] = 0;
        if (n == "AnimpostfxPlayTag") fx.push_back("play " + Hex32(in.at[0]));
        else if (n == "AnimpostfxStopStackhashPostfx") fx.push_back("stop " + Hex32(in.at[0]));
        else if (n == "SetTransitionTimecycleModifier") fx.push_back("filter " + Hex32(in.at[0]));
        else if (n == "SetTimecycleModifierStrength") fx.push_back("strength " + std::to_string(int(std::lround(F(in.at[0]) * 100))));
        else if (n == "ClearTimecycleModifier") fx.push_back("clear");
        return true;
    };
    const auto did = [&] { std::string all; for (const std::string& f : fx) all += f + "; "; fx.clear(); return all; };
    const auto bit = [](const char* name) { return hud::PanelBit(hud::PanelNamed(name)); };
    const char* const shell = "RegisterCommand('NAME', function(_, args) load(table.concat(args, ' '))() end)";
    const auto named = [&](const char* name) { std::string s = shell; return s.replace(s.find("NAME"), 4, name); };
    c.Join();
    Check(c.Run("one", named("a")) && c.Run("two", named("b")), "sight: they start");
    const auto say = [&](const char* to, std::string code) {  // an order takes the quotes away
        for (bool open = true; code.find('\'') != std::string::npos; open = !open) code.replace(code.find('\''), 1, open ? "[[" : "]]");
        c.link.log.clear();
        c.world.OfferCommand(std::string("/") + to + " " + code);
        c.Step(2);
    };
    const auto a = [&](const std::string& code) { say("a", code); };
    const auto b = [&](const std::string& code) { say("b", code); };

    a("print('can', ScarlettHideHud('minimap', 'money'), #ScarlettGetHudParts())");
    Check(c.link.panels == (bit("minimap") | bit("money")) && c.Said("can\ttrue\t" + std::to_string(hud::kPanelCount)), "sight: panels are hidden by their name");
    b("ScarlettHideHud('money') ScarlettHideHud('weapon')");
    a("ScarlettHideHud('money', false)");
    Check(c.link.panels == (bit("minimap") | bit("money") | bit("weapon")), "sight: one that another resource wants out stays out");
    b("ScarlettHideHud('all', false)");
    Check(c.link.panels == bit("minimap"), "sight: and each one lets go of its own");
    a("ScarlettHideHud('radar')");
    Check(c.Said("there is no panel called 'radar'") && c.Said("parachute"), "sight: a name that is not there says which ones are");
    a("ScarlettHideHud('minimap', false) print('radar', IsRadarHidden()) DisplayRadar(false) print('radar', IsRadarHidden())");
    Check(c.link.panels == bit("minimap") && c.Said("radar\tfalse") && c.Said("radar\ttrue"), "sight: the radar of FiveM");
    b("DisplayRadar(true) HideHudComponentThisFrame(3) HideHudComponentThisFrame(1)");
    Check(c.link.panels == (bit("money") | bit("stars")), "sight: whoever speaks last of the radar is right, and the components of GTA V have theirs here");
    c.Step(12);
    Check(c.link.panels == 0, "sight: what is hidden for a frame comes back by itself");
    a("HideHudComponentThisFrame(14) HideHudComponentThisFrame(14)");
    Check(c.link.panels == 0 && c.Said("no panel like the 14"), "sight: one that is not in this game is told");
    a("CreateThread(function() while true do HideHudAndRadarThisFrame() Wait(0) end end)");
    c.Step(30);
    const auto before = c.link.did.size();
    c.Step(30);
    Check(c.link.panels == hud::kEveryPanel && c.link.did.size() == before, "sight: in each frame, all of them, and the game is told once");
    c.link.hidesPanels = false;
    b("print('can', ScarlettHideHud('compass'), #ScarlettGetHudParts())");
    Check(c.Said("can\tfalse\t0"), "sight: another build of the game says that it cannot");
    c.link.hidesPanels = true;
    c.Stop("one");
    c.Step(10);
    Check(c.link.panels == bit("compass"), "sight: what a resource had out comes back when it stops");
    b("ScarlettHideHud('compass', false)");

    did();
    b("print('fx', ScarlettScreenEffect('hurt'), ScarlettScreenEffect(0x1234))");
    const std::string first = did();
    b("ScarlettScreenEffect('hurt')");
    Check(first == "play 9FCA3277; " && c.link.log.empty() && did().empty(), "sight: an effect of the game, only one that is known, and not twice at once: " + first);
    c.Step(260);
    b("ScarlettScreenEffect('hurt') print('on', AnimpostfxIsRunning('DeathFailOut'))");
    Check(did() == "stop 9FCA3277; play 9FCA3277; " && c.Said("on\ttrue"), "sight: later, again");
    b("ScarlettScreenEffect()");
    Check(did() == "stop 9FCA3277; ", "sight: and it ends when it is said");
    const std::string drug = "filter " + Hex32(detail::Joaat("MKU_drugtrip_intro")), clouds = "filter " + Hex32(detail::Joaat("timelapse_sleep"));
    b("print('filter', ScarlettScreenFilter('timelapse_sleep', 1, 2), ScarlettScreenFilter('nonsense'))");
    Check(did() == clouds + "; strength 100; " && c.Said("filter\ttrue\tfalse"), "sight: a filter, only one that is known");
    Check(c.Run("three", named("t")), "sight: another resource");
    say("t", "StartScreenEffect('DrugsMichaelAliensFight', 1000, false) AnimpostfxPlay('ChopVision', 0, true)");
    const std::string over = did();
    c.Step(80);
    Check(over == drug + "; strength 50; " && did() == clouds + "; strength 100; " && c.Said("no effect like 'ChopVision'"), "sight: the last one is seen, for as long as it was said, and then the one below: " + over);
    c.Stop("two");
    c.Step(10);
    Check(did() == "clear; ", "sight: nothing stays when the resource stops");

    say("t", "print('camera', ScarlettGetCameraOwner()) RenderScriptCams(true, false, 0, true, true) print('camera', ScarlettGetCameraOwner())");
    const bool mine = c.Said("camera\tnil") && c.Said("camera\tthree");
    c.link.studio = true;
    say("t", "print('camera', ScarlettGetCameraOwner())");
    Check(mine && c.Said("camera\tcharacter"), "sight: whose camera is on");
    c.Stop("three");
    c.Step(4);
    Check(c.link.panels == 0, "sight: and the game is as it was");
}

/// The camera that comes down from the sky when the player enters, and the panels that each one hides.
static void Sky() {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH)) { std::printf("--   sky: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring at = base;
    const auto core = [&](Client& c) {
        c.sent.clear();
        c.Start("scarlett", c.offer.Resource("scarlett", {FileText(at + L"\\scarlett\\lib.lua"), FileText(at + L"\\scarlett\\client.lua"), FileText(at + L"\\scarlett\\screen_client.lua")}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
        return c.Until([&] { return c.Reported("scarlett") == 0; });
    };
    struct Game {
        bool visible = false, dead = false, shows = false;
        int made = 0, ended = 0, ease = 0;
        float height = 0;
        void Put(Client& c) {
            c.link.language = "en";
            c.link.play = [this](const std::string& n, const Cells& in, uint64_t* ret) {
                ret[0] = 0;
                if (n == "DoesEntityExist") ret[0] = 1;
                else if (n == "IsEntityDead") ret[0] = dead;
                else if (n == "IsScreenFadedIn") ret[0] = visible;
                else if (n == "IsScreenFadedOut") ret[0] = !visible;
                else if (n == "GetEntityCoords") { ret[0] = Two(100, 50); ret[1] = detail::FloatCell(30); }
                else if (n == "CreateCam") ret[0] = uint64_t(6 + ++made);
                else if (n == "DestroyCam") ++ended;
                else if (n == "SetCamCoord") height = F(in.at[2]);
                else if (n == "RenderScriptCams") { shows = in.at[0] != 0; ease = in.at[1] != 0 ? int(in.at[2]) : 0; }
                return true;
            };
        }
    };
    {
        Client c(L"sky");
        Game g;
        g.Put(c);
        c.pages.loading = true;
        c.Join();
        Check(core(c), "sky: the core starts behind the loading screen");
        c.Step(20);
        const bool waits = g.made == 0;
        g.visible = true;
        c.Step(400);
        Check(waits && g.made == 1 && g.shows && g.height == 1030 && c.link.panels == hud::kEveryPanel, "sky: when there is a world, the camera waits at the top: " + std::to_string(g.height));
        c.pages.loading = false;
        c.Step(30);
        const float first = g.height;
        c.Step(70);
        const float second = g.height;
        c.Step(140);
        Check(first < 1030 && first > 900 && second < 600 && second > 500 && g.height < 80 && g.shows, "sky: it comes down in steps: " + std::to_string(int(first)) + " " + std::to_string(int(second)) + " " + std::to_string(int(g.height)));
        c.Step(60);
        Check(!g.shows && g.ease == 1500 && g.ended == 0, "sky: and the one of the game takes over little by little");
        c.Step(120);
        Check(g.ended == 1 && c.link.panels == 0, "sky: nothing is left of it");
        c.world.OfferCommand("/sky");
        c.Step(20);
        const bool again = g.shows && g.made == 2;
        c.pages.down.insert('W');
        c.Step(4);
        Check(again && !g.shows, "sky: whoever wants to walk does not wait");
        c.pages.down.clear();
        c.Step(120);
        c.world.OfferCommand("/sky");
        c.Step(10);
        g.ended = 0;
        Check(c.Run("other", "RenderScriptCams(true, false, 0, true, true)"), "sky: another resource shows its camera");
        c.Step(10);
        Check(g.shows && g.ended == 1 && c.link.panels == 0, "sky: and then ours leaves it");

        c.pages.Call("scarlett", "ready");
        c.pages.log.clear();
        c.world.OfferCommand("/hidehud");
        c.Step(6);
        Check(c.pages.Saw("Panels of the screen") && c.pages.Saw("Compass") && c.pages.hold.keyboard, "sky: the panels, in a menu");
        c.pages.Call("scarlett", "seen", "{\"token\":1}");
        c.pages.log.clear();
        c.pages.Call("scarlett", "pick", "{\"token\":1,\"index\":2}");
        c.Step(6);
        Check(c.link.panels == hud::PanelBit(hud::PanelNamed("compass")) && c.pages.Saw("Hidden"), "sky: one of them is hidden");
        c.Stop("scarlett");
        c.Step(6);
        const bool back = c.link.panels == 0;
        Check(back && core(c), "sky: the core starts again");
        c.Step(60);
        Check(c.link.panels == hud::PanelBit(hud::PanelNamed("compass")) && g.made == 3, "sky: with what the player had chosen, and without another entrance: " + std::to_string(c.link.panels) + " " + std::to_string(g.made));
        Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "sky: no errors");
    }
    for (const int why : {0, 1, 2}) {
        Client c(L"sky" + std::to_wstring(why));
        Game g;
        g.Put(c);
        g.visible = true;
        g.dead = why == 0;
        c.link.studio = why == 1;
        c.pages.loading = true;
        c.Join();
        if (why == 2) c.Convar("scarlett_sky", "off");
        Check(core(c), "sky: starts");
        c.Step(60);
        c.pages.loading = false;
        c.Step(60);
        Check(g.made == 0 && !g.shows, why == 0 ? "sky: not for who is dead" : why == 1 ? "sky: not while they make their character" : "sky: not if the server does not want it");
    }
}

/// The clothes of GTA V by their number, over the ones of this game.
static void ClothesByNumber() {
    using namespace scarlett::clothes;
    const auto stock = [](Client& c) {
        Found f;
        const auto add = [&](uint32_t item, const char* kind, uint8_t bodies, std::vector<uint32_t> looks = {kBase}) { f.pieces.push_back({item, HashOf(kind), bodies, std::move(looks)}); c.link.kinds[item] = HashOf(kind); };
        add(100, "pants", 3); add(110, "pants", 1, {kBase, 7}); add(120, "shirts", 1); add(130, "jackets", 1); add(140, "tshirts", 3); add(150, "hats", 3); add(160, "hats", 1, {kBase, 8}); add(170, "shoes", 1); add(180, "shades", 1); add(190, "masks", 3);
        f.homeless[HashOf("rings")] = 4;
        c.link.shop = f;
        c.link.kinds[20] = HashOf("shirts"); c.link.kinds[21] = HashOf("pants"); c.link.kinds[22] = HashOf("shoes"); c.link.kinds[400] = HashOf("gloves");
        c.link.worn = {20, 21, 22, 30};  // with the number 30 there is something that nobody knows
        c.link.dresses = true;
        c.link.play = [](const std::string& n, const Cells&, uint64_t* ret) { ret[0] = n == "IsPedMale" || n == "DoesEntityExist"; return true; };
    };
    {
        Client c(L"clothes");
        stock(c);
        c.Join();
        Check(c.Run("skin", R"LUA(
            local me = PlayerPedId()
            print('count', GetNumberOfPedDrawableVariations(me, 4), GetNumberOfPedDrawableVariations(me, 11), GetNumberOfPedDrawableVariations(me, 2), GetNumberOfPedPropDrawableVariations(me, 0), GetNumberOfPedPropDrawableVariations(me, 1))
            print('looks', GetNumberOfPedTextureVariations(me, 4, 2), GetNumberOfPedTextureVariations(me, 4, 9), GetNumberOfPedPropTextureVariations(me, 0, 1), IsPedComponentVariationValid(me, 4, 2, 1), IsPedComponentVariationValid(me, 4, 2, 2), IsPedComponentVariationValid(me, 4, 3, 0))
            print('before', GetPedDrawableVariation(me, 4), GetPedDrawableVariation(me, 1), GetPedPropIndex(me, 0), GetPedPropTextureIndex(me, 0))
            SetPedComponentVariation(me, 4, 2, 1, 2)
            SetPedComponentVariation(me, 11, 2, 0, 0)
            SetPedComponentVariation(me, 8, 0, 0, 0)
            SetPedPropIndex(me, 0, 1, 1, true)
            print('at once', GetPedDrawableVariation(me, 4), GetPedTextureVariation(me, 4), GetPedPaletteVariation(me, 4), GetPedPropIndex(me, 0), GetPedPropTextureIndex(me, 0))
        )LUA"), "clothes: a resource of FiveM");
        Check(c.Said("count\t3\t3\t0\t2\t2") && c.Said("looks\t2\t0\t2\ttrue\tfalse\tfalse"), "clothes: how many there are of each one");
        Check(c.Said("before\t-1\t0\t-1\t-1") && c.Said("at once\t2\t1\t2\t1\t1"), "clothes: what is asked for is what is answered");
        Check(c.link.dressed == 1 && c.link.whole && c.link.worn == std::vector<uint64_t>({22, 30, KeyOf(110, 7), KeyOf(130, kBase), KeyOf(160, 8)}), "clothes: everything in one change, and what is not known stays");
        c.Step(200);
        Check(c.link.dressed == 1 && c.Said("component 4: 2/1") && c.Said("without a place in FiveM: rings 4"), "clothes: nothing more when it is on, and the log says what there is");
        Check(c.Run("after", "local me = PlayerPedId() print('after', GetPedDrawableVariation(me, 4), GetPedTextureVariation(me, 4), GetPedDrawableVariation(me, 11), GetPedPropIndex(me, 0), GetPedDrawableVariation(me, 6))") && c.Said("after\t2\t1\t2\t1\t-1"), "clothes: another resource gets the same numbers");
        c.link.log.clear();
        Check(c.Run("off", "local me = PlayerPedId() SetPedComponentVariation(me, 4, 0, 0, 0) SetPedComponentVariation(me, 11, 0, 0, 0) SetPedComponentVariation(me, 6, 0, 0, 0) ClearAllPedProps(me) print('zero', GetPedDrawableVariation(me, 11), GetPedPropIndex(me, 0))"), "clothes: everything off");
        c.Step(200);
        Check(c.Said("zero\t0\t-1") && c.link.worn == std::vector<uint64_t>({22, 30, KeyOf(110, 7), KeyOf(130, kBase)}), "clothes: the torso, the legs and the feet keep what they had");
        Check(c.Run("bad", "local me = PlayerPedId() SetPedComponentVariation(me, 4, 99, 0, 0) SetPedComponentVariation(me, 2, 5, 1, 0) SetPedComponentVariation(me, 4, -1, 0, 0) SetPedComponentVariation(me, 77, 1, 0, 0)"), "clothes: numbers that there are not");
        c.Step(60);
        Check(c.Said("component 4 has no number 99 for this body: the last one is 2") && c.Said("component 2 has no clothes with a number") && c.link.worn.size() == 4 && c.Run("hair", "print('hair', GetPedDrawableVariation(PlayerPedId(), 2), GetPedTextureVariation(PlayerPedId(), 2))") && c.Said("hair\t5\t1"), "clothes: they change nothing, and the log says it");
        Check(c.Run("first", "SetPedDefaultComponentVariation(PlayerPedId()) SetPedPropIndex(PlayerPedId(), 1, 1, 0, true)"), "clothes: the first ones");
        c.Step(200);
        Check(c.link.worn == std::vector<uint64_t>({20, 21, 22, 30, KeyOf(180, kBase)}), "clothes: back to what the body had before the first number, and something more");
        Check(c.Run("glasses", "SetPedPropIndex(PlayerPedId(), 1, 0, 0, true)"), "clothes: no glasses");
        c.Step(200);
        Check(c.link.worn == std::vector<uint64_t>({20, 21, 22, 30}), "clothes: the number zero of the glasses is none, as in FiveM");
        // Somebody else, and the functions of this game.
        Check(c.Run("other", "local who = GetPlayerPed(GetPlayerFromServerId(4)) or 0 print('other', GetPedDrawableVariation(0, 4), GetPedPropIndex(0, 0), GetNumberOfPedDrawableVariations(0, 4), SetPedComponentVariation(0, 4, 1, 0, 0)) SetPedComponentVariation(0, 4, 1, 0, 0)") && c.Said("other\t0\t-1\t0") && c.Said("SetPedComponentVariation does nothing here: the clothes by number are only for the player of this computer"), "clothes: nobody else is dressed");
        const int before = c.link.dressed;
        Check(c.Run("own", "SetPedComponentVariation(PlayerPedId(), 1, 1, 0, 0) print('own', SetPlayerOutfit({ 21, 20 }))") && c.Said("own\ttrue"), "clothes: SetPlayerOutfit is the last one that says it");
        c.Step(200);
        Check(c.link.dressed == before + 1 && c.link.worn == std::vector<uint64_t>({21, 20}), "clothes: and what had been asked for by number is forgotten");
        Check(c.Run("none", "print('none', GetPedDrawableVariation(PlayerPedId(), 1))") && c.Said("none\t0"), "clothes: also in the answers");
        // Turned off and on by the server.
        c.Convar("scarlett_clothes", "off");
        Check(c.Run("closed", "print('closed', GetNumberOfPedDrawableVariations(PlayerPedId(), 4)) SetPedComponentVariation(PlayerPedId(), 1, 1, 0, 0)") && c.Said("closed\t0") && c.Said("this server has the clothes by number off"), "clothes: the server turns it off");
        c.Step(100);
        Check(c.link.dressed == before + 1, "clothes: and nothing is put on");
        c.Convar("scarlett_clothes", "short");
        Check(c.Run("short", "print('short', GetNumberOfPedDrawableVariations(PlayerPedId(), 4) > 10)") && c.Said("short\ttrue") && c.Said("the short list of the plugin"), "clothes: with the short list");
    }
    {
        Client c(L"clothes2");
        stock(c);
        c.Join();
        // A game that does not put one on.
        c.link.dresses = false;
        Check(c.Run("stuck", "SetPedComponentVariation(PlayerPedId(), 4, 1, 0, 0)"), "clothes: a game that does not want to");
        c.Step(1500);
        Check(c.link.dressed == 4 && c.Said("the game did not take it after 4 times: component 4 with 0x00000064"), "clothes: it is tried four times: " + std::to_string(c.link.dressed));
        Check(c.Run("again", "CreateThread(function() while true do SetPedComponentVariation(PlayerPedId(), 4, 1, 0, 0) Wait(0) end end)"), "clothes: a resource that asks for it in every frame");
        c.Step(600);
        Check(c.link.dressed == 4, "clothes: does not begin again at once");
        c.Stop("again");
        c.link.dresses = true;

        // What the owner says.
        Check(c.Run("numbers", R"LUA(
            print('set', ScarlettSetClothesNumbers({
                components = { [3] = { [1] = 400 }, [4] = { [1] = { [0] = 100, [3] = 100 }, [15] = false }, [11] = { 20 } },
                props = { [0] = { [5] = '0x00000096' } },
                female = { components = { [4] = { [1] = 100 } } },
                male = { components = { [4] = { [1] = { [0] = 21, [3] = { item = 110, variant = 7 } } } } },
            }))
            local me = PlayerPedId()
            print('mine', GetNumberOfPedDrawableVariations(me, 4), GetNumberOfPedTextureVariations(me, 4, 1), GetPedDrawableVariation(me, 4), GetPedDrawableVariation(me, 11), GetNumberOfPedPropDrawableVariations(me, 0))
        )LUA") && c.Said("set\t9") && c.Said("mine\t16\t4\t1\t1\t6"), "clothes: the numbers of the owner");
        Check(c.Run("uses", "local me = PlayerPedId() SetPedComponentVariation(me, 4, 1, 3, 0) SetPedComponentVariation(me, 3, 1, 0, 0) SetPedPropIndex(me, 0, 5, 0, true)"), "clothes: for every resource");
        c.Step(300);
        Check(c.link.worn == std::vector<uint64_t>({20, 22, 30, KeyOf(400, kBase), KeyOf(110, 7), KeyOf(150, kBase)}), "clothes: with the pieces that the owner said");
        for (const auto& wrong : std::vector<std::pair<const char*, const char*>>{
                 {"{ componets = {} }", "'componets' is not known"}, {"{ components = { [12] = {} } }", "components: '12' is not a number from 0 to 11"}, {"{ props = { [1] = { x = 5 } } }", "props[1]: 'x' is not a number from 0 to 9999"},
                 {"{ components = { [4] = { [2] = { [300] = 5 } } } }", "components[4][2]: '300' is not a number from 0 to 255"}, {"{ components = { [4] = { [2] = true } } }", "components[4][2] must be the hash of a piece"},
                 {"{ components = { [4] = { [2] = { item = 5, colour = 3 } } } }", "components[4][2] has 'colour'"}, {"5", "argument 1 must be a table"}, {"{ male = { components = { [4] = 7 } } }", "male.components[4] must be a table"}}) {
            c.link.log.clear();
            Check(c.Run("wrong", std::string("print('wrong', pcall(ScarlettSetClothesNumbers, ") + wrong.first + "))") && c.Said(std::string("wrong\tfalse")) && c.Said(wrong.second), std::string("clothes: a table that is wrong says where: ") + wrong.second);
        }
        Check(c.Run("still", "print('still', GetNumberOfPedDrawableVariations(PlayerPedId(), 4))") && c.Said("still\t16"), "clothes: and the one before stays");
        Check(c.Run("many", "local all = {} for i = 1, 9000 do all[i] = i end print('many', pcall(ScarlettSetClothesNumbers, { components = { [4] = all } }))") && c.Said("up to 8192 pieces"), "clothes: not without an end");
        Check(c.Run("list", R"LUA(
            local kinds = ScarlettGetClothes() local pants = ScarlettGetClothes('pants') local worn = ScarlettGetClothes('worn')
            print('kinds', #kinds, kinds[1].category, kinds[1].prop, kinds[1].count)
            print('pants', #pants, pants[2].hash, pants[2].drawable, pants[2].component, #pants[2].variants, pants[2].variants[2])
            print('worn', #worn, worn[1].hash, worn[1].category, worn[1].component, worn[1].drawable, worn[3].category, worn[3].hash)
            print('not', pcall(ScarlettGetClothes, 'capes'))
        )LUA") && c.Said("kinds\t8\thats\t0\t2") && c.Said("pants\t2\t110\t2\t4\t2\t7") && c.Said("worn\t6\t20\tshirts\t11\t1\tnil\t30") && c.Said("there are no clothes called 'capes' for this body: hats, jackets"), "clothes: what there is, for a resource of this game");
        c.Stop("numbers");
        c.Step(2);
        Check(c.Run("gone", "print('gone', GetNumberOfPedDrawableVariations(PlayerPedId(), 4), ScarlettSetClothesNumbers(nil))") && c.Said("gone\t3\t0"), "clothes: the numbers go with the resource that gave them");
    }
    {
        // The game has not loaded its clothes yet.
        Client c(L"clothes3");
        stock(c);
        const auto later = std::exchange(c.link.shop, std::nullopt);
        c.Join();
        Check(c.Run("early", "print('early', GetNumberOfPedDrawableVariations(PlayerPedId(), 4), ScarlettGetClothes()) SetPedComponentVariation(PlayerPedId(), 4, 1, 0, 0)") && c.Said("early\t0\tnil\tthe game has not loaded its clothes yet"), "clothes: before the game has them");
        c.Step(100);
        Check(c.link.dressed == 0, "clothes: it waits");
        c.link.shop = later;
        c.Step(10);
        Check(c.link.dressed == 1 && c.link.worn == std::vector<uint64_t>({20, 22, 30, KeyOf(100, kBase)}), "clothes: and is done when they are there");
    }
    // /lab clothes: what somebody who writes the table needs, and it can be read back as Lua.
    wchar_t folder[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BAZAAR", folder, MAX_PATH)) { std::printf("--   clothes: ScarlettServer is not beside this repository, the order of the lab is not checked\n"); return; }
    {
        Client c(L"clothes lab");
        stock(c);
        c.link.worn = {KeyOf(110, 7), 20, 400, 30, KeyOf(170, kBase), KeyOf(160, 8)};
        const auto had = std::exchange(c.link.shop, std::nullopt);
        c.Join();
        c.link.language = "en";
        std::vector<std::string> code;
        for (const wchar_t* n : {L"config.lua", L"tests.lua", L"texts.lua", L"functions.lua", L"phone.lua", L"functions_client.lua", L"client.lua"}) code.push_back(FileText(std::wstring(folder) + L"\\scarlett-lab\\" + n));
        c.Start("scarlett-lab", c.offer.Resource("scarlett-lab", code));
        Check(c.Until([&] { return c.Reported("scarlett-lab") == 0; }), "clothes: the lab " + c.Why("scarlett-lab"));
        const auto ask = [&](const char* which, const char* number) { c.link.log.clear(); c.Event("scarlett-lab:clothes", mp::Writer().Array(2).Text(which).Text(number).Take()); c.Step(100); };
        ask("", "");
        Check(c.Said("The game has not loaded its clothes yet"), "clothes: too early");
        c.link.shop = had;
        ask("", "");
        Check(c.Said("pants: components[4][2] = { item = 0x0000006E, variant = 0x00000007 }") && c.Said("shoes: components[6][1] = 0x000000AA") && c.Said("hats: props[0][1] = { item = 0x000000A0, variant = 0x00000008 }"), "clothes: what is worn, as it goes in the table");
        Check(c.Said("shirts: components[11][?] = 0x00000014") && c.Said("gloves: 0x00000190, without a place in FiveM") && c.Said("?: 0x0000001E, without a place in FiveM") && c.Said("pants (2)"), "clothes: also what has no number, and which others there are");
        ask("pants", "");
        Check(c.Said("components[4][1] = 0x00000064") && c.Said("components[4][2] = 0x0000006E"), "clothes: the pieces of a category");
        ask("pants", "1");
        Check(c.Said("components[4][1] = 0x00000064") && !c.Said("components[4][2]") && std::find(c.link.worn.begin(), c.link.worn.end(), KeyOf(100, kBase)) != c.link.worn.end(), "clothes: and one of them is put on");
        ask("hats", "77");
        Check(c.Said("There is no number 77"), "clothes: one that there is not");
        ask("rockets", "");
        Check(c.Said("There are no clothes called 'rockets'") && c.Said("pants (2)"), "clothes: a category that there is not");
        Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "clothes: no errors in the lab");
    }
}

/// Where the character is made (BaseResources/character). Nobody goes to the roof until the page is on the screen, and whoever is there can always leave.
static void CharacterPage() {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH)) { std::printf("--   character: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring at = std::wstring(base) + L"\\character\\";
    constexpr uint64_t kJason = 0xFBF1DAE41545B75Dull, kLucia = 0xCBBE9E407F67D2CCull;
    struct Game {
        Client c;
        float where[3] = {100, 50, 30}, heading = 90, camera[3]{};
        uint64_t model = kJason;
        bool frozen = false, dead = false, shows = false, safe = false, unseen = false, faded = false;
        int cams = 0, noon = -1;
        explicit Game(const wchar_t* name) : c(name) {
            c.link.language = "en";
            c.pages.loading = false;
            c.link.play = [this](const std::string& n, const Cells& in, uint64_t* ret) {
                ret[0] = 0;
                if (n == "DoesEntityExist" || n == "HasCollisionLoadedAroundEntity" || n == "IsModelInCdimage") ret[0] = 1;
                else if (n == "IsEntityDead") ret[0] = dead;
                else if (n == "IsScreenFadedIn") ret[0] = !faded;
                else if (n == "IsScreenFadedOut") ret[0] = faded;
                else if (n == "GetFrameTime") ret[0] = detail::FloatCell(0.016f);
                else if (n == "GetEntityModel") ret[0] = model;
                else if (n == "GetEntityHeading") ret[0] = detail::FloatCell(heading / 57.29578f);
                else if (n == "GetEntityCoords") { ret[0] = Two(where[0], where[1]); ret[1] = detail::FloatCell(where[2]); }
                else if (n == "SetEntityCoordsNoOffset") { where[0] = F(in.at[2]); where[1] = F(in.at[2] >> 32); where[2] = F(in.at[3]); }
                else if (n == "SetEntityHeading") heading = F(in.at[2]) * 57.29578f;
                else if (n == "FreezeEntityPosition") frozen = in.at[2] != 0;
                else if (n == "SetEntityInvincible") safe = in.at[2] != 0;
                else if (n == "SetPoliceIgnorePlayer") unseen = in.at[2] != 0;
                else if (n == "GetGroundZFor_3dCoord") { const float z = where[0] > 900 ? 69.0f : 29.0f; std::memcpy(reinterpret_cast<void*>(in.at[2]), &z, 4); ret[0] = 1; }
                else if (n == "CreateCam") ret[0] = uint64_t(6 + ++cams);
                else if (n == "DestroyCam") --cams;
                else if (n == "SetCamCoord") { camera[0] = F(in.at[1]); camera[1] = F(in.at[1] >> 32); camera[2] = F(in.at[2]); }
                else if (n == "RenderScriptCams") shows = in.at[0] != 0;
                else if (n == "SetClockTime") noon = int(in.at[0]);
                return true;
            };
            c.Join();
        }
        bool Start(const std::wstring& at) {
            const size_t before = c.sent.size();
            c.Start("character", c.offer.Resource("character", {FileText(at + L"texts.lua"), FileText(at + L"client.lua")}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
            return c.Until([&] { return c.sent.size() > before && c.Reported("character") >= 0; }) && c.Reported("character") == 0;
        }
        void Call(const std::string& name, const std::string& body = "{}") { c.pages.Call("character", name, body); c.Step(4); }
        void Make() {
            const auto place = [](mp::Writer& w, double x, double y, double z, double h) { w.Array(4).Number(x).Number(y).Number(z).Number(h); };
            mp::Writer w; w.Array(2); place(w, 1000, 2000, 70, 180); place(w, 500, 600, 30, 45);
            c.Event("character:make", w.Take());
        }
        std::string Told(const std::string& name) { const Message* m = c.Sent(MessageKind::ClientEvent, name); return m ? Hex(m->data) : std::string(); }
        std::string Now() const { char t[200]; std::snprintf(t, sizeof(t), " [%.1f %.1f %.2f h%.2f frozen %d shows %d cams %d safe %d unseen %d clock %d hold %d]", where[0], where[1], where[2], heading, frozen, shows, cams, safe, unseen, c.link.heldClock, c.pages.hold.Any()); return t; }
        bool Loose() const { return !frozen && !shows && cams == 0 && !safe && !unseen && c.link.heldClock != 1 && !c.pages.hold.Any(); }
        bool Near(float x, float y) const { return std::fabs(where[0] - x) < 1 && std::fabs(where[1] - y) < 1; }
        bool Clean() { return std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }); }
        void Seconds(int n) { c.Step(n * 63); }
    };
    {
        Game g(L"character");
        Client& c = g.c;
        Check(g.Start(at) && g.Told("character:hello").empty(), std::string("character: it starts, and waits for its page") + g.Now());
        g.Call("ready");
        Check(!g.Told("character:hello").empty(), std::string("character: with the page, it asks the server") + g.Now());
        g.faded = true;
        g.Make();
        g.Seconds(3);
        Check(!c.pages.Saw("\"type\":\"open\"") && g.Near(100, 50), std::string("character: nothing while there is no world on the screen") + g.Now());
        g.faded = false;
        g.Seconds(3);
        Check(c.pages.Count("\"type\":\"open\"") >= 2 && g.Near(100, 50) && !g.frozen && !c.pages.hold.Any() && g.Told("character:in").empty(), "character: until the page says that it is seen, the player goes nowhere, and it is asked again: " + std::to_string(c.pages.Count("\"type\":\"open\"")) + g.Now());
        g.Call("seen");
        g.Seconds(3);
        Check(g.Near(1000, 2000) && g.frozen && g.safe && g.unseen && g.noon == 13 && g.shows && g.cams == 1 && !g.Told("character:in").empty() && c.pages.hold.keyboard && c.pages.hold.pointer && c.pages.Saw("\"type\":\"start\""), std::string("character: then yes, with the camera, the keys and the pointer") + g.Now());
        Check(std::fabs(g.where[2] - 70.05f) < 0.02f && std::fabs(g.heading - 180) < 0.1f && g.camera[1] < 1998, "character: on the ground, and seen from the front: " + std::to_string(g.where[2]) + " " + std::to_string(g.camera[1]) + g.Now());
        g.Call("look", R"({"turn":30,"shot":"face","zoom":9})");
        g.Seconds(2);
        Check(std::fabs(std::remainder(g.heading - 210, 360.0f)) < 0.1f && g.camera[1] > 1998 && g.camera[1] < 1999, "character: it turns, and the camera comes closer, up to where it can: " + std::to_string(g.camera[1]) + g.Now());

        c.link.dresses = true;
        c.link.kinds = {{0xC1676513u, 1}, {2u, 1}, {3u, 2}};
        c.link.worn = {2, 3};
        c.pages.log.clear();
        g.Call("wear", R"({"piece":3244778771})");
        g.Seconds(1);
        Check(c.pages.Saw("\"ok\":true") && c.pages.Saw("3244778771") && c.link.worn == std::vector<uint64_t>{3, 0xC1676513u}, std::string("character: a piece is put on, and the page hears what there is now") + g.Now());
        c.pages.log.clear();
        g.Call("wear", R"({"piece":3,"off":true})");
        g.Seconds(1);
        Check(c.pages.Saw("\"ok\":true") && c.link.worn == std::vector<uint64_t>{0xC1676513u}, std::string("character: and taken off") + g.Now());
        c.pages.log.clear();
        g.Call("body", R"({"model":"lucia"})");
        const bool asked = c.link.wantModel == kLucia;
        g.Call("wear", R"({"piece":2})");  // in the middle of it
        g.Seconds(1);
        const bool waits = c.link.worn == std::vector<uint64_t>{0xC1676513u};
        g.model = kLucia; c.link.model = 2;
        g.Seconds(2);
        Check(asked && waits && c.pages.Saw("\"body\":\"lucia\"") && c.link.worn == std::vector<uint64_t>{2}, std::string("character: another body, and one thing after another") + g.Now());
        g.Call("cancel");
        Check(g.frozen && g.Near(1000, 2000), std::string("character: the first time there is no going back") + g.Now());
        g.Call("done", R"({"pieces":[2]})");
        g.Seconds(4);
        Check(g.Told("character:done") == "93a56c75636961c09102" && g.Near(500, 600) && g.Loose() && c.pages.Saw("\"type\":\"close\"") && g.Told("character:out").empty(), "character: it is kept, and the player is in the world: " + g.Told("character:done") + g.Now());
        Check(g.Clean(), std::string("character: no errors") + g.Now());
    }
    {
        Game g(L"character2");
        Client& c = g.c;
        g.Start(at);
        g.Call("ready");
        g.Make();
        g.Seconds(17);
        Check(g.Near(100, 50) && g.Loose() && !g.Told("character:out").empty() && c.Said("did not open"), std::string("character: a page that is never seen moves nobody, and it is said") + g.Now());
        const auto inside = [&](const char* what) {
            c.sent.clear();
            g.Make(); g.Seconds(1); g.Call("seen"); g.Seconds(3);
            Check(g.Near(1000, 2000) && g.frozen, std::string("character: inside, ") + what);
        };
        inside("and the page dies");
        g.Seconds(20);
        g.Call("alive");
        g.Seconds(20);
        const bool still = g.frozen;
        g.Seconds(16);
        Check(still && g.Near(100, 50) && g.Loose() && !g.Told("character:out").empty(), std::string("character: half a minute without the page, and they go back") + g.Now());
        inside("and the player takes the control back");
        c.pages.forGame = true;
        for (int i = 0; i < 300; ++i) { c.pages.released = true; c.Step(); }
        g.Seconds(3);
        Check(g.Near(100, 50) && g.Loose(), std::string("character: and they go back") + g.Now());
        inside("and the character dies");
        g.dead = true;
        g.Seconds(4);
        g.dead = false;
        Check(g.Loose(), std::string("character: and nothing is left") + g.Now());
        g.where[0] = 100; g.where[1] = 50;
        inside("and the resource stops");
        c.Stop("character");
        const bool stopped = c.Until([&] { return !c.world.IsRunning("character"); });
        g.Seconds(2);
        Check(stopped && g.Near(100, 50) && g.Loose(), std::string("character: and they go back") + g.Now());
        Check(g.Clean(), std::string("character: no errors in the other ways out") + g.Now());
    }
    {
        Game g(L"character3");
        Client& c = g.c;
        g.Start(at);
        g.Call("ready");
        c.link.dresses = true;
        c.link.kinds = {{1u, 1}, {2u, 1}};
        c.link.worn = {1};
        Check(c.Run("t", "ExecuteCommand('character')"), std::string("character: /character") + g.Now());
        g.Seconds(1); g.Call("seen"); g.Seconds(1);
        Check(g.Near(100, 50) && g.frozen && g.shows && !g.safe && g.noon < 0 && g.Told("character:in").empty(), std::string("character: later it is done where the player is") + g.Now());
        g.Call("wear", R"({"piece":2})");
        g.Seconds(1);
        const bool other = c.link.worn == std::vector<uint64_t>{2};
        g.Call("cancel");
        g.Seconds(2);
        Check(other && c.link.worn == std::vector<uint64_t>{1} && g.Loose() && g.Told("character:done").empty(), std::string("character: and left as it was") + g.Now());
        c.Convar("scarlett_character_edit", "off");
        Check(c.Run("t2", "ExecuteCommand('character')") && c.Until([&] { return c.Said("is not changed like this"); }) && !g.frozen, std::string("character: unless the server does not want it") + g.Now());
        Check(g.Clean(), std::string("character: no errors later") + g.Now());
    }
}

/// The police of the game arrested this player in a server with the one of scarlett-roleplay: they come out in the street of a police station, loose, and for a while
/// the agents do not look at them. Before, they stayed where they were, running on the spot, and were arrested again and again.
static void Arrested() {
    wchar_t base[MAX_PATH]{}, bazaar[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH) || !GetEnvironmentVariableW(L"SCARLETT_BAZAAR", bazaar, MAX_PATH)) { std::printf("--   arrested: ScarlettServer is not beside this repository, not checked\n"); return; }
    const std::wstring lib = std::wstring(base) + L"\\scarlett\\lib.lua", roleplay = std::wstring(bazaar) + L"\\scarlett-roleplay\\";
    struct Game {
        Client c;
        float where[3] = {100, 50, 30};
        bool frozen = false, bound = true, unseen = false, street = true;
        int cleared = 0, reset = 0;
        explicit Game(const wchar_t* name) : c(name) {
            c.link.language = "en";
            c.pages.loading = false;
            c.link.play = [this](const std::string& n, const Cells& in, uint64_t* ret) {
                ret[0] = 0;
                if (n == "DoesEntityExist" || n == "HasCollisionLoadedAroundEntity" || n == "IsScreenFadedIn") ret[0] = 1;
                else if (n == "GetEntityHealth" || n == "GetEntityMaxHealth") ret[0] = 200;
                else if (n == "GetEntityCoords") { ret[0] = Two(where[0], where[1]); ret[1] = detail::FloatCell(where[2]); }
                else if (n == "SetEntityCoordsNoOffset") { where[0] = F(in.at[2]); where[1] = F(in.at[2] >> 32); where[2] = F(in.at[3]); }
                else if (n == "FreezeEntityPosition") frozen = in.at[2] != 0;
                else if (n == "SetPoliceIgnorePlayer") unseen = in.at[2] != 0;
                else if (n == "ResetPlayerArrestState") ++reset;
                else if (n == "ClearPedTasksImmediately") ++cleared;
                else if (n == "UncuffPed") bound = false;
                else if (n == "GetGroundZFor_3dCoord") { const float z = 12; std::memcpy(reinterpret_cast<void*>(in.at[2]), &z, 4); ret[0] = 1; }
                else if (n == "GetPointOnRoadSide" && street) { const float at[3] = {705, -290, 12}; std::memcpy(reinterpret_cast<void*>(in.at[3]), at, sizeof(at)); ret[0] = 1; }
                return true;
            };
            c.Join();
        }
        bool Near(float x, float y) const { return std::fabs(where[0] - x) < 12 && std::fabs(where[1] - y) < 12; }
        void Arrest(double seconds) { c.sent.clear(); c.Event("scarlett-roleplay:arrested", mp::Writer().Array(2).Array(2).Number(700).Number(-300).Number(seconds).Take()); }
    };
    for (const bool street : {true, false}) {
        Game g(street ? L"arrested" : L"arrested2");
        Client& c = g.c;
        g.street = street;
        const size_t before = c.sent.size();
        c.Start("scarlett-roleplay", c.offer.Resource("scarlett-roleplay", {FileText(lib), FileText(roleplay + L"config.lua"), FileText(roleplay + L"client.lua")}));
        Check(c.Until([&] { return c.sent.size() > before && c.Reported("scarlett-roleplay") >= 0; }) && c.Reported("scarlett-roleplay") == 0, "arrested: it starts");
        g.Arrest(4);
        const bool away = c.Until([&] { return c.Sent(MessageKind::ClientEvent, "scarlett-roleplay:out") != nullptr; });
        g.Arrest(4);  // the game says it again
        c.Step(63);
        Check(away && (street ? g.Near(700, -300) : g.Near(100, 50)) && !g.frozen && !g.bound && c.link.wantStars == 0 && g.cleared > 0 && g.reset > 0 && g.unseen, "arrested: out of there, in the street, with the hands free and without anybody after them [" + std::to_string(g.where[0]) + " " + std::to_string(g.where[1]) + " frozen " + std::to_string(g.frozen) + " bound " + std::to_string(g.bound) + " unseen " + std::to_string(g.unseen) + " stars " + std::to_string(c.link.wantStars) + " cleared " + std::to_string(g.cleared) + " reset " + std::to_string(g.reset) + "]");
        c.Step(5 * 63);
        Check(!g.unseen, "arrested: and after a while, the police looks at them again");
        g.Arrest(30);
        c.Step(20);
        c.Stop("scarlett-roleplay");
        const bool stopped = c.Until([&] { return !c.world.IsRunning("scarlett-roleplay"); });
        c.Step(3 * 63);
        Check(stopped && !g.unseen && !g.frozen, "arrested: also when the resource stops in the middle");
        Check(std::none_of(c.link.log.begin(), c.link.log.end(), [](const std::string& l) { return l[0] == '2'; }), "arrested: no errors");
    }
}

/// The key of the menu of the plugin opens the page of the character, unless a resource has that key.
static void KeyOfLooks() {
    wchar_t base[MAX_PATH]{};
    if (!GetEnvironmentVariableW(L"SCARLETT_BASE", base, MAX_PATH)) { std::printf("--   looks: ScarlettServer is not beside this repository, not checked\n"); return; }
    Client c(L"looks");
    c.link.language = "en";
    c.Join();
    c.link.looksKey = 0x72;
    c.Step(3);
    Check(!c.link.looksByPage && c.link.looksKey == 0, "looks: without the page, the plugin has its menu, and the key of before is forgotten");
    c.Start("other", c.offer.Resource("other", {"RegisterCommand('character', function() print('not this one') end)"}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
    Check(c.Until([&] { return c.Reported("other") == 0; }) && !c.link.looksByPage, "looks: another resource with the same order is not it");
    c.Stop("other");
    c.Until([&] { return !c.world.IsRunning("other"); });
    c.Start("character", c.offer.Resource("character", {"RegisterCommand('character', function() print('asked') end)"}, "file " + c.offer.Put(B("<p>")) + " 3 html/index.html\nmeta ui_page html/index.html\n"));
    Check(c.Until([&] { return c.Reported("character") == 0 && c.link.looksByPage; }), "looks: with the page, the one of the plugin goes away");
    c.link.looksKey = 0x72;
    Check(c.Until([&] { return c.Said("asked"); }), "looks: and its key opens the page");
    c.link.log.clear();
    Check(c.Run("gestures", "RegisterCommand('gesture', function() end) RegisterKeyMapping('gesture', 'Gestures', 'keyboard', 'F3')"), "looks: a resource with the same key");
    c.link.looksKey = 0x72;
    c.Step(6);
    const bool theirs = !c.Said("asked");
    c.link.looksKey = -1;  // the pad has no such doubt
    Check(theirs && c.Until([&] { return c.Said("asked"); }), "looks: has it for itself");
    c.pages.drawn = false;
    c.Step(3);
    Check(!c.link.looksByPage, "looks: where the pages are not seen, the one of the plugin comes back");
    c.pages.drawn = true;
    c.Step(3);
    const bool again = c.link.looksByPage;
    c.Stop("character");
    Check(again && c.Until([&] { return !c.link.looksByPage; }), "looks: and when the resource stops");
}

int main(int count, char** given) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);  // what it had said when it was stopped is known
    const std::set<std::string> only(given + (count > 0 ? 1 : 0), given + count);
    struct Part { const char* name; void (*check)(); bool engine; };
    const Part parts[] = {{"packages", Packages, true}, {"talk", Talk, true}, {"limits", Limits, true}, {"natives", Natives, true}, {"dialects", Dialects, true}, {"hud", Hud, true}, {"base", Base, true}, {"core", Core, true}, {"money", MoneyAndList, true}, {"target", Targets, true}, {"workshop", Workshop, true}, {"places", Places, true}, {"demo", Demo, true},
        {"bones", Bones, true}, {"tasks", CharacterTasks, true}, {"traffic", StoppedCars, true}, {"seats", CitySeats, true}, {"bazaar", Bazaar, true}, {"radio", RadioOfTheServer, true}, {"applications", Applications, true}, {"races", Races, true}, {"zones", Zones, true}, {"lab", Lab, true}, {"clothes", ClothesByNumber, true}, {"labfunctions", LabFunctions, true}, {"gamephone", GamePhone, true}, {"chatpage", ChatPage, true}, {"chat", ChatOfTheServer, true}, {"pages", Pages, true}, {"keys", Keys, true}, {"javascript", JavaScript, true}, {"templates", Templates, true}, {"compat", Compat, true}, {"fivem", FiveM, true}, {"weather", Weather, true}, {"cars", Cars, true}, {"police", Police, true}, {"shops", Shops, true}, {"doors", Doors, true}, {"population", Populations, true}, {"streets", StreetsForScripts, true}, {"placed", PlacedThings, true}, {"sight", Sight, true}, {"sky", Sky, true}, {"character", CharacterPage, true}, {"looks", KeyOfLooks, true}, {"arrested", Arrested, true}, {"carried", CarriedBodies, true}, {"map", Map, true}, {"ground", Ground, true}, {"gestures", Gestures, true}, {"lists", Lists, true}, {"city", City, true}, {"sounds", Sounds, true}, {"motions", Motions, true}, {"drawings", Drawings, true}, {"plates", Plates, true}, {"postals", PostalCodes, true}, {"ownmodels", OwnModels, true}, {"photos", Photos, true}, {"inhand", PhonesInHand, true}, {"boards", Boards, true}, {"builder", Builder, true}, {"things", Things, true},
        {"models", ModelNames, false}, {"making", Making, false}, {"painting", Painting, false}, {"discord", DiscordCheck, false}};
    for (const std::string& name : only) Check(std::any_of(std::begin(parts), std::end(parts), [&](const Part& p) { return name == p.name; }), "there is a part called " + name);
    wchar_t exe[MAX_PATH]{}, temp[MAX_PATH]{};
    GetTempPathW(MAX_PATH, temp);
    g_folder = std::wstring(temp) + L"scarlett_scripts_" + std::to_wstring(GetCurrentProcessId()) + L"_" + std::to_wstring(GetTickCount64());  // Windows gives the same process number again
    CreateDirectoryW(g_folder.c_str(), nullptr);
    GetEnvironmentVariableW(L"SCARLETT_PLUGINS", exe, MAX_PATH);
    std::string why;
    Check(g_engine.Load(exe, why), "engine: version 2 " + why);
    Wire();
    for (const Part& p : parts)
        if ((only.empty() || only.count(p.name) != 0) && (g_engine.Ready() || !p.engine)) p.check();
    std::error_code left;
    if (!g_failed) std::filesystem::remove_all(g_folder, left);  // what a player would keep. If something failed, it is there to be looked at
    std::printf("%s (%d failed)\n", g_failed ? "FAILED" : "ALL OK", g_failed);
    return g_failed ? 1 : 0;
}
