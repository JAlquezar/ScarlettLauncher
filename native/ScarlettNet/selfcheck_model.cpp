// SPDX-License-Identifier: Apache-2.0
// Development tool: the models of the resources. How their files are read, how their blocks are written, and when the game has each one. No game.
// Build and run: selfcheck.ps1.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "ModelBlocks.h"
#include "ModelSolid.h"
#include "ModelShelf.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <random>

using namespace scarlett::ownmodel;
using Bytes = std::vector<uint8_t>;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }

static const std::string kFlat = "piece\ncorner 0 0 0 0 0 1 0 0\ncorner 1 0 0 0 0 1 1 0\ncorner 0 1 0 0 0 1 0 1\nface 1 2 3\n";
static std::string Times(const std::string& s, int n) { std::string out; for (int i = 0; i < n; ++i) out += s; return out; }

/// The same lines and the same words are in ModelFileTests.cs of ScarlettServer. Each one goes after a shape that is right.
static const std::pair<const char*, const char*> kLines[] = {
    {"# only words", ""},
    {"color 255 0 10", ""},
    {"picture a-1_b.png  # next to it", ""},
    {"box -1 -1 0 1 1 2.5", ""},
    {"box 0 0 0 0.01 0.01 0.01", ""},
    {"solid", ""},
    {"corner -64 64 0.0001 -0.577 0.577 0.577 -3.99 3.99", ""},
    {"vertex 1 2 3", "'vertex' is not known: a line begins with piece, corner, face, box, solid, color or picture"},
    {"piece hidden", "a piece is only 'piece', or 'piece solid' when it is not seen and stops who touches it"},
    {"solid 1", "there is something left over: '1'"},
    {"corner 1 2", "'z' needs a number from -64 to 64"},
    {"corner 1 2 65 0 0 1 0 0", "'z' needs a number from -64 to 64, and it has '65'"},
    {"corner 1 2 1e1 0 0 1 0 0", "'z' needs a number from -64 to 64, and it has '1e1'"},
    {"corner nan 2 1 0 0 1 0 0", "'x' needs a number from -64 to 64, and it has 'nan'"},
    {"corner 1 2 3 0 0 2 0 0", "'the normal' needs a number from -1 to 1, and it has '2'"},
    {"corner 1 2 3 0 0 0.1 0 0", "its normal is too short: it says where the surface looks, and it measures 1"},
    {"corner 1 2 3 0 0 1 4 0", "'u' needs a number from -3.99 to 3.99, and it has '4'"},
    {"corner 1 2 3 0 0 1 0", "'v' needs a number from -3.99 to 3.99"},
    {"corner 1 2 3 0 0 1 0 0 7", "there is something left over: '7'"},
    {"face 1 2", "a face needs three corners of its piece, from 1 to 3"},
    {"face 1 2 4", "a face needs three corners of its piece, from 1 to 3, and it has '4'"},
    {"face 0 1 2", "a face needs three corners of its piece, from 1 to 3, and it has '0'"},
    {"face 1 2 -3", "a face needs three corners of its piece, from 1 to 3, and it has '-3'"},
    {"face 1 2 2", "the three corners of a face are different ones"},
    {"box 1 1 1 0 2 2", "a box goes from its lowest corner to its highest one, and each side has a centimetre at least"},
    {"box 1 1 1 2 2 1.005", "a box goes from its lowest corner to its highest one, and each side has a centimetre at least"},
    {"color 256 0 0", "'color' needs a number from 0 to 255, and it has '256'"},
    {"picture", "the picture is a file .png that is next to the model, with letters, numbers, _ and -"},
    {"picture ../a.png", "the picture is a file .png that is next to the model, with letters, numbers, _ and -, and it has '../a.png'"},
    {"picture a.dds", "the picture is a file .png that is next to the model, with letters, numbers, _ and -, and it has 'a.dds'"},
};
static const std::pair<const char*, const char*> kBodies[] = {
    {"", "it has no pieces"},
    {"color 1 2 3\n", "it has no pieces"},
    {"corner 1 2 3 0 0 1 0 0\n", "line 2: the first piece has not begun: it needs a line that says piece"},
    {"piece\nface 1 2 3\n", "line 3: a face comes after the corners of its piece, and there are not three yet"},
    {"piece\n", "piece 1 has no faces"},
    {"piece\npiece\n", "line 3: piece 1 has no faces"},
    {"color 1 2 3\ncolor 1 2 3\n", "line 3: a model has one color or one picture"},
    {"color 1 2 3\npicture a.png\n", "line 3: a model has one color or one picture"},
    {"piece solid\ncorner 0 0 0\ncorner 1 0 0\ncorner 0 1 0\nface 1 2 3\n", "nothing of it is seen: it needs a piece that is not only solid"},
    {"piece solid\ncorner 0 0 0 0 0 1 0 0\n", "line 3: there is something left over: '0'"},
    {"piece solid\n", "piece 1 has no faces"},
    {"piece solid\npiece\n", "line 3: piece 1 has no faces"},
    {"piece solid\ncorner 0 0 0\nface 1 1 1\n", "line 4: a face comes after the corners of its piece, and there are not three yet"},
    {"piece\ncorner 0 0 0 0 0 1 0 0\ncorner 0.001 0 0 0 0 1 0 0\ncorner 0 0.001 0 0 0 1 0 0\nface 1 2 3\n", "it is smaller than a centimetre"},
};

