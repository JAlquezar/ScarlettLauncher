// SPDX-License-Identifier: Apache-2.0
// The steering wheel, all together: which one there is, what the game receives of it, its motor, and what the panel shows and changes.
// Everything that can wait for a cable happens in a thread of its own. The one of the game only leaves what its car does, and takes the
// last thing that the hands did. Only while the player drives: on foot, in a menu or writing in the chat, the wheel is nobody's.
// The wheels themselves are behind Port: WheelPort.h has the ones of Windows, and selfcheck_wheel.cpp invents its own.
#pragma once

#include "NativeI18n.h"
#include "PanelText.h"
#include "WheelForce.h"
#include "WheelGuide.h"
#include "WheelHand.h"
#include "WheelSetup.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace scarlett::wheel {

class Port {
public:
    virtual ~Port() = default;
    /// @returns whether there are others than the last time. Then they are all in `all`
    virtual bool Look(std::vector<Device>& all) = 0;
    virtual bool Read(const std::string& id, Reading& out) = 0;  // false: it is not there any more
    /// The motor for us alone, or back to how it was.
    virtual bool Take(const std::string& id, bool ours) = 0;
    /// It lasts a quarter of a second: a motor of which nobody says anything more stops by itself.
    /// @param damp 0 to 1, how hard it is to move
    virtual bool Push(const std::string& id, float force, float damp) = 0;
    virtual bool InFront() = 0;  // the game has the screen
    virtual void TakeLines(std::vector<std::string>&) {}
};

class Desk {
public:
    static constexpr uint64_t kGameMs = 250;     // without a word of the game for that long, nobody drives
    static constexpr uint64_t kHandsMs = 200;    // the same with what the hands did
    static constexpr uint64_t kLookMs = 3000, kShowMs = 1500, kKeepMs = 4000;
    static constexpr int kTests = 10;            // times that the way of the motor is looked for with a player who has the hands on it

    struct Plugin {
        std::function<std::string()> load;
        std::function<void(const std::string&)> save;
        std::function<pads::Holds()> holds;                  // what is not for the game now
        std::function<void(const std::string&)> tell;        // on the screen of the player
        std::function<bool()> mayPush;                       // asked once, before the first push
    };

    explicit Desk(Port& port) : port_(port) {}

    /// Before the first turn.
    void Open(Plugin plugin) {
        plugin_ = std::move(plugin);
        setups_ = FromText(plugin_.load ? plugin_.load() : std::string());
    }

    // ---- The thread of the game.

    /// @returns whether there is a wheel for which it is worth asking about the car
    bool Wants() const { return there_.load(std::memory_order_relaxed); }
    void Tell(const Drive& d) { std::lock_guard<std::mutex> lock(mu_); drive_ = d; }
    /// The gamepads of this moment, with the wheel in them.
    /// @returns whether the wheel had something to say
    bool Into(uint64_t now, const pads::Holds& h, const Deaf& deaf, pads::GameState& s, bool& pause) {
        Hands hands;
        {
            std::lock_guard<std::mutex> lock(mu_);
            asks_ += 1;
            if (!live_ || h.menu || h.page || now > handsMs_ + kHandsMs || now > drive_.ms + kGameMs) return false;
            hands = hands_;
        }
        if (h.phone) hands.buttons &= ~pads::PadFilter::kPhone;
        if (h.noPause && (hands.buttons & pads::kMenu) != 0) { hands.buttons &= ~pads::kMenu; pause = true; }
        Mix(hands, deaf, s);
        return true;
    }

    /// Whether its handbrake is pulled while it drives. It is for the other players: the rest they see in the car.
    bool Brakes(uint64_t now) {
        std::lock_guard<std::mutex> lock(mu_);
        return live_ && now <= handsMs_ + kHandsMs && now <= drive_.ms + kGameMs && (hands_.buttons & pads::kR1) != 0;
    }

    // ---- Any thread.

