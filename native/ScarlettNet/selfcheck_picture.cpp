// SPDX-License-Identifier: Apache-2.0
// The drawings of the resources: what is a drawing and what is not, files made to do harm, and who has a place in the phone and on the map. No game.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "PictureFile.h"
#include "PictureShelf.h"

#include <cstdio>
#include <random>
#include <string>
#include <vector>

using namespace scarlett::picture;
using Bytes = std::vector<uint8_t>;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

// Made by another program, with all the ways of writing a row and the three ways of packing. The number is that of their points.
static const char kRgba[] =
    "89504e470d0a1a0a0000000d49484452000000280000001808060000008884bfc00000000374455874610062dc49a23b0000020e4944415478dad5d741689b651c06f0274dd2356d9ab669daa65b9bcdad6aad7d21ec104103ce"
    "22a36e507a88a2ef410b96d241d8211ecc61966e94bd507ac8c405c11e4ad920ec500fbe072d3a8a83b2430e9a530fa34c081e7ab1070fe2c1bf4f9a17455c6cbe7682e6e3470edf9ff0f1bcdf93f7fb007e5a294c518a538246"
    "688c9294a2344dd0244d518634cdd01c652947795aa0255aa602156995d6a9441b646993b6689bca54a11ddaa52aed910fa1da05fafeb35a6a1788908f5ac84f010a12730d9da036e250a89d3a8859873a29425dd44d3dc4fc43"
    "bd14a33eeaa701e29a8406e9249da2211a26ae53e8349da167e82c9d23ae5de8597a8e9e87bfb6aefe600bf99d8013745a9d134e9b1372da8516fdc10e27ec743a919aebfe6017eaba9d1e27eaf43a31a7ef40e02041460986c9"
    "4ba58017e261cee7f1b71dc57b50051156ed88aa2ec4550c0935881195c0983a87a41a454a29a4d5794ca89730a9d29852af49465d14ad2ecb8c9a9639f5a66495969c7a4ff26a5616d41559525765597d20059597a2fa4856d5"
    "0d5957464a6a051bea16ac2a62537d862db5866d751765750f15f5397694c5aefa0a55751f7bea01a34bd54ae2f990561cf9f079993e4a49e49825116f2579015e0bc1ef0e27ec743a11e7d042b038bdd7ff2cc46da7e80c38f1"
    "462509babf6f2688b65ac4ffa233879ce776d0aadb11d631447502713d8a843e8f119dc698be88a49e46ae2b5b5d0000020e494441544a6ba4f52c26f45599d47999d23724a35744eba2cce83599d3f724abade4f47dc9eb87b2"
    "a02bb2a41fc9b2fe510a7a5f8afa5759d50159d71129e9b86ce8b362f53836750a5bfa02b6f52594750615fd2e76f43c76750e557d0d7bfa26a37bbf965547b3c4c3ec617ccdccfd0f769257d1a810784221169b2bc4ad437708"
    "7fb09f25e9ff4b21ea069d93073c94840932f2fa730f1344a481d83f9c3b0ac34b315d089b04a246216ed24898cb18311a63e60a92268f9431489b2226cc5d993456a6cc03c9988a68f383cc987d9933225913919c1996bc1997"
    "05f38a2c994bb26cde91829997a2f95056cd4d5937b7a564eec886f942acf9169be67b6c99c7d8363fa16c7e43c57462c70c61d7bc88aa79197be60d4657a865d5dd2cf1307b185f33735e4be27b4a25f1355f92b7d0a8108d76"
    "08dedcdd8b5e1e99ea65f8a310be7a193efd5b21fcc153ce90337cdc9230312e03d0e35e187a9b34ec61962f07ad3686b01d45d4a611b7d348d8598cd83cc6ec0a92760d296b91b60f31611f61d2ee63ca0690b171683b2e33f6"
    "82ccd98c64edbce4ec35c9db822cd83bb264bf94655b96827d2c45fbb3acda36acdb21946c121bf67558fb36366d165b7611dbf613946d0915fb3576ec77d8b55554ed2fd8b36146f74d2dabbee39026667c47fdfda7b193f086"
    "efa128f5528cfaa89f0628ee3bde4e9285c747a68fbd14a2e10ef1a442d4259cd3077e07b03c7b7624708a790000000049454e44ae426082";