static std::string Told(const Wrong& w) { return (w.line > 0 ? "line " + std::to_string(w.line) + ": " : "") + w.why; }
static std::string First(const std::string& body) {
    Shape s;
    std::vector<Wrong> wrong;
    return Read("scarlett-model 1\n" + body, s, wrong) ? "" : wrong.empty() ? "nothing was said" : Told(wrong[0]);
}

static void Reading() {
    bool same = true;
    Shape s;
    std::vector<Wrong> wrong;
    for (const auto& l : kLines) {
        const bool is = Read("scarlett-model 1\n" + kFlat + l.first + "\n", s, wrong);
        const bool ok = *l.second == 0 ? is && wrong.empty() && s.pieces.size() == 1 && s.faces.size() == 1 : !is && wrong.size() == 1 && wrong[0].line == 7 && wrong[0].why == l.second && s.corners.empty();
        if (!ok) std::printf("     | %s -> %s\n", l.first, wrong.empty() ? "nothing" : wrong[0].why.c_str());
        same = same && ok;
    }
    Check(same, "reading: each line, and in words what is wrong in it");
    same = true;
    for (const auto& b : kBodies) { const std::string why = First(b.first); if (why != b.second) std::printf("     | %s\n", why.c_str()); same = same && why == b.second; }
    Check(same, "reading: what is missing is told too");

    Check(!Read(std::string("RSC8\0\1", 6), s, wrong) && Told(wrong[0]) == "line 1: a model begins with the line: scarlett-model 1" && !Read("", s, wrong), "reading: what is not a model is refused");
    Check(!Read(std::string(kMostBytes + 1, 'a'), s, wrong) && Told(wrong[0]) == "it is over 4 MB", "reading: one that is too big is not even looked at");
    Check(First("piece\n" + Times("corner 1 2 3 0 0 1 0 0\n", 127)) == "line 129: a piece has up to 126 corners" && First(kFlat + Times("face 1 2 3\n", 76)) == "line 82: a piece has up to 76 faces"
          && First(Times(kFlat, 513)) == "line 2562: a model has up to 512 pieces" && First(kFlat + Times("box 0 0 0 1 1 1\n", 65)) == "line 71: a model has up to 64 boxes", "reading: each thing has its limit");
    const std::string hidden = "piece solid\ncorner 0 0 0\ncorner 1 0 0\ncorner 0 1 0\n" + Times("face 1 2 3\n", 64);
    Check(First(kFlat + Times(hidden, 64)).empty() && First(kFlat + Times(hidden, 64) + "piece solid\ncorner 0 0 0\ncorner 1 0 0\ncorner 0 1 0\nface 1 2 3\n") == "line 4363: the solid pieces of a model have up to 4096 faces between all of them"
          && First(kFlat + Times(hidden, 64) + "solid\n") == "'solid' makes each one of its faces stop who touches it, and there are up to 4096: it has 4097" && First(kFlat + Times(hidden, 63) + "solid\n").empty(), "reading: and the faces that stop somebody, theirs");
    Check(!Read("scarlett-model 1\n" + Times("nothing\n", 1000), s, wrong) && wrong.size() == scarlett::places::kMostWrong, "reading: after twenty that are wrong it stops");

    std::string windows = "\xEF\xBB\xBF\r\nscarlett-model 1\r\n" + kFlat + "color 1 2 3\nbox -1 -2 -3 1 2 3\n";
    for (size_t i = 24; (i = windows.find('\n', i)) != std::string::npos; i += 2) if (windows[i - 1] != '\r') windows.insert(i, 1, '\r');
    Check(Read(windows, s, wrong) && s.corners.size() == 3 && s.high.x == 1 && s.high.y == 1 && s.low.z == 0 && s.color[2] == 3 && s.boxes.size() == 1 && s.boxes[0].high.z == 3 && s.faces[0].c == 2, "reading: what it said is there, with the ends of line of Windows");
    Check(NameOf("models/Arrow.model") == "arrow" && NameOf("big_house-2.txt") == "big_house-2" && NameOf("models/0x1122334455667788.model").empty() && NameOf("models/a b.model").empty() && NameOf("models/2big.model").empty(), "reading: a model is called as its file");
    Check(BesideOf("models/a.model", "b.png") == "models/b.png" && BesideOf("a.model", "b.png") == "b.png" && FitsPicture(16) && FitsPicture(512) && !FitsPicture(8) && !FitsPicture(24), "reading: its picture is next to it, with sides that are powers of two");

    // Whatever comes, it ends, and what comes out is inside of its limits.
    std::mt19937 chance(7);
    const std::string good = "scarlett-model 1\n" + kFlat + "box 0 0 0 1 1 1\ncolor 1 2 3\n";
    int read = 0;
    bool inside = true;
    for (int i = 0; i < 20000; ++i) {
        std::string one = good;
        for (int n = 1 + int(chance() % 3); n > 0; --n) one[17 + chance() % (one.size() - 17)] = "0123456789.- \npcfb#e"[chance() % 20];
        if (!Read(one, s, wrong)) continue;
        ++read;
        for (const Piece& p : s.pieces) for (uint32_t f = 0; f < p.faces; ++f) { const Face& x = s.faces[p.firstFace + f]; inside = inside && x.a < p.corners && x.b < p.corners && x.c < p.corners; }
        for (const Corner& c : s.corners) inside = inside && std::fabs(c.at.x) <= 64 && std::fabs(blocks::Size(c.normal) - 1) < 1e-3f;
    }
    Check(inside && read > 100, "reading: files that were broken by chance do no harm");
}