    /// What the panel asks for: "degrees", "force"... with a number, "guide" and "buttons" to begin, "skip", "cancel" and "forget".
    void Order(const std::string& what, const std::string& value) { std::lock_guard<std::mutex> lock(mu_); if (orders_.size() < 32) orders_.push_back({what, value}); }
    /// For the panel, while it is open. Nothing when there is no wheel.
    std::string State(uint64_t now) { std::lock_guard<std::mutex> lock(mu_); shownMs_ = now; return state_; }
    std::string Moves() { std::lock_guard<std::mutex> lock(mu_); return moves_; }
    /// What /wheel says.
    struct Now { bool there = false, ready = false, motor = false; std::string name; int force = 0; };
    Now About() { std::lock_guard<std::mutex> lock(mu_); return about_; }
    void TakeLines(std::vector<std::string>& out) { std::lock_guard<std::mutex> lock(mu_); out.insert(out.end(), lines_.begin(), lines_.end()); lines_.clear(); }

    // ---- Its thread.

    /// @returns milliseconds until the next one
    uint32_t Turn(uint64_t now) {
        std::vector<Asking> orders;
        Drive drive;
        bool shown = false;
        {
            std::lock_guard<std::mutex> lock(mu_);
            orders.swap(orders_);
            drive = drive_;
            shown = shownMs_ != 0 && now - shownMs_ < kShowMs;
        }
        const float seconds = lastMs_ == 0 ? 0.0f : float(now - lastMs_) / 1000.0f;
        lastMs_ = now;
        if (now >= nextLookMs_) { nextLookMs_ = now + kLookMs; if (port_.Look(devices_)) Found(); Hear(); }
        for (const Asking& o : orders) Obey(o);
        if (mine_ < 0) { Publish(now, false, shown); return 500; }

        // With the panel closed nobody follows the guide.
        if (guide_.On() && !shown) { guide_.Cancel(); Say("the guide was left without an end"); }
        ReadAll(guide_.On() || shown);

        const pads::Holds h = plugin_.holds ? plugin_.holds() : pads::Holds{};
        const bool fresh = drive.ms != 0 && now <= drive.ms + kGameMs, front = port_.InFront();
        if (fresh && drive.driving && !greeted_) Greet();
        const bool live = setup_.Ready() && whole_ && fresh && drive.driving && !drive.menu && !h.menu && !h.page && front && !guide_.On();
        if (live) { hands_now_ = hand_.Step(setup_, readings_); ++steps_; } else { hands_now_ = Hands{}; hand_.Wait(); }
        if (live && !was_) Began(now);
        if (!live && was_) Ended(now, !fresh ? "the game stopped saying what the car does" : !drive.driving ? "not driving" : !front ? "the game is behind another window" : h.menu || h.page || drive.menu ? "a menu" : "the guide");
        was_ = live;

        float guide = 0;
        if (guide_.On() && front) {
            guide = guide_.Step(now, readings_);
            if (guide_.Now() == Ask::Done) Finish();
        }
        Motor(now, drive, live, guide, seconds);
        Publish(now, live, shown);
        return live || guide_.On() ? 4 : shown ? 15 : 50;
    }

    /// The last thing that the thread does.
    void Close() {
        LetGo();
        guide_.Cancel();
        devices_.clear();
        readings_.clear();
        setup_ = Setup{};
        mine_ = -1;
        was_ = false;
        lastMs_ = nextLookMs_ = 0;
        std::lock_guard<std::mutex> lock(mu_);
        live_ = false; there_ = false; about_ = Now{}; state_.clear(); moves_.clear();
    }

private:
    struct Asking { std::string what, value; };

    const Device* Mine() const { return mine_ < 0 ? nullptr : &devices_[size_t(mine_)]; }

    void Hear() { std::vector<std::string> said; port_.TakeLines(said); for (const std::string& s : said) Say(s); }

    void Found() {
        const std::string had = setup_.wheel;
        const bool was = mine_ >= 0;
        mine_ = -1;
        // The one that is already adjusted goes first.
        for (size_t i = 0; i < devices_.size(); ++i) {
            if (!devices_[i].wheel) continue;
            if (mine_ < 0 || (!SetupOf(*Mine()).Ready() && SetupOf(devices_[i]).Ready())) mine_ = int(i);
        }
        readings_.clear();
        hand_.Forget();
        if (mine_ < 0) { if (was) { LetGo(); Say("the wheel is gone"); } setup_ = Setup{}; guide_.Cancel(); return; }
        const Setup next = SetupOf(*Mine());
        if (was && next.wheel == had) return;
        LetGo();
        guide_.Cancel();
        setup_ = next;
        greeted_ = false;
        tests_ = 0;
        off_ = false;
        Say(Mine()->name + " (" + Mine()->id + "): " + (setup_.Ready() ? "it drives" : "nobody has said yet which of its axes is the steering and which ones the pedals: F1 > Settings") +
            (Mine()->motor ? ", with a motor at " + std::to_string(setup_.force) + "%" : ", without a motor"));
    }