constexpr uint64_t kRgbaId = 0x000553594B0C8344ull;
static const char kPalette[] =
    "89504e470d0a1a0a0000000d494844520000001300000009040300000022330a020000000f504c544500ff0032cd0a649b2896695ac837a0587c928d0000000274524e5300809b2b4e180000000374455874610062dc49a23b00"
    "00001c49444154780163606014545236767160106014641400a23d8c02fc4c8240c0b381deefdc0000001d49444154074808302b710aee792828c829c8cf22f8670f540d0309da009dcc0e3c37704f730000000049454e44ae42"
    "6082";
constexpr uint64_t kPaletteId = 0xD0964A5BA15DA1D1ull;
static const char kGrey[] =
    "89504e470d0a1a0a0000000d494844520000000a0000000a1000000000f8c94c220000000274524e5307083709d3cd0000000374455874610062dc49a23b0000006e49444154780101d2002dff00000000000000000000000000"
    "000000000000000001000000c801c801c801c800c801c801c801c801c802000001c802900258032004e805b0057806400708030000021002740358033c0320048404e8044c05b004000001c802e80258032003e803b003200420"
    "63b22c850000006f49444154032000000003e807d00bb80fa0138817701b581f40232801000004b005b005b004b005b005b004b005b005b002000001c801900258032004e804b0067806400708030000040404e8044c06300514"
    "06f8065c0740072404000001c802d00398032004e805b006b806400708b61c2bee6ade590e0000000049454e44ae426082";
constexpr uint64_t kGreyId = 0x8A27E4FA99B76CBAull;

static Bytes Hex(const char* s) {
    Bytes b;
    const auto v = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    for (; *s; s += 2) b.push_back(uint8_t(v(s[0]) << 4 | v(s[1])));
    return b;
}
static std::string Why(const Bytes& b) { Image p; const char* w = Read(b.data(), b.size(), p); return w ? w : ""; }
static void Big(Bytes& b, uint32_t v) { for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (8 * i))); }
static void Chunk(Bytes& b, const char* name, const Bytes& body) {
    Big(b, uint32_t(body.size()));
    const size_t from = b.size();
    for (int i = 0; i < 4; ++i) b.push_back(uint8_t(name[i]));
    b.insert(b.end(), body.begin(), body.end());
    Big(b, detail::Crc(b.data() + from, b.size() - from));
}
/// The numbers of the first piece are what it says, true or not.
static Bytes Png(uint32_t w, uint32_t h, int depth, int kind, const Bytes& packed, int turns = 0, const char* more = nullptr) {
    Bytes b{0x89, 'P', 'N', 'G', 13, 10, 26, 10}, head;
    Big(head, w); Big(head, h);
    for (int v : {depth, kind, 0, 0, turns}) head.push_back(uint8_t(v));
    Chunk(b, "IHDR", head);
    if (more) Chunk(b, more, {1, 2, 3});
    Chunk(b, "IDAT", packed);
    Chunk(b, "IEND", {});
    return b;
}
/// The checks of each piece made right again, so that what is inside is what is tried.
static void Mend(Bytes& b) {
    for (size_t at = 8; at + 12 <= b.size();) {
        const uint32_t n = detail::Big(b.data() + at);
        if (n > b.size() - at - 12) return;
        const uint32_t c = detail::Crc(b.data() + at + 4, size_t(n) + 4);
        for (int i = 0; i < 4; ++i) b[at + 8 + n + size_t(i)] = uint8_t(c >> (24 - 8 * i));
        at += size_t(n) + 12;
    }
}