// ---------------------------------------------------------------- the blocks, written here as the game has them

static float Each(const Vec& v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; }
struct Made { Bytes corners, faces; Vec low, high; };
/// A box of two metres with more corners than it needs: 46, in one piece, and 26 faces. Some faces are said twice.
static Made Lender(bool withClock, uint32_t axis = 1) {
    Made m;
    m.low = {-1, -0.9f, 0};
    m.high = {1, 0.8f, 2};
    std::vector<std::pair<Vec, Vec>> c;
    std::vector<std::array<int, 3>> f;
    for (int a = 0; a < 3; ++a) for (int side = 0; side < 2; ++side) {
        const int at = int(c.size());
        for (int i = 0; i < 4; ++i) {
            float p[3], n[3]{};
            p[a] = side ? Each(m.high, a) : Each(m.low, a);
            p[(a + 1) % 3] = (i == 1 || i == 2) ? Each(m.high, (a + 1) % 3) : Each(m.low, (a + 1) % 3);
            p[(a + 2) % 3] = i >= 2 ? Each(m.high, (a + 2) % 3) : Each(m.low, (a + 2) % 3);
            n[a] = side ? 1.f : -1.f;
            c.push_back({{p[0], p[1], p[2]}, {n[0], n[1], n[2]}});
        }
        if (side) { f.push_back({at, at + 1, at + 2}); f.push_back({at, at + 2, at + 3}); } else { f.push_back({at, at + 2, at + 1}); f.push_back({at, at + 3, at + 2}); }
    }
    while (c.size() < 46) c.push_back(c[c.size() - 24]);
    while (f.size() < 26) f.push_back(f[f.size() - 12]);
    const uint32_t n = 46;
    m.corners.assign(128 + 24 * n, 0);
    const auto put = [](Bytes& to, size_t at, auto v) { std::memcpy(to.data() + at, &v, sizeof(v)); };
    const uint32_t words[5] = {128u << 7 | 0x42, (128 + 12 * n) << 7 | 0x26, (128 + 8 * n) << 7 | 0x21, (128 + 16 * n) << 7 | 0x28, (128 + 20 * n) << 7 | 0x28};
    for (int i = 0; i < 5; ++i) put(m.corners, size_t(i) * 4, words[i]);
    put(m.corners, 0x6C, axis);
    const int slots[3][3] = {{2, 1, 0}, {1, 2, 0}, {0, 1, 2}};
    float step[3];
    for (int a = 0; a < 3; ++a) {
        const int slot = slots[axis][a];
        step[a] = (Each(m.high, a) - Each(m.low, a)) / (slot == 2 ? 65535.f : 16777215.f);
        put(m.corners, 0x60 + size_t(slot) * 4, Each(m.low, a));
        put(m.corners, 0x70 + size_t(slot) * 4, step[a]);
    }
    for (uint32_t i = 0; i < n; ++i) {
        uint64_t q[3]{};
        for (int a = 0; a < 3; ++a) q[slots[axis][a]] = uint64_t(std::lround((Each(c[i].first, a) - Each(m.low, a)) / step[a]));
        put(m.corners, 128 + i * 8, (q[0] & 0xFFFFFF) << 8 | (q[1] & 0xFF) | (q[1] >> 8 & 0xFFFF) << 32 | (q[2] & 0xFFFF) << 48);
        // A direction along an axis, in the square where it is folded.
        const Vec& v = c[i].second;
        const uint32_t x = v.x > 0 ? 1023 : v.x < 0 ? 0 : v.z < 0 ? 1023 : 512, y = v.y > 0 ? 1023 : v.y < 0 ? 0 : v.z < 0 ? 1023 : 512;
        put(m.corners, 128 + 8 * n + i * 4, x | y << 10 | (0xA00u + i) << 20);
        put(m.corners, 128 + 12 * n + i * 4, 0x55000000u + i);
    }
    m.faces.assign(12 + 16 + 26 * 4 + 2 * n, 0);
    put(m.faces, 0, 0x80000001u);
    put(m.faces, 4, 26u);
    put(m.faces, 8, n);
    put(m.faces, 12, uint32_t(0x3E80) << 16 | 25u << 7 | (n - 1));  // 1.625 metres
    const auto centre = [](float v) { return uint32_t(std::lround((v / 128 + 1) * 2047.5f)); };
    put(m.faces, 20, centre(0) | centre(-0.05f) << 12);
    put(m.faces, 24, centre(1));
    for (uint32_t i = 0; i < 26; ++i) put(m.faces, 28 + i * 4, uint32_t(f[i][0]) | uint32_t(f[i][withClock ? 2 : 1]) << 7 | uint32_t(f[i][withClock ? 1 : 2]) << 14);
    for (uint32_t i = 0; i < n; ++i) put(m.faces, 28 + 26 * 4 + i * 2, uint16_t(i));
    return m;
}
static std::string Learn(const Made& m, Lent& l) {
    const std::string why = ReadLentCorners(m.corners.data(), m.corners.size(), m.low, m.high, l);
    return why.empty() ? ReadLentFaces(m.faces.data(), m.faces.size(), l) : why;
}
/// A ball of two metres and a half: 72 faces in each piece.
static Shape Ball(int around, int up) {
    Shape s;
    constexpr int kStep = 6;
    for (int i = 0; i < around; i += kStep) for (int j = 0; j < up; j += kStep) {
        Piece p{uint32_t(s.corners.size()), 0, uint32_t(s.faces.size()), 0};
        for (int y = 0; y <= kStep; ++y) for (int x = 0; x <= kStep; ++x) {
            const float turn = float(i + x) / float(around) * 6.2831853f, lift = (float(j + y) / float(up) - 0.5f) * 3.1f;
            Corner c;
            c.normal = {std::cos(turn) * std::cos(lift), std::sin(turn) * std::cos(lift), std::sin(lift)};
            c.at = {c.normal.x * 1.25f + 3, c.normal.y * 1.25f, c.normal.z * 1.25f};
            c.u = float(i + x) / float(around); c.v = 1 - float(j + y) / float(up);
            s.corners.push_back(c);
            ++p.corners;
        }
        for (int y = 0; y < kStep; ++y) for (int x = 0; x < kStep; ++x) {
            const uint8_t a = uint8_t(y * (kStep + 1) + x), b = uint8_t(a + 1), d = uint8_t(a + kStep + 1), c = uint8_t(d + 1);
            s.faces.push_back({a, b, c});
            s.faces.push_back({a, c, d});
            p.faces += 2;
        }
        s.pieces.push_back(p);
    }
    s.low = {1.75f, -1.25f, -1.25f};
    s.high = {4.25f, 1.25f, 1.25f};
    return s;
}