    Setup SetupOf(const Device& d) const {
        for (const Setup& s : setups_) if (s.wheel == d.id) return s;
        return Factory(d);
    }
    void Keep() {
        bool have = false;
        for (Setup& s : setups_) if (s.wheel == setup_.wheel) { s = setup_; have = true; }
        if (!have) setups_.push_back(setup_);
        if (plugin_.save) plugin_.save(Text(setups_));
    }

    void Obey(const Asking& o) {
        if (mine_ < 0) return;
        if (o.what == "guide") { LetGo(); guide_.Begin(setup_, Mine()->motor && MayPush()); }
        else if (o.what == "buttons") { if (setup_.Ready()) guide_.BeginButtons(setup_); }
        else if (o.what == "skip") guide_.Skip();
        else if (o.what == "cancel") guide_.Cancel();
        else if (o.what == "forget") {
            guide_.Cancel();
            setups_.erase(std::remove_if(setups_.begin(), setups_.end(), [&](const Setup& s) { return s.wheel == setup_.wheel; }), setups_.end());
            setup_ = Factory(*Mine());
            hand_.Forget();
            tests_ = 0;
            off_ = false;
            if (plugin_.save) plugin_.save(Text(setups_));
        }
        else if (SetNumber(setup_, o.what, std::atoi(o.value.c_str()))) { off_ = false; Keep(); }
    }

    void Finish() {
        setup_ = guide_.Result();
        setup_.wheel = Mine()->id;
        setup_.name = Mine()->name;
        guide_.Cancel();
        hand_.Forget();
        tests_ = 0;
        off_ = false;
        Keep();
        const auto at = [](const Source& s) { return !s.Set() ? std::string("none") : (s.axis >= 0 ? "axis " + std::to_string(s.axis) : "button " + std::to_string(s.button)) + " of " + s.device; };
        Say("adjusted: steering " + at(setup_.turn) + ", accelerator " + at(setup_.gas) + ", brake " + at(setup_.brake) + ", clutch " + at(setup_.clutch) + ", handbrake " + at(setup_.hand) +
            ", motor " + (setup_.push == 0 ? "not known" : setup_.push > 0 ? "as we say" : "the other way round"));
    }

    void ReadAll(bool all) {
        readings_.clear();
        whole_ = true;
        const auto needs = [&](const Device& d) {
            if (all || d.id == setup_.wheel) return true;
            for (const Source* s : {&setup_.turn, &setup_.gas, &setup_.brake, &setup_.clutch, &setup_.hand}) if (s->device == d.id) return true;
            for (const Button& b : setup_.buttons) if (b.device == d.id) return true;
            return false;
        };
        for (const Device& d : devices_) {
            if (!needs(d)) continue;
            Reading r;
            if (port_.Read(d.id, r)) { readings_.emplace_back(d.id, r); continue; }
            nextLookMs_ = (std::min)(nextLookMs_, lastMs_ + 300);
            if (d.id == setup_.wheel) { ++lost_; }
        }
        for (const Source* s : {&setup_.turn, &setup_.gas, &setup_.brake}) if (s->Set() && Of(readings_, s->device) == nullptr) whole_ = false;
    }

    void Greet() {
        greeted_ = true;
        if (!plugin_.tell) return;
        plugin_.tell(setup_.Ready() ? i18n::Tr("Steering wheel ready. F1 > Settings adjusts it", "Volante listo. Se ajusta en F1 > Ajustes")
                                    : i18n::Tr("Your steering wheel needs to be adjusted once: F1 > Settings", "Tu volante necesita ajustarse una vez: F1 > Ajustes"));
    }

    // ---- The motor.

