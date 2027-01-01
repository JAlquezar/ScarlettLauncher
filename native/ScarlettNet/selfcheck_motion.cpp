// SPDX-License-Identifier: Apache-2.0
// Development tool: reads invented files of movements and puts them on an invented body, to see whether its arms and legs point where the ones of
// the file do. Build and run: selfcheck.ps1. It never becomes part of the plugin.
#include "fake_person.h"

#include <random>

using namespace scarlett::motion;
namespace body = scarlett::body;

static int g_failed = 0;
static void Check(bool ok, const std::string& what) { std::printf("%s %s\n", ok ? "OK  " : "FAIL", what.c_str()); if (!ok) ++g_failed; }
static std::string F(double v) { char t[40]; std::snprintf(t, sizeof(t), "%.3f", v); return t; }

static Film Dance(Film::Names names, unsigned seed, size_t frames = 40) {
    Film film(names);
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> some(-1, 1);
    std::vector<Spot> axis;
    std::vector<float> phase;
    for (size_t i = 0; i < film.all.size(); ++i) { axis.push_back(Unit({some(rng), some(rng), some(rng) + 0.01f})); phase.push_back(3 * some(rng)); }
    for (size_t f = 0; f < frames; ++f) {
        const float t = static_cast<float>(f) * 0.15f;
        film.Add({0.3f * std::sin(t), 0.2f * std::cos(t), 1.0f + 0.05f * std::sin(2 * t)});
        for (size_t i = 0; i < film.all.size(); ++i) if (!film.all[i].name.empty()) film.frames[f][i] = Round(axis[i], (i == 0 ? 0.5 : 0.9) * std::sin(t + phase[i]));
    }
    return film;
}