// ---------------------------------------------------------------- what stops somebody, face by face

struct Told3 { uint16_t corner[3], next[3]; uint8_t turn[3], kind; Vec at[3]; };
/// A face as the game reads it in the block.
static Told3 FaceOf(const solid::Mesh& m, size_t i) {
    Told3 t;
    const uint8_t* const from = &m.block[m.atFaces + 16 * i];
    std::memcpy(t.turn, from, 3);
    t.kind = from[3];
    std::memcpy(t.corner, from + 4, 6);
    std::memcpy(t.next, from + 10, 6);
    for (int k = 0; k < 3; ++k) {
        int16_t q[3];
        std::memcpy(q, &m.block[size_t(t.corner[k]) * 6], 6);
        t.at[k] = {q[0] * m.step.x + m.middle.x, q[1] * m.step.y + m.middle.y, q[2] * m.step.z + m.middle.z};
    }
    return t;
}
static solid::Mesh Of(const std::string& body) {
    Shape s;
    std::vector<Wrong> wrong;
    if (!Read("scarlett-model 1\n" + body, s, wrong)) std::printf("     | %s\n", wrong.empty() ? "nothing" : wrong[0].why.c_str());
    return solid::Build(s);
}
/// Everybody knows who is at the other side, and both say the same.
static bool Agree(const solid::Mesh& m) {
    for (size_t i = 0; i < m.faces; ++i) for (int k = 0; k < 3; ++k) {
        const Told3 t = FaceOf(m, i);
        if (t.kind != 0 || t.corner[k] >= m.corners) return false;
        if (t.next[k] == solid::kNobody) { if (t.turn[k] != solid::kOpen) return false; continue; }
        if (t.next[k] >= m.faces) return false;
        const Told3 o = FaceOf(m, t.next[k]);
        bool back = false;
        for (int j = 0; j < 3; ++j) back = back || (o.next[j] == i && o.corner[j] == t.corner[(k + 1) % 3] && o.corner[(j + 1) % 3] == t.corner[k] && o.turn[j] == t.turn[k]);
        if (!back) return false;
    }
    return true;
}
static std::string Cube(float size) {
    std::string s = "piece solid\n";
    for (int i = 0; i < 8; ++i) s += "corner " + std::to_string(i & 1 ? size : -size) + " " + std::to_string(i & 2 ? size : -size) + " " + std::to_string(i & 4 ? size : -size) + "\n";
    const int sides[6][4] = {{1, 3, 4, 2}, {5, 6, 8, 7}, {1, 2, 6, 5}, {3, 7, 8, 4}, {1, 5, 7, 3}, {2, 4, 8, 6}};
    for (const auto& q : sides) for (const int k : {1, 2}) s += "face " + std::to_string(q[0]) + " " + std::to_string(q[k]) + " " + std::to_string(q[k + 1]) + "\n";
    return s;
}