    bool MayPush() {
        if (!asked_) { asked_ = true; may_ = !plugin_.mayPush || plugin_.mayPush(); if (!may_) Say("its motor is not used: the game closed twice with it"); }
        return may_;
    }
    bool HaveMotor(uint64_t now) {
        if (taken_) return true;
        if (now < nextTakeMs_ || !MayPush()) return false;
        nextTakeMs_ = now + 1000;
        taken_ = port_.Take(Mine()->id, true);
        Hear();
        if (!taken_ && ++refused_ == 5) { off_ = true; Say("its motor does not answer: it is left alone"); }
        if (taken_) refused_ = 0;
        return taken_;
    }
    void Give(float force, float damp) {
        if (!taken_) return;
        if (port_.Push(Mine()->id, force, damp)) { most_ = (std::max)(most_, std::fabs(force)); return; }
        ++failed_;
        Hear();
        port_.Take(Mine()->id, false);
        taken_ = false;
    }
    void LetGo() {
        force_.Cut();
        test_.End();
        if (!taken_) return;
        if (!takenId_.empty()) { port_.Push(takenId_, 0, 0); port_.Take(takenId_, false); }
        taken_ = false;
    }

    void Motor(uint64_t now, const Drive& drive, bool live, float guide, float seconds) {
        const bool asked = guide_.On() && guide_.Now() == Ask::Push;
        const bool may = Mine()->motor && !off_ && (asked || (live && setup_.force > 0));
        takenId_ = Mine()->id;
        if (!may) {
            if (taken_ && givenMs_ != 0 && now - givenMs_ > kKeepMs) LetGo();
            else if (taken_ && pushing_) Give(0, 0);
            pushing_ = false;
            force_.Cut();
            test_.End();
            known_ = false;
            return;
        }
        givenMs_ = now;
        if (!HaveMotor(now)) { force_.Cut(); return; }
        pushing_ = true;
        if (asked) { Give(guide, 0); return; }

        const Reading* r = Of(readings_, setup_.turn.device);
        if (r == nullptr) { Give(0, 0); return; }
        const float turn = TurnOf(setup_, *r), place = setup_.turn.At(*r);
        const float rate = known_ && seconds > 0.0005f ? (turn - turn_) / seconds : 0.0f;
        rate_ = known_ ? rate_ + (rate - rate_) * 0.3f : 0.0f;
        turn_ = turn;
        known_ = true;

        // Which way it pushes, the first time and with the car still. It is never guessed: until it is known there is no force.
        if (setup_.push == 0) {
            const bool was = test_.On();
            if (was && std::fabs(drive.speed) > 1.5f) { test_.End(); --tests_; Give(0, 0); return; }
            if (!was && std::fabs(drive.speed) < 0.5f && tests_ < kTests && now >= nextTestMs_) { test_.Begin(now); ++tests_; }
            const float force = test_.Step(now, 0.5f + 0.5f * place);
            if (test_.On()) nextTestMs_ = now + 5000;
            else if (was && test_.Said() != 0) { setup_.push = test_.Said(); Keep(); Say(std::string("its motor pushes ") + (setup_.push > 0 ? "as we say" : "the other way round")); }
            else if (was && tests_ == kTests) Say("which way its motor pushes could not be seen, so it stays still: F1 > Settings looks for it with the hands off");
            Give(force, 0);
            return;
        }
        const float force = force_.Step(drive, turn, rate_, seconds) * float(setup_.force) / 100.0f;
        // A wheel that ends where the steering ends is held there in any long curve.
        if (setup_.lock * 10 < setup_.degrees * 9 && runaway_.Step(now, std::fabs(place), force, drive.speed)) {
            off_ = true;
            Say("WARNING it stayed at its end while the motor pushed: the force is off until it is adjusted again");
            if (plugin_.tell) plugin_.tell(i18n::Tr("The wheel stayed at its end and its force was turned off. Adjust it in F1 > Settings", "El volante se ha quedado en el tope y se ha apagado su fuerza. Aj\xC3\xBAstalo en F1 > Ajustes"));
            LetGo();
            return;
        }
        Give(force * float(setup_.push), 0.2f * float(setup_.force) / 100.0f);
    }

    // ---- What is told.

    void Began(uint64_t now) { beganMs_ = now; steps_ = 0; most_ = 0; hitsWas_ = force_.Hits(); std::lock_guard<std::mutex> lock(mu_); asks_ = 0; }
    void Ended(uint64_t now, const char* why) {
        if (now - beganMs_ < 5000) return;
        uint32_t asks = 0;
        { std::lock_guard<std::mutex> lock(mu_); asks = asks_; }
        char line[256];
        std::snprintf(line, sizeof(line), "it drove %llu s: %u readings, the game asked %u times, force up to %.2f, %u blows, lost %u times, the motor failed %u times. It ended: %s",
                      static_cast<unsigned long long>((now - beganMs_) / 1000), steps_, asks, most_, force_.Hits() - hitsWas_, lost_, failed_, why);
        Say(line);
    }
    void Say(const std::string& line) { std::lock_guard<std::mutex> lock(mu_); if (said_ < 200) { ++said_; lines_.push_back("[wheel] " + line); } }