static void Files() {
    Image p;
    Bytes b = Hex(kRgba);
    Check(Read(b.data(), b.size(), p) == nullptr && p.width == 40 && p.height == 24 && p.id == kRgbaId, "a drawing of four parts, with its own words");
    b = Hex(kPalette);
    Check(Read(b.data(), b.size(), p) == nullptr && p.width == 19 && p.height == 9 && p.id == kPaletteId, "one of few colours, two points in each byte, with the usual words");
    b = Hex(kGrey);
    Check(Read(b.data(), b.size(), p) == nullptr && p.width == 10 && p.id == kGreyId, "a grey one of sixteen bits without packing, with one grey that is clear");

    Check(Why({}) == "it is not a PNG" && Why({'G', 'I', 'F', '8', '9', 'a', 0, 0, 0}) == "it is not a PNG", "what is not a PNG");
    Check(Why(Bytes(kMostBytes + 1)) == "it is bigger than 512 KB", "a file that is too big is not even looked at");
    b = Hex(kRgba);
    b.resize(b.size() / 2);
    Check(Why(b) == "it is cut short", "half a file");
    b = Hex(kRgba);
    b[b.size() / 2] ^= 4;
    Check(Why(b) == "it is broken", "a byte that changed");
    Check(Why(Png(100000, 100000, 8, 6, {0x78, 0x9C, 3, 0, 0, 0, 0, 1})) == "each side goes from 8 to 512 points", "measures that would fill the memory");
    Check(Why(Png(4, 64, 8, 6, {})) == "each side goes from 8 to 512 points", "and one that is too small");
    Check(Why(Png(64, 64, 8, 6, {}, 1)).find("interlaced") != std::string::npos, "one that comes in turns says what to do");
    Check(Why(Png(64, 64, 3, 6, {})) == "it is not a PNG" && Why(Png(64, 64, 8, 5, {})) == "it is not a PNG", "a kind that does not exist");
    Check(Why(Png(64, 64, 8, 3, {0x78, 0x9C, 3, 0, 0, 0, 0, 1})) == "its colours are broken", "few colours, without saying which");
    Check(Why(Png(64, 64, 8, 6, {}, 0, "ABCD")) == "it needs something that is not known here" && Why(Png(64, 64, 8, 6, {}, 0, "abCD")) == "it is broken", "a piece that is not known, needed and not needed");
    // 64 KB of zeros again and again in a few bytes: it says 8x8 and has much more inside.
    Bytes bomb{0x78, 0x9C, 0xEC, 0xC1, 1, 1, 0, 0, 0, 0x80, 0x90, 0xFE, 0xAF, 0xEE, 8, 0x0A};
    bomb.resize(4096, 0);
    Check(Why(Png(8, 8, 8, 6, bomb)) == "it is broken", "more inside than its measures say");
}

static void Harm() {
    std::mt19937 dice(20270101);
    const Bytes all[] = {Hex(kRgba), Hex(kPalette), Hex(kGrey)};
    int good = 0, bad = 0;
    for (int i = 0; i < 60000; ++i) {
        Bytes b = all[i % 3];
        for (int k = 1 + int(dice() % 6); k > 0; --k) {
            const size_t at = 8 + dice() % (b.size() - 8);
            switch (dice() % 4) {
                case 0: b[at] = uint8_t(dice()); break;
                case 1: b[at] ^= uint8_t(1 << dice() % 8); break;
                case 2: if (b.size() > 60) b.erase(b.begin() + ptrdiff_t(at)); break;
                default: b.insert(b.begin() + ptrdiff_t(at), uint8_t(dice()));
            }
        }
        if (i % 4 != 0) Mend(b);
        // In memory of its exact size, with a page that cannot be touched behind it.
        static uint8_t* const room = [] { uint8_t* p = static_cast<uint8_t*>(VirtualAlloc(nullptr, 65536 * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE)); DWORD was = 0; VirtualProtect(p + 65536, 65536, PAGE_NOACCESS, &was); return p; }();
        uint8_t* const at = room + 65536 - b.size();
        std::memcpy(at, b.data(), b.size());
        Image p;
        if (Read(at, b.size(), p) == nullptr) { ++good; if (p.rgba.size() != size_t(p.width) * p.height * 4 || p.width > kMostSide || p.height > kMostSide) ++g_failed; } else { ++bad; if (!p.rgba.empty()) ++g_failed; }
    }
    Check(bad > 40000, "60000 broken files, none of them does any harm (" + std::to_string(good) + " were still a drawing)");
}