static void Solid() {
    const solid::Mesh cube = Of(kFlat + Cube(2));
    int flat = 0, square = 0, out = 0;
    for (size_t i = 0; i < cube.faces; ++i) {
        const Told3 t = FaceOf(cube, i);
        for (int k = 0; k < 3; ++k) { flat += t.turn[k] == 0; square += t.turn[k] == 127; }
        out += solid::detail::Dot(solid::detail::Cross(solid::detail::Less(t.at[1], t.at[0]), solid::detail::Less(t.at[2], t.at[0])), t.at[0]) > 0;
    }
    Check(cube.faces == 12 && cube.corners == 8 && cube.closed && Agree(cube) && flat == 12 && square == 24 && out == 12, "solid: a cube turns half a half turn in each of its edges, and nothing in the line that cuts each side in two");
    Check(std::fabs(cube.high.x - 2.04f) < 1e-5f && std::fabs(cube.low.z + 2.04f) < 1e-5f && std::fabs(cube.radius - 2.04f * 1.7320508f) < 1e-4f && std::fabs(FaceOf(cube, 0).at[0].x + 2) < 1e-4f, "solid: it is where it was, with the skin that the game gives to everything");

    // A floor that is drawn in two pieces: who goes over the joint does not feel it.
    const std::string floor = "piece\ncorner 0 0 0 0 0 1 0 0\ncorner 4 0 0 0 0 1 1 0\ncorner 4 4 0 0 0 1 1 1\ncorner 0 4 0 0 0 1 0 1\nface 1 2 3\nface 1 3 4\n"
        "piece\ncorner 4 0 0 0 0 1 0 0\ncorner 8 0 0 0 0 1 1 0\ncorner 8 4 0 0 0 1 1 1\ncorner 4 4 0 0 0 1 0 1\nface 1 2 3\nface 1 3 4\n";
    const solid::Mesh ground = Of(floor + "solid\n");
    int open = 0, smooth = 0;
    for (size_t i = 0; i < ground.faces; ++i) for (const uint8_t t : FaceOf(ground, i).turn) { open += t == solid::kOpen; smooth += t == 0; }
    Check(ground.faces == 4 && ground.corners == 6 && !ground.closed && Agree(ground) && open == 6 && smooth == 6, "solid: a floor in two pieces is one floor, and only its border is a border");
    Check(Of(floor).faces == 0, "solid: and what does not say that it is solid stops nobody");

    // A ramp that goes up and another that goes down: only in the one that stands out does the surface turn.
    const auto fold = [](const char* height) { return Of(kFlat + "piece solid\ncorner 0 0 0\ncorner 0 4 0\ncorner -4 0 0\ncorner 4 0 " + height + "\nface 1 2 3\nface 1 4 2\n"); };
    const solid::Mesh in = fold("4"), over = fold("-4"), barely = fold("-0.02");
    const auto joint = [](const solid::Mesh& m) { const Told3 t = FaceOf(m, 0); return t.next[0] == 1 ? int(t.turn[0]) : -1; };
    Check(Agree(in) && Agree(over) && joint(in) == 0 && joint(over) == 63 && joint(barely) == 1, "solid: a corner that goes in has no turn, one of an eighth has 63 steps, and a tiny one is never nothing: " + std::to_string(joint(in)) + " " + std::to_string(joint(over)) + " " + std::to_string(joint(barely)));

    const solid::Mesh thin = Of(kFlat + "piece solid\ncorner 0 0 0\ncorner 9 0 0\ncorner 4 0 0\ncorner 4 4 0\nface 1 2 3\nface 1 2 4\n");
    Check(thin.faces == 1 && thin.corners == 3 && Of(kFlat + "piece solid\ncorner 0 0 0\ncorner 9 0 0\ncorner 4 0 0\nface 1 2 3\n").faces == 0, "solid: a face without a surface is not there");
    // Three walls in one edge, and the same face twice: nobody has two at the other side.
    Check(Agree(Of(kFlat + "piece solid\ncorner 0 0 0\ncorner 0 0 4\ncorner 4 0 0\ncorner -4 1 0\ncorner 0 4 0\nface 1 2 3\nface 2 1 4\nface 2 1 5\nface 1 2 3\n")), "solid: with more than two faces in one edge, each one has one neighbour at most");

    std::vector<uint8_t> body(solid::kBody + 16, 0xCD);
    std::memset(body.data(), 0, solid::kBody);
    body[0x9D] = body[0xAD] = 0xCD;
    solid::Fill(body.data(), cube, 0x1000, 77);
    const auto get = [&](size_t at, auto v) { std::memcpy(&v, &body[at], sizeof(v)); return v; };
    Check(get(0xD4, 0u) == 12 && get(0xD0, 0u) == 8 && get(0x84, uint16_t(0)) == 8 && get(0x9C, 1.f) == 0 && get(0xAC, 1.f) == 0 && get(0xB0, uint64_t(0)) == 0x1000 && get(0x88, uint64_t(0)) == 0x1000 + cube.atFaces && get(0xF0, uint64_t(0)) % 16 == 0 && get(0x118, uint64_t(0)) + 12 <= 0x1000 + cube.block.size() && get(0x3C, 0u) == 77
          && get(0x2C, 0.f) == solid::kSkin && get(0x90, 0.f) == cube.step.x && body[0xD8] == 1 && body[0xD9] == 1 && body[0x110] == 1 && body[0x120] == 1 && body[solid::kBody] == 0xCD, "solid: each thing in its place");

    // The biggest one, and whatever comes.
    Shape big;
    std::mt19937 chance(11);
    for (int i = 0; i < 65; ++i) for (int j = 0; j < 33; ++j) big.solidCorners.push_back({float(i), float(j), float(chance() % 1000) / 500});
    for (uint32_t i = 0; i < 64; ++i) for (uint32_t j = 0; j < 32; ++j) { const uint32_t a = i * 33 + j; big.solidFaces.push_back({a, a + 33, a + 34}); big.solidFaces.push_back({a, a + 34, a + 1}); }
    const auto before = std::chrono::steady_clock::now();
    const solid::Mesh most = solid::Build(big);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();
    Check(most.faces == kMostSolid && most.corners == 65 * 33 && Agree(most) && !most.closed, "solid: the biggest one, in " + std::to_string(ms) + " ms");
    bool all = true;
    for (int round = 0; round < 300; ++round) {
        Shape s;
        for (int i = 0; i < 20; ++i) s.solidCorners.push_back({float(chance() % 5), float(chance() % 5), float(chance() % 3)});
        for (int i = 0; i < 40; ++i) s.solidFaces.push_back({uint32_t(chance() % 20), uint32_t(chance() % 20), uint32_t(chance() % 20)});
        const solid::Mesh m = solid::Build(s);
        all = all && Agree(m) && m.faces <= 40 && m.corners <= 20;
    }
    Check(all, "solid: and faces by chance do no harm");
}