    void Publish(uint64_t now, bool live, bool shown) {
        std::string state, moves;
        if (shown && mine_ >= 0) {
            state = "{\"name\":" + panel::Quote(Mine()->name) + ",\"ready\":" + (setup_.Ready() ? "true" : "false") + ",\"whole\":" + (whole_ ? "true" : "false") + ",\"motor\":" + (Mine()->motor && (!asked_ || may_) ? "true" : "false") +
                ",\"stopped\":" + (off_ ? "true" : "false");
            for (const Range& r : kRanges) state += ",\"" + std::string(r.name) + "\":" + std::to_string(setup_.*r.value);
            state += ",\"buttons\":" + std::to_string(std::count_if(setup_.buttons.begin(), setup_.buttons.end(), [](const Button& b) { return b.number < kCross; }));
            state += ",\"guide\":" + panel::Quote(NameOf(guide_.Now()));
            if (guide_.Now() == Ask::Button) state += ",\"which\":" + panel::Quote(kAsked[guide_.Which()].name) + ",\"at\":" + std::to_string(guide_.Which() + 1) + ",\"of\":" + std::to_string(kAskedCount);
            if (guide_.On()) state += std::string(",\"skip\":") + (guide_.MaySkip() ? "true" : "false") + ",\"again\":" + (guide_.Again() ? "true" : "false");
            state += "}";
            Hands h;
            if (setup_.Ready() && whole_) h = look_.Step(setup_, readings_);
            char line[160];
            std::snprintf(line, sizeof(line), "{\"turn\":%d,\"gas\":%d,\"brake\":%d,\"clutch\":%d,\"hand\":%d,\"seen\":%d}", int(h.steer * 100), int(h.gas * 100), int(h.brake * 100), int(Plain(setup_.clutch) * 100), Plain(setup_.hand) > 0.5f ? 1 : 0, int(guide_.Seen() * 100));
            moves = line;
        }
        there_.store(mine_ >= 0, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(mu_);
        live_ = live;
        if (live) { hands_ = hands_now_; handsMs_ = now; }
        state_ = std::move(state);
        moves_ = std::move(moves);
        about_ = mine_ < 0 ? Now{} : Now{true, setup_.Ready(), Mine()->motor, Mine()->name, setup_.force};
    }
    float Plain(const Source& s) const { const Reading* r = s.Set() ? Of(readings_, s.device) : nullptr; return r == nullptr ? 0.0f : (std::clamp)(s.At(*r), 0.0f, 1.0f); }

    Port& port_;
    Plugin plugin_;

    // Only its thread.
    std::vector<Device> devices_;
    std::vector<Setup> setups_;
    int mine_ = -1;
    Setup setup_;
    Readings readings_;
    Hand hand_, look_;
    Hands hands_now_;
    Guide guide_;
    Force force_;
    PushTest test_;
    Runaway runaway_;
    std::string takenId_;
    bool whole_ = false, was_ = false, greeted_ = false, asked_ = false, may_ = false, taken_ = false, off_ = false, pushing_ = false, known_ = false;
    int tests_ = 0, refused_ = 0;
    float turn_ = 0, rate_ = 0, most_ = 0;
    uint64_t lastMs_ = 0, nextLookMs_ = 0, nextTakeMs_ = 0, nextTestMs_ = 0, givenMs_ = 0, beganMs_ = 0;
    uint32_t steps_ = 0, lost_ = 0, failed_ = 0, hitsWas_ = 0;

    std::mutex mu_;
    Drive drive_;
    Hands hands_;
    uint64_t handsMs_ = 0, shownMs_ = 0;
    bool live_ = false;
    std::atomic<bool> there_{false};
    uint32_t asks_ = 0;
    int said_ = 0;
    std::vector<Asking> orders_;
    std::vector<std::string> lines_;
    std::string state_, moves_;
    Now about_;
};

}  // namespace scarlett::wheel