/// The widest angle between a part of the body and the same one of the file, once both look ahead. In degrees.
static double Worst(const Person& p, const Film& film, const std::vector<Spot>& theirs, const body::Shown& shown, Turn face, bool legs = true) {
    const std::vector<Spot> mine = p.Put(shown);
    double worst = 0;
    const auto look = [&](const char* a, const char* b, Part pa, Part pb, int side) {
        const Spot u = Unit(mine[p.Bone(b)] - mine[p.Bone(a)]), v = Unit(face * (theirs[film.Of(pb, side)] - theirs[film.Of(pa, side)]));
        worst = (std::max)(worst, std::acos((std::min)(1.0, static_cast<double>(Dot(u, v)))) * 57.29578);
    };
    look("SKEL_L_UpperArm", "SKEL_L_Forearm", Part::UpperArm, Part::Forearm, -1);
    look("SKEL_R_UpperArm", "SKEL_R_Forearm", Part::UpperArm, Part::Forearm, 1);
    look("SKEL_L_Forearm", "SKEL_L_Hand", Part::Forearm, Part::Hand, -1);
    look("SKEL_R_Forearm", "SKEL_R_Hand", Part::Forearm, Part::Hand, 1);
    if (!legs) return worst;
    look("SKEL_L_Thigh", "SKEL_L_Calf", Part::Thigh, Part::Calf, -1);
    look("SKEL_R_Thigh", "SKEL_R_Calf", Part::Thigh, Part::Calf, 1);
    look("SKEL_L_Calf", "SKEL_L_Foot", Part::Calf, Part::Foot, -1);
    look("SKEL_R_Calf", "SKEL_R_Foot", Part::Calf, Part::Foot, 1);
    return worst;
}
static Turn Facing(const Film& film) {
    const Spot ahead = film.frames[0][0] * Spot{0, 1, 0};
    return Round({0, 0, 1}, -std::atan2(-ahead.x, ahead.y));
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::string why;
    {
        const auto role = [](const char* name, Part part, int side) { const Role r = detail::RoleOf(name); return r.part == part && r.side == side; };
        Check(role("mixamorig:LeftForeArm", Part::Forearm, -1) && role("rShldr", Part::UpperArm, 1) && role("lHand", Part::Hand, -1) && role("Bip01 R Calf", Part::Calf, 1) && role("thigh.L", Part::Thigh, -1) &&
                  role("upper_arm.R", Part::UpperArm, 1) && role("LowerBack", Part::Spine, 0) && role("RightUpLeg", Part::Thigh, 1) && role("SKEL_L_Foot", Part::Foot, -1) && role("Spine2", Part::Spine, 0),
              "the names of several programs are understood");
        Check(role("LeftHandIndex1", Part::None, -1) && role("RightToe_End", Part::None, 1) && role("ribs", Part::None, 0) && role("leg", Part::None, 0), "and a finger is not a hand");
    }
    for (const auto names : {Film::Mixamo, Film::Cmu, Film::Blender}) {
        const Person p(0.97f);
        double worst = 0;
        bool read = true;
        for (unsigned seed = 1; seed <= 6; ++seed) {
            Film film = Dance(names, seed);
            film.tall = names != Film::Blender;
            film.size = names == Film::Cmu ? 39.37f : names == Film::Blender ? 1.0f : 100.0f;
            const auto m = Motion::Read(film.Text(), why);
            Fit fit;
            if (!m || !(why = fit.Set(m, p.frame, p.where, Only::Whole)).empty()) { read = false; break; }
            for (size_t f = 0; f < film.frames.size(); f += 3) {
                body::Shown s;
                fit.At(static_cast<double>(f) * film.step, How{}, s);
                worst = (std::max)(worst, Worst(p, film, film.Placed(f), s, Facing(film)));
            }
        }
        Check(read, "the file of program " + std::to_string(names) + " is read" + (read ? "" : ": " + why));
        Check(worst < 0.5, "every arm and leg points where the one of the file does: " + F(worst) + " degrees at the most");
    }
    {
        // Somebody who only stands, with the arms open: the hips have to be at their height and the feet on the ground.
        const Person p(1.02f);
        Film film;
        film.Add(); film.Add({0.4f, 3.0f, 1.0f}); film.Add({0, 0, 0.6f});
        const auto m = Motion::Read(film.Text(), why);
        Fit fit;
        why = m ? fit.Set(m, p.frame, p.where, Only::Whole) : why;
        if (!m) return 1;
        Check(why.empty() && std::fabs(m->Length() - 2.0 / 30) < 1e-4 && std::fabs(m->Legs() - 100) < 0.01f, "how long it lasts and how tall its person is " + why);
        const auto rest = p.Put({});
        const int pelvis = p.Bone("SKEL_Pelvis"), foot = p.Bone("SKEL_L_Foot");
        body::Shown s;
        fit.At(0, How{}, s);
        // In the third frame the legs are straight and the hips low, so the lowest point of the movement is there.
        const float sunk = rest[pelvis].z - p.Put(s)[pelvis].z;
        Check(std::fabs(sunk) < 0.45f && s.joints.size() >= 20 && s.joints.front().bone == 0 && s.shifts.size() == 1, "the whole body is said");
        Film still;
        still.Add(); still.Add();
        const auto quiet = Motion::Read(still.Text(), why);
        Fit calm;
        Check(calm.Set(quiet, p.frame, p.where, Only::Whole).empty(), "a movement that does not move is one too");
        calm.At(0, How{}, s);
        const auto mine = p.Put(s);
        Check(body::Apart(mine[pelvis], rest[pelvis]) < 0.005f && std::fabs(mine[foot].z - rest[foot].z) < 0.02f, "who stands in the file stands on the ground here");
        fit.At(1.0 / 30, How{}, s);
        const auto away = p.Put(s);
        Check(std::hypot(away[pelvis].x, away[pelvis].y) < kFurthest + 0.01f && away[pelvis].y > 0.9f, "nobody is taken far from where the game has them");
        How here;
        here.inPlace = true;
        fit.At(1.0 / 30, here, s);
        const auto put = p.Put(s);
        Check(std::hypot(put[pelvis].x, put[pelvis].y) < 0.01f, "or to no side at all");
    }
    {
        // Names that are not known for the back: the rest of the body goes on.
        const Person p;
        const Film film = Dance(Film::Mixamo, 5);
        std::string text = film.Text();
        for (size_t at; (at = text.find("Spine")) != std::string::npos;) text.replace(at, 5, "Trunk");
        const auto m = Motion::Read(text, why);
        bool good = m && m->Back().empty();
        for (const auto only : {Only::Whole, Only::Upper, Only::Arms}) {
            Fit fit;
            body::Shown s;
            good = good && (why = fit.Set(m, p.frame, p.where, only)).empty();
            if (good) fit.At(0.3, How{}, s);
            good = good && !s.joints.empty();
        }
        Check(good, "a file whose back is not known is played too " + why);
    }
    {
        // It looks to one side at the beginning: on the body of the game it looks ahead, unless the file is to be followed.
        const Person p;
        Film film;
        for (int f = 0; f < 3; ++f) film.frames[film.Add()][0] = Round({0, 0, 1}, 1.2);
        const auto m = Motion::Read(film.Text(), why);
        Fit fit;
        fit.Set(m, p.frame, p.where, Only::Whole);
        body::Shown s;
        fit.At(0, How{}, s);
        const auto right = [&](const std::vector<Spot>& at) { return Unit(at[p.Bone("SKEL_R_Thigh")] - at[p.Bone("SKEL_L_Thigh")]); };
        Check(right(p.Put(s)).x > 0.999f && std::fabs(fit.Looks() - 1.2) < 0.001, "it begins looking ahead");
        How as;
        as.asIs = true;
        fit.At(0, as, s);
        Check(std::fabs(right(p.Put(s)).y - std::sin(1.2f)) < 0.002f, "or where the file says");
    }
    {
        const Person p;
        const Film film = Dance(Film::Mixamo, 9);
        const auto m = Motion::Read(film.Text(), why);
        Fit upper, arms;
        Check(upper.Set(m, p.frame, p.where, Only::Upper).empty() && arms.Set(m, p.frame, p.where, Only::Arms).empty(), "only a part of the body");
        body::Shown u, a;
        upper.At(0.4, How{}, u);
        arms.At(0.4, How{}, a);
        const auto has = [&](const body::Shown& s, const char* name) { return std::any_of(s.joints.begin(), s.joints.end(), [&](const auto& j) { return j.bone == p.Bone(name); }); };
        Check(u.shifts.empty() && !has(u, "SKEL_ROOT") && !has(u, "SKEL_Pelvis") && !has(u, "SKEL_L_Thigh") && has(u, "SKEL_Spine0") && has(u, "SKEL_Head") && has(u, "SKEL_R_Hand"), "with the upper one the legs are left alone");
        Check(a.shifts.empty() && !has(a, "SKEL_Spine3") && !has(a, "SKEL_Head") && has(a, "SKEL_L_Clavicle") && has(a, "SKEL_R_Hand"), "and with the arms the back too");
        const Turn hips = film.frames[12][0];
        Check(Worst(p, film, film.Placed(12), u, body::Back(hips), false) < 0.5, "the arms go as in the file, counted from the hips");
        Check(!has(u, "SKEL_L_Finger00"), "the fingers are left to the game");
    }
    {
        const Person p;
        const Film film = Dance(Film::Mixamo, 4, 60);
        const auto m = Motion::Read(film.Text(), why);
        Fit fit;
        fit.Set(m, p.frame, p.where, Only::Whole);
        How again;
        again.again = true;
        body::Shown a, b;
        fit.At(m->Length() - 0.001, again, a);
        fit.At(0, again, b);
        double most = 0;
        for (size_t i = 0; i < a.joints.size(); ++i) most = (std::max)(most, static_cast<double>(body::Angle(a.joints[i].turn, b.joints[i].turn)));
        Check(most < 0.02, "one that begins again does not jump: " + F(most));
        body::Shown half, whole;
        fit.At(10.5 * film.step, How{}, half);
        fit.At(10 * film.step, How{}, whole);
        Check(body::Angle(half.joints[5].turn, whole.joints[5].turn) < 0.3f, "between two frames it is between both");
    }
    {
        Person p;
        const Film film = Dance(Film::Mixamo, 2, 5);
        const auto m = Motion::Read(film.Text(), why);
        Fit fit;
        Places none = p.where;
        none[10] = -1;
        Check(fit.Set(m, p.frame, none, Only::Whole).find("SKEL_L_UpperArm") != std::string::npos, "a dog does not dance, and it is said why");
        Frame lying = p.frame;
        lying.turn[0] = Round({1, 0, 0}, 1.5);
        Check(!fit.Set(m, lying, p.where, Only::Whole).empty(), "nor a skeleton that is not as it was thought");
    }
    {
        const std::string good = Dance(Film::Mixamo, 3, 4).Text();
        const auto bad = [&](std::string text, const char* said) { why.clear(); return Motion::Read(text, why) == nullptr && why.find(said) != std::string::npos; };
        const auto with = [&](const std::string& was, const std::string& now) { std::string s = good; const size_t at = s.find(was); if (at != std::string::npos) s.replace(at, was.size(), now); return s; };
        Check(bad("", "HIERARCHY") && bad("{\"a\":1}", "HIERARCHY") && bad("HIERARCHY", "ends before"), "what is not a movement is refused");
        Check(bad(good.substr(0, good.size() - 30), "before its last frame"), "one that is cut");
        Check(bad(with("Frames: 4", "Frames: 4000000000"), "too long") && bad(with("Frames: 4", "Frames: -4"), "how many") && bad(with("Frame Time: 0.033333", "Frame Time: 0"), "how long"), "one with sizes that cannot be");
        Check(bad(with("LeftForeArm", "Banana"), "left forearm") && bad(with("mixamorig:Head", "Lamp"), "") == false, "one without an arm, and one whose head is called otherwise goes on with the neck");
        Check(bad(with("CHANNELS 3", "CHANNELS 9"), "CHANNELS") && bad(with("Zrotation", "Wrotation"), "channel") && bad(with("}", "} }"), ""), "and one with the braces or the channels wrong");
        std::string deep = "HIERARCHY\n";
        for (int i = 0; i < 5000; ++i) deep += (i == 0 ? "ROOT a\n{\n" : "JOINT a\n{\n");
        Check(bad(deep, "too many"), "one that goes on and on");
        std::mt19937 rng(7);
        int alive = 0;
        for (int i = 0; i < 3000; ++i) {
            std::string s = good;
            for (int k = 0; k < 4; ++k) s[rng() % s.size()] = static_cast<char>(rng() % 256);
            if (Motion::Read(s, why)) ++alive;
        }
        Check(alive < 3000, "three thousand broken files do nothing bad");
        Film twin;
        twin.Add({0, 0, NAN});
        Check(Motion::Read(twin.Text(), why) == nullptr, "nowhere is not a place");
    }
    std::printf(g_failed == 0 ? "All good\n" : "%d FAILED\n", g_failed);
    return g_failed == 0 ? 0 : 1;
}