static void Writing() {
    for (const uint32_t axis : {0u, 1u, 2u}) {
        Lent l;
        const std::string why = Learn(Lender(false, axis), l);
        if (!why.empty()) std::printf("     | %s\n", why.c_str());
        Check(why.empty() && l.corners.size() == 46 && l.pieces == 1 && l.faces == 26 && !l.withClock && std::fabs(l.corners[1].at.y - 0.8f) < 1e-3f && l.corners[20].normal.z > 0.99f, "blocks: the one that lends its place is understood, axis " + std::to_string(axis));
    }
    Lent l, clock;
    const Made m = Lender(false);
    Check(Learn(Lender(true), clock).empty() && clock.withClock, "blocks: and whether its faces go with the clock");

    // One thing that is not as expected, and nothing of ours is written.
    const auto broken = [&](const std::function<void(Made&)>& how) { Made x = m; Lent y; how(x); return !Learn(x, y).empty(); };
    bool all = broken([](Made& x) { x.corners.pop_back(); }) && broken([](Made& x) { x.corners[0] ^= 1; }) && broken([](Made& x) { x.corners[5] ^= 1; }) && broken([](Made& x) { x.corners[0x6C] = 0; })
        && broken([](Made& x) { x.corners[0x6C] = 3; }) && broken([](Made& x) { x.corners[0x7B] = 0x7F; }) && broken([](Made& x) { x.high.z = 3; }) && broken([](Made& x) { for (int i = 0; i < 46; ++i) std::memset(&x.corners[128 + 8 * 46 + size_t(i) * 4], 0, 2); });
    Check(all, "blocks: a block of corners that is different is not touched");
    all = broken([](Made& x) { x.faces.pop_back(); }) && broken([](Made& x) { x.faces[3] = 0; }) && broken([](Made& x) { x.faces[8] = 45; }) && broken([](Made& x) { x.faces[12] = 0; }) && broken([](Made& x) { x.faces[16] = 1; })
        && broken([](Made& x) { x.faces[15] = 0x10; }) && broken([](Made& x) { x.faces[21] = 0; }) && broken([](Made& x) { x.faces[28] = 127; }) && broken([](Made& x) { x.faces[31] = 0xFF; });
    Check(all, "blocks: nor one of faces");

    Check(Learn(m, l).empty(), "blocks: and it is understood again");
    const Shape ball = Ball(24, 12);
    for (const Lent* lent : {&l, &clock}) {
        Blocks b;
        BuildCorners(ball, *lent, b);
        BuildFaces(ball, *lent, b);
        Lent back;
        std::string why = ReadLentCorners(b.corners.data(), b.corners.size(), ball.low, ball.high, back);
        if (why.empty()) why = ReadLentFaces(b.faces.data(), b.faces.size(), back);
        if (!why.empty()) std::printf("     | %s\n", why.c_str());
        Check(why.empty() && back.withClock == lent->withClock && back.pieces == 8 && back.faces == ball.faces.size() && b.pieceCount == 8 && b.faceCount == ball.faces.size() && b.cornerCount == back.corners.size(), std::string("blocks: what is written is read again the same way") + (lent->withClock ? ", with the clock" : ""));
        // Each piece has an even number of corners: 50 and not 49.
        bool same = back.corners.size() == 400;
        for (size_t i = 0; same && i < 400; ++i) {
            const Corner& c = ball.corners[i / 50 * 49 + (std::min)(i % 50, size_t(48))];
            same = blocks::Size(blocks::Less(c.at, back.corners[i].at)) < 1e-3f && blocks::Dot(c.normal, back.corners[i].normal) > 0.9999f && back.corners[i].surface >> 24 == 0x55 && back.corners[i].packed >> 28 == 0xA;
            const uint32_t uv = blocks::Get<uint32_t>(&b.corners[128 + 16 * 400 + i * 4]);
            same = same && std::fabs(float(int16_t(uv)) / 8192 - c.u) < 2e-4f && std::fabs(float(int16_t(uv >> 16)) / 8192 - c.v) < 2e-4f && uv == blocks::Get<uint32_t>(&b.corners[128 + 20 * 400 + i * 4]);
        }
        Check(same, "blocks: each corner is where it was, looks where it looked and shows its part of the picture");
    }

    // A shape that is smaller than the one that lends its place: the game already counted with those corners and faces.
    Shape s;
    std::vector<Wrong> wrong;
    Read("scarlett-model 1\n" + kFlat, s, wrong);
    Blocks b;
    BuildCorners(s, l, b);
    BuildFaces(s, l, b);
    bool empty = true;
    for (size_t i = 1; i < 26; ++i) { const uint32_t w = blocks::Get<uint32_t>(&b.faces[28 + i * 4]); empty = empty && (w & 127) == (w >> 7 & 127); }
    Check(b.corners.size() == m.corners.size() && b.faces.size() == m.faces.size() && b.cornerCount == 46 && b.faceCount == 26 && empty && blocks::Get<uint32_t>(&b.faces[28]) == (2u << 14 | 1u << 7), "blocks: a small one fills the same room, and what is too much has no surface");

    bool up = true;
    for (float v = 0.011f; v < 300; v *= 1.37f) { const float h = blocks::OpenHalf(blocks::HalfUp(v)); up = up && h >= v && h < v * 1.002f; }
    Check(up, "blocks: a radius is never smaller than it was");
    // The biggest that can come.
    Shape most;
    std::string text = "scarlett-model 1\n";
    const std::string piece = "piece\n" + Times("corner -64 64 1 0 0 -1 3.99 -3.99\ncorner 64 -64 -64 0 1 0 0 0\ncorner 64 64 64 -1 0 0 0 0\n", 42) + Times("face 1 2 3\n", 76);
    Check(Read(text + Times(piece, 512), most, wrong), "blocks: the biggest one is read");
    BuildCorners(most, l, b);
    BuildFaces(most, l, b);
    Check(b.cornerCount == 512 * 126 && b.cornerCount < 65536 && b.faceCount == 512 * 76 && b.faces.size() == 12 + 16 * 512 + 4 * 512 * 76 + 2 * 512 * 126, "blocks: and it fits");
}