/// As whoever wrote how these textures are says that they are read.
static std::vector<int> Open(const Bytes& packed, std::vector<int>* colour = nullptr) {
    static const int steps[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
    std::vector<int> out(64 * 64);
    if (colour) colour->assign(64 * 64, 0);
    for (size_t k = 0; k < packed.size() / 16; ++k) {
        int bit = 0;
        const auto take = [&](int n) { int v = 0; for (int i = 0; i < n; ++i, ++bit) v |= (packed[k * 16 + size_t(bit) / 8] >> bit % 8 & 1) << i; return v; };
        if (take(7) != 64) return {};
        int e[8];
        for (int& v : e) v = take(7);
        const int p0 = take(1), p1 = take(1);
        for (int i = 0; i < 16; ++i) {
            const int w = steps[take(i == 0 ? 3 : 4)];
            const size_t at = (k / 16 * 4 + size_t(i) / 4) * 64 + k % 16 * 4 + size_t(i) % 4;
            out[at] = ((64 - w) * (e[6] << 1 | p0) + w * (e[7] << 1 | p1) + 32) >> 6;
            if (colour) (*colour)[at] = ((64 - w) * (e[2] << 1 | p0) + w * (e[3] << 1 | p1) + 32) >> 6;
        }
    }
    return out;
}

/// @param to a file for what another program should see in it too
static void OnTheMap(const char* to) {
    Image p;
    p.width = 128; p.height = 64;
    p.rgba.assign(128 * 64 * 4, 0);
    for (size_t y = 0; y < 64; ++y) for (size_t x = 0; x < 128; ++x) p.rgba[(y * 128 + x) * 4 + 3] = x < 64 ? 255 : uint8_t(y * 4);
    const std::vector<uint8_t> s = Shape(p);
    Check(s.size() == 4096 && s[20 * 64 + 10] == 255 && s[10 * 64 + 10] == 0 && s[50 * 64 + 10] == 0 && std::abs(int(s[31 * 64 + 50]) - 122) < 4, "a wide one is in the middle, with all of it");
    const Bytes packed = Pack(s);
    std::vector<int> colour;
    const std::vector<int> back = Open(packed, &colour);
    int off = 0, dark = 255;
    for (size_t i = 0; i < back.size(); ++i) { off = (std::max)(off, std::abs(back[i] - s[i])); dark = (std::min)(dark, colour[i]); }
    Check(packed.size() == 4096 && back.size() == 4096 && off <= 2 && dark >= 254, "in the kind of texture of the map, white and the same (" + std::to_string(off) + ")");
    std::mt19937 dice(7);
    std::vector<uint8_t> noise(4096);
    for (uint8_t& v : noise) v = uint8_t(dice());
    const std::vector<int> again = Open(Pack(noise));
    off = 0;
    for (size_t i = 0; i < again.size(); ++i) off = (std::max)(off, std::abs(again[i] - noise[i]));
    Check(again.size() == 4096 && off <= 10, "even one without any order (" + std::to_string(off) + ")");
    p.width = p.height = 16;
    p.rgba.assign(16 * 16 * 4, 255);
    Check(Full(Shape(p)) && !Full(s), "one without anything clear is known");
    if (to) { FILE* f = nullptr; if (fopen_s(&f, to, "wb") == 0) { fwrite(packed.data(), 1, packed.size(), f); fwrite(s.data(), 1, s.size(), f); fclose(f); } }
}

struct Fake : Store {
    std::vector<std::string> did;
    std::string why;
    bool gone = false;
    std::string PutInPhone(const Image& p, uint64_t& name) override { if (why.empty()) { name = p.id + 1; did.push_back("phone"); } return why; }
    std::string PutOnMap(size_t place, const Image&, uint32_t& name) override { if (why.empty()) { name = uint32_t(100 + place); did.push_back("map" + std::to_string(place)); } return why; }
    bool StillOnMap(size_t) override { return !std::exchange(gone, false); }
    void BackOnMap(size_t place) override { did.push_back("back" + std::to_string(place)); }
    std::string Did() { std::string s; for (const auto& d : did) s += d + " "; did.clear(); return s; }
};
static std::shared_ptr<const Image> One(uint64_t id) { auto p = std::make_shared<Image>(); p->width = p->height = 8; p->rgba.resize(256); p->id = id; return p; }

static void Places() {
    Shelf s;
    Fake f;
    std::string why;
    const uint64_t a = s.Want(One(5), Use::Phone, why), b = s.Want(One(5), Use::Map, why), same = s.Want(One(5), Use::Phone, why);
    Check(a != 0 && b != 0 && a != b && a == same && s.Name(a) == 0, "the same drawing twice is one, and the phone and the map are not the same");
    f.why = Shelf::kWait;
    s.Step(f, 0, false);
    f.why.clear();
    s.Step(f, 100, false);
    Check(f.Did().empty(), "too soon: it waits");
    s.Step(f, 600, false);
    const std::string first = f.Did();
    s.Step(f, 616, false);
    const std::string second = f.Did();
    Check(first.size() > 3 && second.size() > 3 && first != second && s.Name(a) == 6 && s.Name(b) == 100 && s.Changes() == 2, "one in each frame, each with its name");
    f.gone = true;
    s.Step(f, 2000, false);
    Check(f.Did() == "map0 ", "the game read its icons again: ours goes back");
    s.LetGo(a); s.LetGo(same); s.LetGo(b);
    s.Step(f, 2016, false);
    Check(f.Did() == "back0 " && s.Name(b) == 0 && s.Name(a) == 6, "nobody wants it: the one of the map goes back, and the one of the phone stays until the game closes");
    Check(s.Want(One(5), Use::Phone, why) == a && s.Name(a) == 6, "and is there at once the next time");

    std::vector<uint64_t> map;
    for (uint64_t i = 0; i < kMostOnMap; ++i) map.push_back(s.Want(One(50 + i), Use::Map, why));
    Check(s.Want(One(90), Use::Map, why) == 0 && why.find("10 drawings") != std::string::npos, "ten on the map");
    for (int i = 0; i < 20; ++i) s.Step(f, 3000 + uint64_t(i), false);
    f.did.clear();
    s.LetGo(map[3]);
    s.Step(f, 3100, false);
    Check(f.Did() == "back3 " && s.Want(One(90), Use::Map, why) != 0, "and the place of one that left is for another");
    s.Step(f, 3116, true);
    Check(f.did.size() == 9 && s.Name(map[0]) == 0, "turned off: all the ones of the game are back");
    f.did.clear();
    for (int i = 0; i < 20; ++i) s.Step(f, 3200 + uint64_t(i), false);
    Check(f.did.size() == 10 && s.Name(map[0]) == 100, "and on again");

    Shelf phone;
    size_t in = 0;
    for (uint64_t i = 1; i <= 40; ++i) if (const uint64_t id = phone.Want(One(i), Use::Phone, why)) { ++in; phone.LetGo(id); }
    Check(in == kMostInPhone, "32 in the phone, even if nobody wants them any more");
    Shelf bad;
    f.why = "no";
    const uint64_t x = bad.Want(One(1), Use::Map, why);
    for (int i = 0; i < 50; ++i) bad.Step(f, uint64_t(i) * 1000, false);
    Check(bad.Name(x) == 0 && bad.TakeLines().size() == 1, "what could not be is said once and not tried again");
}

int main(int argc, char** argv) {
    Files();
    Harm();
    OnTheMap(argc > 1 ? argv[1] : nullptr);
    Places();
    std::printf("%s\n", g_failed == 0 ? "ALL OK" : "FAILURES");
    return g_failed == 0 ? 0 : 1;
}