// ---------------------------------------------------------------- who has one, and when

struct Invented final : Store {
    std::string add, dress;
    std::vector<std::string> did;
    std::map<size_t, const Content*> has;
    bool there = false, used = false, slow = false, stuck = false;
    int look = 0, asks = 0, drops = 0;
    size_t places = 0;
    std::string Add(const Content& c, size_t& place) override { did.push_back("add " + c.name); if (add.empty()) place = places++; return add; }
    void Give(size_t place, std::shared_ptr<const Content> c) override { did.push_back("give " + c->id); has[place] = c.get(); }
    void Ask(size_t) override { ++asks; if (!slow) there = true; }
    int Look(size_t, std::string& why) override { if (look < 0) why = "it is strange"; return look < 0 ? -1 : there ? 1 : 0; }
    std::string Dress(size_t) override { did.push_back("dress"); return dress; }
    bool StillDressed(size_t) override { return there; }
    bool Used(size_t) override { return used; }
    bool LetGo(size_t) override { ++drops; if (!stuck) there = false; return !stuck; }
    bool Free(size_t place) override { did.push_back("free"); has.erase(place); return !there; }
    std::string Did() { std::string all; for (const auto& d : did) all += (all.empty() ? "" : ", ") + d; did.clear(); return all; }
};
static std::shared_ptr<Content> One(const std::string& name, const std::string& id, size_t corners = 3) {
    const auto c = std::make_shared<Content>();
    c->name = name;
    c->key = 0x1000 + std::hash<std::string>{}(name) % 100000;
    c->id = id;
    c->shape.corners.resize(corners);
    c->shape.faces.resize(1);
    return c;
}
struct Bench {
    Shelf shelf;
    Invented store;
    uint64_t now = 1000;
    bool off = false;
    Bench() { Gate::Use(&shelf.TheGate()); }
    ~Bench() { Gate::Use(nullptr); }
    void Run(uint64_t ms) { for (const uint64_t end = now + ms; now < end;) { now += 16; shelf.Step(store, now, off); } }
    std::string Lines() { std::string all; for (const auto& l : shelf.TakeLines()) all += (all.empty() ? "" : " | ") + l.second; return all; }
};

static void Shelves() {
    const auto a = One("arrow", "1");
    {
        Bench b;
        Check(!Gate::Ask(a->key) && !Gate::Waits(a->key) && b.shelf.Is(a->key) == 0, "shelf: a model of the game is not its business");
        Check(b.shelf.Expect(1, "one", a->key).empty() && Gate::Ask(a->key) && b.shelf.Is(a->key) == 1 && !b.shelf.Empty(), "shelf: one whose file was not read yet is already waited for");
        b.Run(100);
        b.shelf.Forget(1, a->key);
        Check(b.store.did.empty() && !Gate::Waits(a->key) && b.shelf.Empty() && b.shelf.TakeChanges().empty(), "shelf: and if it cannot be read, nobody waits");
        Check(b.shelf.Bring(1, "one", a).empty() && b.shelf.Is(a->key) == 1 && Gate::Waits(a->key), "shelf: one of a resource waits");
        b.Run(1000);
        const auto changes = b.shelf.TakeChanges();
        Check(b.store.Did() == "add arrow" && b.store.asks == 0 && changes.size() == 1 && changes[0].second, "shelf: nobody asked for it, so only its name is in the game");
        Check(Gate::Ask(a->key), "shelf: somebody asks for it, and has to wait");
        b.Run(100);
        Check(b.store.Did() == "give 1, dress" && !Gate::Waits(a->key) && b.shelf.IsReady(a->key) && !Gate::Ask(a->key) && b.Lines().find("is in the game") != std::string::npos, "shelf: then it comes, and it is ready");
        b.store.used = true;
        b.Run(90000);
        Check(!Gate::Waits(a->key) && b.store.Did().empty(), "shelf: it stays while something wears it");
        b.store.there = false;
        b.Run(700);
        Check(Gate::Waits(a->key) && b.store.Did().empty(), "shelf: the game took it out of the memory: it is not ready");
        b.store.there = true;
        b.Run(100);
        Check(!Gate::Waits(a->key) && b.store.Did() == "dress", "shelf: and when the game reads it again, it is dressed again");
        b.store.used = false;
        b.Run(1000);
        Check(Gate::Waits(a->key) && b.store.drops == 0, "shelf: nothing wears it and nobody asks for it: first it is closed");
        b.Run(9000);
        Check(b.store.drops == 1 && b.store.Did() == "free" && b.store.has.empty() && b.shelf.Is(a->key) == 1, "shelf: and then it goes back to the game");
        Gate::Ask(a->key);
        b.Run(200);
        Check(b.store.Did() == "give 1, dress" && !Gate::Waits(a->key), "shelf: it can come again, and its name is not written again");
    }
    {
        Bench b;
        b.shelf.Bring(1, "one", a);
        b.shelf.Bring(2, "two", One("arrow", "1"));
        Check(b.shelf.Bring(3, "three", One("arrow", "2")) == "the resource one has another model with the same name", "shelf: two resources can have the same one, and not two with one name");
        Gate::Ask(a->key);
        b.Run(200);
        b.shelf.Forget(1);
        b.Run(30000);
        Check(!Gate::Waits(a->key), "shelf: one of the two stops and the other still has it");
        b.shelf.Forget(2);
        b.Run(100);
        Check(b.shelf.Is(a->key) == -1 && Gate::Waits(a->key) && b.store.drops == 0, "shelf: without a resource nobody else can have it");
        b.shelf.Bring(4, "two", One("arrow", "1"));
        b.Run(100);
        b.store.Did();
        Check(!Gate::Waits(a->key), "shelf: a resource that starts again finds it there");
        b.shelf.Forget(4);
        b.store.used = true;
        b.Lines();
        b.Run(90000);
        Check(b.store.drops == 0 && b.Lines() == "the model arrow is still in the world: it goes when nothing has it", "shelf: it is not taken from what wears it, and after a minute the log says it");
        b.store.used = false;
        b.Run(10000);
        Check(b.store.drops == 1 && b.store.Did() == "free", "shelf: when nothing does, it goes");
        b.shelf.Bring(5, "one", a);
        Gate::Ask(a->key);
        b.Run(300);
        b.store.Did();
        b.shelf.Forget(5);
        b.shelf.Bring(6, "one", One("arrow", "2"));
        Gate::Ask(a->key);
        b.Run(100);
        Check(Gate::Waits(a->key), "shelf: the same name with another shape waits");
        b.Run(10000);
        Check(!Gate::Waits(a->key) && b.store.Did() == "free, give 2, dress", "shelf: until the old one is out");
    }
    {
        Bench b;
        b.shelf.Bring(1, "one", a);
        Gate::Ask(a->key);
        b.Run(200);
        b.shelf.TakeChanges();
        b.off = true;
        b.Run(50);
        const auto changes = b.shelf.TakeChanges();
        Check(b.shelf.Is(a->key) == -1 && Gate::Waits(a->key) && changes.size() == 1 && !changes[0].second, "shelf: turned off, nobody can have one");
        b.Run(9000);
        Check(b.store.drops == 1, "shelf: and they go");
        b.off = false;
        Gate::Ask(a->key);
        b.Run(200);
        Check(!Gate::Waits(a->key), "shelf: turned on, they come back");
    }
    {
        Bench b;
        b.store.add = Shelf::kWait;
        b.shelf.Bring(1, "one", a);
        b.Run(1600);
        Check(b.store.did.size() >= 3 && b.store.did.size() <= 5 && b.Lines().empty(), "shelf: when it is too soon it tries again, without hurry");
        b.store.add = Shelf::kTaken;
        b.Run(600);
        Check(b.shelf.Is(a->key) == 0 && !Gate::Waits(a->key) && b.Lines().find("the game has one with that name") != std::string::npos, "shelf: a name of the game stays with the game");
    }
    {
        Bench b;
        b.store.look = -1;
        b.shelf.Bring(1, "one", a);
        Gate::Ask(a->key);
        b.Run(9000);
        Check(b.shelf.Is(a->key) == -1 && b.Lines() == "the model arrow cannot be used: it is strange | the model arrow went back to the game" && b.store.drops == 1, "shelf: one that cannot be says why once, and goes");
        b.store.look = 0;
        b.shelf.Again();
        Gate::Ask(a->key);
        b.Run(200);
        Check(!Gate::Waits(a->key), "shelf: and it can be tried again");
    }
    {
        Bench b;
        b.store.slow = true;
        b.shelf.Bring(1, "one", a);
        for (int i = 0; i < 25; ++i) { Gate::Ask(a->key); b.Run(1000); }
        Check(b.Lines().find("did not read it in 20 seconds") != std::string::npos && b.store.asks > 20 && b.store.asks < 60, "shelf: the game does not read it: it is asked twice each second, and not for ever");
    }
    {
        Bench b;
        for (size_t i = 0; i < kMostModels; ++i) Check(i % 64 != 0 || b.shelf.Bring(1, "one", One("m" + std::to_string(i), "x")).empty(), "shelf: there is room, " + std::to_string(i));
        for (size_t i = 0; i < kMostModels; ++i) b.shelf.Bring(1, "one", One("m" + std::to_string(i), "x"));
        Check(b.shelf.Bring(1, "one", a).find("128 different models") != std::string::npos && b.shelf.Is(a->key) == 0, "shelf: there is a limit of names");
        b.Run(kMostModels * 16 + 100);
        Check(b.store.did.size() == kMostModels, "shelf: one of them in each frame");
    }
    {
        Bench b;
        Check(b.shelf.Bring(1, "one", One("big", "1", kMostOfAll)).empty() && !b.shelf.Bring(1, "one", a).empty(), "shelf: and a limit of memory");
    }
    Check(!Gate::Ask(a->key) && !Gate::Waits(a->key), "shelf: without one, everything is asked to the game");
}

int main() {
    Reading();
    Solid();
    Writing();
    Shelves();
    std::printf("\n%s\n", g_failed == 0 ? "ALL OK" : "SOME FAILED");
    return g_failed == 0 ? 0 : 1;
}
