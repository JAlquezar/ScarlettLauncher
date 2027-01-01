// SPDX-License-Identifier: Apache-2.0
// Clean-room native Windows WASAPI 3D proximity & radio voice engine for ScarlettNet.asi v2.26.0.
// Supports libopus 48 kHz binary frames over SNET2 (via dynamic scarlett_opus.dll), legacy
// 16 kHz IMA-ADPCM fallback, IMMNotificationClient WASAPI device recovery, and persistent player blocks.
#pragma once

#include "GameAbi.h"
#include "Snet2Protocol.h"
#include "VoiceChoices.h"
#include "VoiceFiles.h"
#include "VoiceFlow.h"
#include "VoiceManners.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

namespace scarlett::voice {

constexpr int kLegacyRate = 16000;
constexpr int kLegacyFrameSamples = 320;
constexpr int kOpusRate = 48000;
constexpr int kOpusFrameSamples = 960;      // 20 ms @ 48 kHz
constexpr int kOpusRenderChunk = 480;       // 10 ms mix quantum @ 48 kHz
constexpr int kOpusBitrateBps = 28000;

struct SpeakerPos {
    std::string id;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct RemoteSpeakerStream {
    VoiceFlow flow;
    void* opusDec = nullptr;
    Way way = Way::Mouth;
    int step = 0;  // how far that voice goes, as a place in kSteps
    ULONGLONG lastRxMs = 0;
    bool hasPos = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    Wire wire;
};

/// A microphone of this computer, as Windows calls it.
struct Microphone { std::string id, name; bool chosen = false; };

inline int ResolveVoiceKeyVk(const std::string& token, int fallbackVk) {
    if (token.empty()) return fallbackVk;
    std::string u;
    for (char c : token) {
        if (c >= 'a' && c <= 'z') u.push_back(static_cast<char>(c - ('a' - 'A')));
        else if (c != ' ') u.push_back(c);
    }
    if (u == "NONE") return 0;
    if (u.size() == 1 && ((u[0] >= 'A' && u[0] <= 'Z') || (u[0] >= '0' && u[0] <= '9'))) {
        return static_cast<unsigned char>(u[0]);
    }
    if (u.size() >= 2 && u[0] == 'F') {
        int fn = std::atoi(u.c_str() + 1);
        if (fn >= 1 && fn <= 12) return VK_F1 + (fn - 1);
    }
    if (u == "TAB") return VK_TAB;
    if (u == "ALT" || u == "LMENU") return VK_LMENU;
    if (u == "CAPS" || u == "CAPSLOCK") return VK_CAPITAL;
    if (u == "TILDE") return VK_OEM_3;
    return fallbackVk;
}

namespace detail {

constexpr int kImaStepTable[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60,
    66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371,
    408, 449, 494, 544, 598, 658, 724, 796, 876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878,
    2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845,
    8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086,
    29794, 32767
};

constexpr int kImaIndexTable[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

inline int ClampInt(int v, int lo, int hi) noexcept {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
}

inline int EncodeAdpcm(const int16_t* pcm, int count, uint8_t* outBuf) {
    if (!pcm || count <= 0 || !outBuf) return 0;
    int predictor = pcm[0];
    int stepIdx = 0;
    outBuf[0] = static_cast<uint8_t>(predictor & 0xFF);
    outBuf[1] = static_cast<uint8_t>((predictor >> 8) & 0xFF);
    outBuf[2] = static_cast<uint8_t>(stepIdx);
    outBuf[3] = 0;

    int outPos = 4;
    for (int i = 0; i < count; i += 2) {
        uint8_t packed = 0;
        for (int n = 0; n < 2; ++n) {
            int sample = (i + n < count) ? pcm[i + n] : predictor;
            int step = kImaStepTable[stepIdx];
            int diff = sample - predictor;
            int code = 0;
            if (diff < 0) { code = 8; diff = -diff; }
            int mask = 4, tempStep = step;
            for (int bit = 0; bit < 3; ++bit) {
                if (diff >= tempStep) { code |= mask; diff -= tempStep; }
                tempStep >>= 1;
                mask >>= 1;
            }
            int vpdiff = step >> 3;
            if (code & 4) vpdiff += step;
            if (code & 2) vpdiff += step >> 1;
            if (code & 1) vpdiff += step >> 2;
            predictor = ClampInt(predictor + ((code & 8) ? -vpdiff : vpdiff), -32768, 32767);
            stepIdx = ClampInt(stepIdx + kImaIndexTable[code & 15], 0, 88);
            if (n == 0) packed = static_cast<uint8_t>(code & 0x0F);
            else packed |= static_cast<uint8_t>((code & 0x0F) << 4);
        }
        outBuf[outPos++] = packed;
    }
    return outPos;
}

inline int DecodeAdpcm(const uint8_t* inBuf, int inLen, int16_t* outPcm, int maxSamples) {
    if (!inBuf || inLen < 4 || !outPcm || maxSamples <= 0) return 0;
    int predictor = static_cast<int16_t>(
        static_cast<uint16_t>(inBuf[0]) | (static_cast<uint16_t>(inBuf[1]) << 8));
    int stepIdx = ClampInt(inBuf[2], 0, 88);
    int outCount = 0;

    for (int i = 4; i < inLen && outCount < maxSamples; ++i) {
        uint8_t packed = inBuf[i];
        for (int n = 0; n < 2 && outCount < maxSamples; ++n) {
            int code = (n == 0) ? (packed & 0x0F) : ((packed >> 4) & 0x0F);
            int step = kImaStepTable[stepIdx];
            int vpdiff = step >> 3;
            if (code & 4) vpdiff += step;
            if (code & 2) vpdiff += step >> 1;
            if (code & 1) vpdiff += step >> 2;
            predictor = ClampInt(predictor + ((code & 8) ? -vpdiff : vpdiff), -32768, 32767);
            stepIdx = ClampInt(stepIdx + kImaIndexTable[code], 0, 88);
            outPcm[outCount++] = static_cast<int16_t>(predictor);
        }
    }
    return outCount;
}

inline std::string Base64Encode(const uint8_t* data, size_t len) {
    static constexpr char kTab[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((len + 2) / 3) * 4);
    for (size_t i = 0; i < len; i += 3) {
        uint32_t v = static_cast<uint32_t>(data[i]) << 16;
        if (i + 1 < len) v |= static_cast<uint32_t>(data[i + 1]) << 8;
        if (i + 2 < len) v |= static_cast<uint32_t>(data[i + 2]);
        out.push_back(kTab[(v >> 18) & 0x3F]);
        out.push_back(kTab[(v >> 12) & 0x3F]);
        out.push_back((i + 1 < len) ? kTab[(v >> 6) & 0x3F] : '=');
        out.push_back((i + 2 < len) ? kTab[v & 0x3F] : '=');
    }
    return out;
}

inline int B64Val(char c) noexcept {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

inline bool Base64Decode(const std::string& in, std::vector<uint8_t>& out) {
    out.clear();
    if (in.empty() || (in.size() % 4) != 0) return false;
    out.reserve((in.size() / 4) * 3);
    for (size_t i = 0; i < in.size(); i += 4) {
        int a = B64Val(in[i]), b = B64Val(in[i + 1]);
        int c = (in[i + 2] == '=') ? -2 : B64Val(in[i + 2]);
        int d = (in[i + 3] == '=') ? -2 : B64Val(in[i + 3]);
        if (a < 0 || b < 0 || c == -1 || d == -1) return false;
        uint32_t v = (static_cast<uint32_t>(a) << 18) | (static_cast<uint32_t>(b) << 12) |
                     ((c >= 0 ? static_cast<uint32_t>(c) : 0u) << 6) |
                     (d >= 0 ? static_cast<uint32_t>(d) : 0u);
        out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
        if (c >= 0) out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        if (d >= 0) out.push_back(static_cast<uint8_t>(v & 0xFF));
    }
    return true;
}

inline std::string ToLowerId(const std::string& s) {
    std::string out = s;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

class OpusRuntime {
public:
    using FnVer = const char* (*)();
    using FnEncCreate = void* (*)(int32_t, int32_t, int32_t);
    using FnEncDestroy = void (*)(void*);
    using FnEncode = int32_t (*)(void*, const int16_t*, int32_t, uint8_t*, int32_t);
    using FnDecCreate = void* (*)(int32_t, int32_t);
    using FnDecDestroy = void (*)(void*);
    using FnDecode = int32_t (*)(void*, const uint8_t*, int32_t, int16_t*, int32_t, int32_t);
    using FnCleanCreate = void* (*)();
    using FnCleanDestroy = void (*)(void*);
    using FnClean = float (*)(void*, int16_t*, int32_t);

    bool Load(const std::wstring& modDir) {
        if (dll_) return true;
        std::wstring p = modDir.empty() ? L"scarlett_opus.dll" : (modDir + L"\\scarlett_opus.dll");
        dll_ = LoadLibraryW(p.c_str());
        if (!dll_) dll_ = LoadLibraryW(L"scarlett_opus.dll");
        if (!dll_) return false;

        encCreate = reinterpret_cast<FnEncCreate>(GetProcAddress(dll_, "scarlett_opus_encoder_create"));
        encDestroy = reinterpret_cast<FnEncDestroy>(GetProcAddress(dll_, "scarlett_opus_encoder_destroy"));
        encode = reinterpret_cast<FnEncode>(GetProcAddress(dll_, "scarlett_opus_encode"));
        decCreate = reinterpret_cast<FnDecCreate>(GetProcAddress(dll_, "scarlett_opus_decoder_create"));
        decDestroy = reinterpret_cast<FnDecDestroy>(GetProcAddress(dll_, "scarlett_opus_decoder_destroy"));
        decode = reinterpret_cast<FnDecode>(GetProcAddress(dll_, "scarlett_opus_decode"));
        cleanCreate = reinterpret_cast<FnCleanCreate>(GetProcAddress(dll_, "scarlett_clean_create"));
        cleanDestroy = reinterpret_cast<FnCleanDestroy>(GetProcAddress(dll_, "scarlett_clean_destroy"));
        clean = reinterpret_cast<FnClean>(GetProcAddress(dll_, "scarlett_clean_frames"));
        if (!encCreate || !encDestroy || !encode || !decCreate || !decDestroy || !decode) {
            FreeLibrary(dll_);
            dll_ = nullptr;
            return false;
        }
        return true;
    }

    void Unload() {
        if (dll_) { FreeLibrary(dll_); dll_ = nullptr; }
        encCreate = nullptr; encDestroy = nullptr; encode = nullptr;
        decCreate = nullptr; decDestroy = nullptr; decode = nullptr;
        cleanCreate = nullptr; cleanDestroy = nullptr; clean = nullptr;
    }

    bool IsLoaded() const noexcept { return dll_ != nullptr; }

    FnEncCreate encCreate = nullptr;
    FnEncDestroy encDestroy = nullptr;
    FnEncode encode = nullptr;
    FnDecCreate decCreate = nullptr;
    FnDecDestroy decDestroy = nullptr;
    FnDecode decode = nullptr;
    // Not in the library of before: without them the microphone goes as it is.
    FnCleanCreate cleanCreate = nullptr;
    FnCleanDestroy cleanDestroy = nullptr;
    FnClean clean = nullptr;
private:
    HMODULE dll_ = nullptr;
};

// Clean-room COM IMMNotificationClient for automatic WASAPI endpoint recovery on headset swap.
class DeviceChangeNotifier final : public IMMNotificationClient {
public:
    DeviceChangeNotifier(std::atomic<bool>& capInv, std::atomic<bool>& renInv)
        : capInv_(capInv), renInv_(renInv) {}

    ULONG STDMETHODCALLTYPE AddRef() override { return ++ref_; }
    ULONG STDMETHODCALLTYPE Release() override {
        ULONG r = --ref_;
        if (r == 0) delete this;
        return r;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMMNotificationClient)) {
            *ppv = static_cast<IMMNotificationClient*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR, DWORD) override {
        capInv_.store(true);
        renInv_.store(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
    HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override {
        capInv_.store(true);
        renInv_.store(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole, LPCWSTR) override {
        if (flow == eCapture || flow == eAll) capInv_.store(true);
        if (flow == eRender || flow == eAll) renInv_.store(true);
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) override { return S_OK; }

private:
    std::atomic<ULONG> ref_{1};
    std::atomic<bool>& capInv_;
    std::atomic<bool>& renInv_;
};

}  // namespace detail

class VoiceEngine {
public:
    VoiceEngine() = default;
    ~VoiceEngine() { Stop(); }

    VoiceEngine(const VoiceEngine&) = delete;
    VoiceEngine& operator=(const VoiceEngine&) = delete;

    void SetModDir(const std::wstring& modDir) {
        std::lock_guard<std::mutex> lock(mu_);
        modDir_ = modDir;
        opus_.Load(modDir_);
        LoadBlockedPlayersLocked();
        std::string text;
        if (detail::ReadSmallFile(modDir_ + L"\\scarlett_voice.txt", text)) choices_ = VoiceChoices::Read(text);
    }

    /// What else sounds in the same speakers, also without voice: the sounds of the resources. Before Start.
    void SetAlso(std::function<bool(int32_t*, int32_t*, int)> also) { also_ = std::move(also); }
    /// For who else opens Opus. It stays loaded as long as this does.
    const detail::OpusRuntime& Opus() const { return opus_; }

    bool IsOpusActive() const {
        std::lock_guard<std::mutex> lock(mu_);
        return opus_.IsLoaded();
    }

    void Start() {
        if (running_.exchange(true)) return;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (!opus_.IsLoaded() && !modDir_.empty()) opus_.Load(modDir_);
        }
        captureThread_ = CreateThread(nullptr, 0, CaptureThreadEntry, this, 0, nullptr);
        renderThread_ = CreateThread(nullptr, 0, RenderThreadEntry, this, 0, nullptr);
    }

    void Stop() {
        if (!running_.exchange(false)) return;
        if (captureThread_) { WaitForSingleObject(captureThread_, 1500); CloseHandle(captureThread_); captureThread_ = nullptr; }
        if (renderThread_) { WaitForSingleObject(renderThread_, 1500); CloseHandle(renderThread_); renderThread_ = nullptr; }
        std::lock_guard<std::mutex> lock(mu_);
        for (auto& kv : speakers_) {
            if (kv.second.opusDec && opus_.decDestroy) opus_.decDestroy(kv.second.opusDec);
        }
        speakers_.clear();
        outgoingPackets_.clear();
        outgoingVoiceFrames_.clear();
        localTalkChannel_.store(-1);
        if (txOpusEnc_ && opus_.encDestroy) { opus_.encDestroy(txOpusEnc_); txOpusEnc_ = nullptr; }
        if (cleaner_ && opus_.cleanDestroy) { opus_.cleanDestroy(cleaner_); cleaner_ = nullptr; }
    }

    void Configure(
        bool enabled,
        bool pushToTalk,
        const std::string& pttToken,
        const std::string& radioToken,
        int volumePct,
        double rangeMeters,
        const std::string& selfId) {
        std::lock_guard<std::mutex> lock(mu_);
        clientEnabled_ = enabled;
        pushToTalk_ = pushToTalk;
        vkPtt_ = ResolveVoiceKeyVk(pttToken, 'V');
        vkRadio_ = ResolveVoiceKeyVk(radioToken, 'B');
        pttLabel_ = pttToken.empty() ? "V" : pttToken;
        volumeGain_ = (std::max)(0.0f, (std::min)(1.5f, static_cast<float>(volumePct) / 100.0f));
        clientRangeMeters_ = (std::max)(10.0f, (std::min)(120.0f, static_cast<float>(rangeMeters)));
        selfId_ = selfId;
    }

    void SetServerVoiceState(bool serverEnabled, double serverRangeMeters) {
        std::lock_guard<std::mutex> lock(mu_);
        serverEnabled_ = serverEnabled;
        serverRangeMeters_ = (std::max)(10.0f, (std::min)(120.0f, static_cast<float>(serverRangeMeters)));
    }

    /// A resource may shorten how far the others are heard. Zero: it says nothing.
    void SetScriptRange(double meters) { scriptRangeMeters_.store(meters > 0.0 && std::isfinite(meters) ? static_cast<float>(meters) : 1.0e6f); }
    /// How far this player speaks: a whisper, a shout or what a resource says. Zero: the usual of the server.
    void SetTalkRange(double meters) { talkStep_.store(StepFor(meters)); talkMetres_.store(meters > 0.0 && std::isfinite(meters) ? static_cast<float>(meters) : 1.0e6f); }
    double UsualRange() const { std::lock_guard<std::mutex> lock(mu_); return serverRangeMeters_; }
    /// Whether this server understands how far a voice goes. One of before would take a whisper for the radio.
    void SetManners(bool known) { manners_.store(known); }
    /// Without a voice resource in the server nobody talks and nobody is heard.
    void SetWanted(bool wanted) { wanted_.store(wanted); }
    /// From the scripts: who sounds the same from anywhere, or as through a radio.
    struct Tone { float volume = -1.0f; bool radio = false; };
    void SetTones(std::unordered_map<std::string, Tone> tones) { std::lock_guard<std::mutex> lock(mu_); tones_ = std::move(tones); }
    /// A script can close the microphone, and hold the key to speak for a moment. It cannot open what the player turned off.
    void SetGate(bool open) { gate_.store(open); }
    void HoldTalk(ULONGLONG nowMs) { heldUntilMs_.store(nowMs + 150ULL); }
    float MicLevel() const { return micLevel_.load(); }
    /// For a menu that shows how the microphone hears: for a moment it is measured although the keys are of that menu. Nothing is sent.
    void WatchLevel(ULONGLONG nowMs) { watchedUntilMs_.store(nowMs + 500ULL); }
    bool OpenMic() const { std::lock_guard<std::mutex> lock(mu_); return !pushToTalk_; }
    void SetServerMuted(bool muted) { serverMuted_.store(muted); }

    /// The ones that are plugged in. From a thread that may wait: Windows is asked.
    std::vector<Microphone> Microphones() const {
        std::string chosen;
        { std::lock_guard<std::mutex> lock(mu_); chosen = choices_.mic; }
        std::vector<Microphone> all;
        for (const auto& m : detail::ListMicrophones()) all.push_back({m.first, m.second, m.first == chosen});
        return all;
    }
    /// With nothing, the one that Windows has for talking. It changes at once.
    void ChooseMicrophone(const std::string& id) {
        std::lock_guard<std::mutex> lock(mu_);
        choices_.mic = id;
        SaveChoicesLocked();
        captureInvalidated_.store(true);
    }
    /// False when this copy of the library cannot do it.
    bool SetClean(bool on) {
        std::lock_guard<std::mutex> lock(mu_);
        choices_.clean = on;
        SaveChoicesLocked();
        return opus_.clean != nullptr;
    }
    bool Clean() const { std::lock_guard<std::mutex> lock(mu_); return choices_.clean && opus_.clean != nullptr; }
    /// How loud one of the others is, from 0 to 2. It is remembered.
    void SetPlayerVolume(const std::string& playerId, float volume) {
        if (playerId.empty()) return;
        const std::string id = detail::ToLowerId(playerId);
        std::lock_guard<std::mutex> lock(mu_);
        const float before = choices_.VolumeOf(id);
        choices_.SetVolume(id, volume);
        if (choices_.VolumeOf(id) != before) saveMs_ = GetTickCount64() + 1000;  // a slider changes it many times
    }
    float PlayerVolume(const std::string& playerId) const { std::lock_guard<std::mutex> lock(mu_); return choices_.VolumeOf(detail::ToLowerId(playerId)); }
    void SetInputCaptured(bool captured) { inputCaptured_.store(captured); }

    bool SetPlayerBlocked(const std::string& playerId, bool blocked) {
        if (playerId.empty()) return false;
        std::string key = detail::ToLowerId(playerId);
        std::lock_guard<std::mutex> lock(mu_);
        if (blocked) {
            blockedIds_.insert(key);
            auto it = speakers_.find(playerId);
            if (it != speakers_.end()) it->second.flow.Clear();
        } else {
            blockedIds_.erase(key);
        }
        SaveBlockedPlayersLocked();
        return true;
    }

    bool IsPlayerBlocked(const std::string& playerId) const {
        if (playerId.empty()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        return blockedIds_.count(detail::ToLowerId(playerId)) > 0;
    }

    std::vector<std::string> GetBlockedPlayers() const {
        std::lock_guard<std::mutex> lock(mu_);
        std::vector<std::string> list(blockedIds_.begin(), blockedIds_.end());
        std::sort(list.begin(), list.end());
        return list;
    }

    void UpdateSpatialState(
        const scarlett::abi::Vec3& listenerPos,
        float camYawRad,
        const std::vector<SpeakerPos>& speakers) {
        std::lock_guard<std::mutex> lock(mu_);
        listenerPos_ = listenerPos;
        camYawRad_ = camYawRad;
        for (const SpeakerPos& sp : speakers) {
            auto it = speakers_.find(sp.id);
            if (it != speakers_.end()) {
                it->second.x = sp.x; it->second.y = sp.y; it->second.z = sp.z; it->second.hasPos = true;
            }
        }
    }

    void OnSnet2VoiceFrame(const scarlett::net::VoiceFrame& vf, ULONGLONG nowMs) {
        if (vf.senderId.empty() || vf.payload.empty()) return;
        std::lock_guard<std::mutex> lock(mu_);
        if (!clientEnabled_ || !serverEnabled_ || !wanted_.load() || vf.senderId == selfId_) return;
        if (blockedIds_.count(detail::ToLowerId(vf.senderId)) > 0) return;

        if (vf.codec > 1 || (vf.codec == 1 && !opus_.IsLoaded())) return;
        RemoteSpeakerStream& st = speakers_[vf.senderId];
        st.way = WayOf(vf.channel);
        st.step = StepOf(vf.channel);
        st.lastRxMs = nowMs;
        st.flow.Push(vf.sequence, vf.codec, vf.payload, nowMs);
    }

    void OnVoicePacket(const std::string& payload, ULONGLONG nowMs) {
        size_t p1 = payload.find('|');
        size_t p2 = (p1 != std::string::npos) ? payload.find('|', p1 + 1) : std::string::npos;
        size_t p3 = (p2 != std::string::npos) ? payload.find('|', p2 + 1) : std::string::npos;
        if (p1 == std::string::npos || p2 == std::string::npos || p3 == std::string::npos) return;

        scarlett::net::VoiceFrame vf{};
        vf.senderId = payload.substr(0, p1);
        vf.sequence = static_cast<uint32_t>(std::strtoul(payload.substr(p1 + 1, p2 - p1 - 1).c_str(), nullptr, 10));
        vf.channel = static_cast<uint8_t>(std::strtoul(payload.substr(p2 + 1, p3 - p2 - 1).c_str(), nullptr, 10));
        vf.codec = 0;
        if (vf.senderId.empty() || !detail::Base64Decode(payload.substr(p3 + 1), vf.payload)) return;
        OnSnet2VoiceFrame(vf, nowMs);
    }

    void DrainOutgoingVoiceFrames(std::vector<scarlett::net::VoiceFrame>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outgoingVoiceFrames_.empty()) return;
        out.insert(out.end(), std::make_move_iterator(outgoingVoiceFrames_.begin()), std::make_move_iterator(outgoingVoiceFrames_.end()));
        outgoingVoiceFrames_.clear();
    }

    void DrainOutgoingPackets(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outgoingPackets_.empty()) return;
        out.insert(out.end(), outgoingPackets_.begin(), outgoingPackets_.end());
        outgoingPackets_.clear();
    }

    void DrainLogs(std::vector<std::string>& out) {
        std::string text;
        std::wstring path;
        {
            std::lock_guard<std::mutex> lock(mu_);
            if (saveMs_ != 0 && GetTickCount64() >= saveMs_) { saveMs_ = 0; if (!modDir_.empty()) { path = modDir_ + L"\\scarlett_voice.txt"; text = choices_.Text(); } }
        }
        if (!path.empty()) detail::WriteSmallFile(path, text);  // the thread of the game may be waiting for that lock
        std::lock_guard<std::mutex> lock(mu_);
        if (logs_.empty()) return;
        out.insert(out.end(), logs_.begin(), logs_.end());
        logs_.clear();
    }

    /// This player is being sent to somebody in this moment.
    bool TalkingNow(ULONGLONG nowMs) const { return localTalkChannel_.load() >= 0 && nowMs <= localTalkExpiryMs_.load(); }

    bool IsPeerSpeaking(const std::string& peerId, ULONGLONG nowMs) const {
        if (peerId.empty()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        auto it = speakers_.find(peerId);
        if (it == speakers_.end()) return false;
        return nowMs >= it->second.lastRxMs && (nowMs - it->second.lastRxMs) < 350ULL;
    }

    void GetLocalHudState(
        ULONGLONG nowMs, bool& outEnabled, bool& outMuted, int& outTalkChannel, std::string& outKeyLabel) const {
        std::lock_guard<std::mutex> lock(mu_);
        outEnabled = clientEnabled_ && serverEnabled_ && wanted_.load();
        outMuted = serverMuted_.load();
        int ch = localTalkChannel_.load();
        ULONGLONG exp = localTalkExpiryMs_.load();
        outTalkChannel = (outEnabled && !outMuted && ch >= 0 && nowMs <= exp) ? ch : -1;
        outKeyLabel = pttLabel_;
    }

private:
    mutable std::mutex mu_;
    std::atomic<bool> running_{false};
    std::atomic<bool> serverMuted_{false}, wanted_{true};
    std::atomic<float> scriptRangeMeters_{1.0e6f}, talkMetres_{1.0e6f}, micLevel_{0.0f};
    std::atomic<bool> gate_{true};
    std::atomic<ULONGLONG> heldUntilMs_{0};
    std::unordered_map<std::string, Tone> tones_;
    std::atomic<bool> inputCaptured_{false};
    std::atomic<bool> captureInvalidated_{false};
    std::atomic<ULONGLONG> watchedUntilMs_{0};
    std::atomic<bool> renderInvalidated_{false};
    std::atomic<int> localTalkChannel_{-1}, talkStep_{0};
    std::atomic<bool> manners_{false};
    std::atomic<ULONGLONG> localTalkExpiryMs_{0};

    std::wstring modDir_;
    detail::OpusRuntime opus_{};
    std::function<bool(int32_t*, int32_t*, int)> also_;
    void* txOpusEnc_ = nullptr;
    void* cleaner_ = nullptr;  // only of the thread of the microphone, until it stops
    std::vector<int16_t> before_;  // with the microphone always open: the moment before somebody is heard
    VoiceChoices choices_;

    bool clientEnabled_ = true;
    bool serverEnabled_ = true;
    bool pushToTalk_ = true;
    int vkPtt_ = 'V';
    int vkRadio_ = 'B';
    std::string pttLabel_ = "V";
    float volumeGain_ = 0.85f;
    float clientRangeMeters_ = 35.0f;
    float serverRangeMeters_ = 35.0f;
    std::string selfId_;
    uint32_t txSeq_ = 0;

    scarlett::abi::Vec3 listenerPos_{};
    float camYawRad_ = 0.0f;
    std::unordered_map<std::string, RemoteSpeakerStream> speakers_;
    std::unordered_set<std::string> blockedIds_;
    std::vector<std::string> outgoingPackets_;
    std::vector<scarlett::net::VoiceFrame> outgoingVoiceFrames_;
    std::vector<std::string> logs_;

    HANDLE captureThread_ = nullptr;
    HANDLE renderThread_ = nullptr;

    void PushLog(const std::string& msg) {
        std::lock_guard<std::mutex> lock(mu_);
        if (logs_.size() < 32) logs_.push_back(msg);
    }

    /// One frame of a speaker as sound. Without packet, Opus says how it would have gone on; with `fec`, what the one before it said.
    int DecodeLocked(RemoteSpeakerStream& st, const std::vector<uint8_t>* packet, uint8_t codec, bool fec, int16_t* pcm48) {
        if (codec == 1) {
            if (!st.opusDec && packet && opus_.decCreate) st.opusDec = opus_.decCreate(kOpusRate, 1);
            if (!st.opusDec) return 0;
            return opus_.decode(st.opusDec, packet ? packet->data() : nullptr, packet ? int(packet->size()) : 0, pcm48, kOpusFrameSamples, fec ? 1 : 0);
        }
        if (!packet || fec) return 0;
        int16_t pcm16[kLegacyFrameSamples]{};
        const int n16 = detail::DecodeAdpcm(packet->data(), int(packet->size()), pcm16, kLegacyFrameSamples);
        for (int i = 0; i < n16; ++i) {
            const int s0 = pcm16[i], s1 = (i + 1 < n16) ? pcm16[i + 1] : s0;
            pcm48[i * 3] = static_cast<int16_t>(s0);
            pcm48[i * 3 + 1] = static_cast<int16_t>((s0 * 2 + s1) / 3);
            pcm48[i * 3 + 2] = static_cast<int16_t>((s0 + s1 * 2) / 3);
        }
        return n16 * 3;
    }

    void LoadBlockedPlayersLocked() {
        blockedIds_.clear();
        if (modDir_.empty()) return;
        std::string json;
        if (!detail::ReadSmallFile(modDir_ + L"\\scarlett_voice_blocks.json", json)) return;
        size_t i = 0;
        while ((i = json.find('"', i)) != std::string::npos) {
            size_t j = json.find('"', i + 1);
            if (j == std::string::npos) break;
            std::string tok = json.substr(i + 1, j - i - 1);
            if (!tok.empty() && tok != "blocked") blockedIds_.insert(detail::ToLowerId(tok));
            i = j + 1;
        }
    }

    void SaveBlockedPlayersLocked() const {
        if (modDir_.empty()) return;
        std::string json = "{\"blocked\":[";
        bool first = true;
        for (const auto& id : blockedIds_) {
            if (!first) json += ",";
            first = false;
            json += "\"" + id + "\"";
        }
        json += "]}";
        detail::WriteSmallFile(modDir_ + L"\\scarlett_voice_blocks.json", json);
    }

    ULONGLONG saveMs_ = 0;  // when the volumes have to be written. Zero: they are
    void SaveChoicesLocked() const { if (!modDir_.empty()) detail::WriteSmallFile(modDir_ + L"\\scarlett_voice.txt", choices_.Text()); }

    static DWORD WINAPI CaptureThreadEntry(LPVOID param) { static_cast<VoiceEngine*>(param)->CaptureLoop(); return 0; }
    static DWORD WINAPI RenderThreadEntry(LPVOID param) { static_cast<VoiceEngine*>(param)->RenderLoop(); return 0; }

    void CaptureLoop() {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* enumerator = nullptr;
        auto* notifier = new detail::DeviceChangeNotifier(captureInvalidated_, renderInvalidated_);
        HRESULT hrEnum = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hrEnum) && enumerator) enumerator->RegisterEndpointNotificationCallback(notifier);

        while (running_.load()) {
            captureInvalidated_.store(false);
            IMMDevice* device = nullptr;
            IAudioClient* client = nullptr;
            IAudioCaptureClient* capture = nullptr;
            HRESULT hr = E_FAIL;

            if (enumerator) {
                std::wstring chosen;
                { std::lock_guard<std::mutex> lock(mu_); chosen = detail::WideOf(choices_.mic); }
                DWORD state = 0;
                if (!chosen.empty()) hr = enumerator->GetDevice(chosen.c_str(), &device);
                // The chosen one is not plugged in: the one of Windows, until it is.
                if (SUCCEEDED(hr) && device && (FAILED(device->GetState(&state)) || state != DEVICE_STATE_ACTIVE)) { device->Release(); device = nullptr; }
                if (FAILED(hr) || !device) hr = enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &device);
                if (FAILED(hr) || !device) hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
            }
            if (SUCCEEDED(hr) && device) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));

            WAVEFORMATEX wfx{WAVE_FORMAT_PCM, 1, kOpusRate, kOpusRate * 2, 2, 16, 0};
            if (SUCCEEDED(hr) && client) {
                DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 400000, 0, &wfx, nullptr);
                if (SUCCEEDED(hr)) hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
                if (SUCCEEDED(hr) && capture) hr = client->Start();
            }

            if (FAILED(hr) || !capture) {
                if (capture) capture->Release();
                if (client) client->Release();
                if (device) device->Release();
                for (int i = 0; i < 15 && running_.load() && !captureInvalidated_.load(); ++i) Sleep(100);
                continue;
            }

            PushLog(IsOpusActive()
                ? "ScarlettVoice WASAPI capture started (48 kHz -> Opus SNET2)"
                : "ScarlettVoice WASAPI capture started (48 kHz -> ADPCM fallback)");

            std::vector<int16_t> accum;
            accum.reserve(kOpusFrameSamples * 2);
            ULONGLONG openMicHoldUntilMs = 0;

            while (running_.load() && !captureInvalidated_.load()) {
                UINT32 packetFrames = 0;
                if (FAILED(capture->GetNextPacketSize(&packetFrames))) { captureInvalidated_.store(true); break; }
                if (packetFrames == 0) { Sleep(5); continue; }

                while (packetFrames > 0 && running_.load() && !captureInvalidated_.load()) {
                    BYTE* data = nullptr;
                    UINT32 framesAvail = 0;
                    DWORD bufFlags = 0;
                    if (FAILED(capture->GetBuffer(&data, &framesAvail, &bufFlags, nullptr, nullptr))) {
                        captureInvalidated_.store(true);
                        break;
                    }
                    if (framesAvail > 0) {
                        if ((bufFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data) {
                            accum.insert(accum.end(), framesAvail, 0);
                        } else {
                            const int16_t* samples = reinterpret_cast<const int16_t*>(data);
                            accum.insert(accum.end(), samples, samples + framesAvail);
                        }
                    }
                    capture->ReleaseBuffer(framesAvail);
                    while (accum.size() >= kOpusFrameSamples) {
                        ProcessCapturedFrame(accum.data(), openMicHoldUntilMs);
                        accum.erase(accum.begin(), accum.begin() + kOpusFrameSamples);
                    }
                    if (FAILED(capture->GetNextPacketSize(&packetFrames))) { captureInvalidated_.store(true); break; }
                }
            }

            client->Stop();
            capture->Release();
            client->Release();
            device->Release();
            if (running_.load() && captureInvalidated_.load()) {
                PushLog("ScarlettVoice capture device changed/invalidated -> auto-recovering...");
                Sleep(150);
            }
        }

        if (enumerator) { enumerator->UnregisterEndpointNotificationCallback(notifier); enumerator->Release(); }
        notifier->Release();
        if (SUCCEEDED(hrCo)) CoUninitialize();
    }

    /// The keys are only of this game while it is in front: what is written in another window does not open the microphone.
    static bool InFront() {
        DWORD owner = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &owner);
        return owner == GetCurrentProcessId();
    }

    void ProcessCapturedFrame(int16_t* pcm960, ULONGLONG& openMicHoldUntilMs) {
        const bool closed = serverMuted_.load() || inputCaptured_.load() || !gate_.load();
        if (closed && GetTickCount64() >= watchedUntilMs_.load()) { localTalkChannel_.store(-1); micLevel_.store(0.0f); before_.clear(); return; }
        // Also while nobody speaks: that is when it learns how this room sounds.
        float sure = -1.0f;
        if (Clean()) {
            if (cleaner_ == nullptr) cleaner_ = opus_.cleanCreate();
            sure = opus_.clean(cleaner_, pcm960, kOpusFrameSamples);
        }
        double power = 0;
        for (int i = 0; i < kOpusFrameSamples; ++i) power += double(pcm960[i]) * pcm960[i];
        const double loud = std::sqrt(power / kOpusFrameSamples);
        micLevel_.store(static_cast<float>(loud / 32768.0));
        if (closed) { localTalkChannel_.store(-1); before_.clear(); return; }
        bool enabled = false, ptt = true;
        int vkPtt = 0, vkRadio = 0;
        std::string selfId;
        {
            std::lock_guard<std::mutex> lock(mu_);
            enabled = clientEnabled_ && serverEnabled_ && wanted_.load();
            ptt = pushToTalk_; vkPtt = vkPtt_; vkRadio = vkRadio_; selfId = selfId_;
        }
        if (!enabled || selfId.empty()) { localTalkChannel_.store(-1); return; }

        const bool front = InFront();
        bool radioDown = front && (vkRadio != 0) && ((GetAsyncKeyState(vkRadio) & 0x8000) != 0);
        bool pttDown = front && (vkPtt != 0) && ((GetAsyncKeyState(vkPtt) & 0x8000) != 0);
        ULONGLONG now = GetTickCount64();

        int channel = -1;
        if (radioDown) channel = 1;
        else if (now < heldUntilMs_.load()) channel = 0;
        else if (ptt) { if (pttDown) channel = 0; }
        else {
            // With the noise gone it is known whether that is somebody who speaks. Without it, only how loud it is.
            if (sure >= 0.0f ? sure > 0.6f && loud >= 60.0 : loud >= 240.0) openMicHoldUntilMs = now + 300ULL;
            if (now <= openMicHoldUntilMs) channel = 0;
        }
        if (channel < 0) {
            localTalkChannel_.store(-1);
            // The first sound of a word comes before anybody is sure that it is one.
            if (ptt) before_.clear();
            else {
                before_.insert(before_.end(), pcm960, pcm960 + kOpusFrameSamples);
                if (before_.size() > size_t(kOpusFrameSamples) * 3) before_.erase(before_.begin(), before_.begin() + kOpusFrameSamples);
            }
            return;
        }

        localTalkChannel_.store(channel);
        localTalkExpiryMs_.store(now + 180ULL);

        const int step = manners_.load() ? talkStep_.load() : 0;
        const uint8_t manner = MannerByte(channel == 1 ? Way::Radio : Way::Mouth, step);
        std::lock_guard<std::mutex> lock(mu_);
        for (size_t at = 0; at + kOpusFrameSamples <= before_.size(); at += kOpusFrameSamples) SendLocked(before_.data() + at, manner, channel, selfId);
        before_.clear();
        SendLocked(pcm960, manner, channel, selfId);
    }

    void SendLocked(const int16_t* pcm960, uint8_t manner, int channel, const std::string& selfId) {
        uint32_t seq = txSeq_ + 1;

        // 1. SNET2 binary Opus 48 kHz frame when libopus loaded
        if (opus_.IsLoaded()) {
            if (!txOpusEnc_ && opus_.encCreate) txOpusEnc_ = opus_.encCreate(kOpusRate, 1, kOpusBitrateBps);
            if (txOpusEnc_) {
                uint8_t opusBuf[512]{};
                int32_t encLen = opus_.encode(txOpusEnc_, pcm960, kOpusFrameSamples, opusBuf, sizeof(opusBuf));
                // One or two bytes are Opus saying that there is only silence: it is not sent, and it spends no number.
                if (encLen > 0 && encLen <= 2) return;
                if (encLen > 0 && outgoingVoiceFrames_.size() < 24) {
                    scarlett::net::VoiceFrame vf{};
                    vf.senderId = selfId;
                    vf.sequence = seq;
                    vf.channel = manner;
                    vf.codec = 1;
                    vf.payload.assign(opusBuf, opusBuf + encLen);
                    outgoingVoiceFrames_.push_back(std::move(vf));
                }
            }
        }

        txSeq_ = seq;
        // 2. Legacy 16 kHz ADPCM fallback text packet (only drained when SNET2 is in legacy mode)
        int16_t pcm16[kLegacyFrameSamples]{};
        for (int i = 0; i < kLegacyFrameSamples; ++i) pcm16[i] = pcm960[i * 3];
        uint8_t adpcm[4 + kLegacyFrameSamples / 2]{};
        int adpcmLen = detail::EncodeAdpcm(pcm16, kLegacyFrameSamples, adpcm);
        if (adpcmLen > 0 && outgoingPackets_.size() < 16) {
            std::string b64 = detail::Base64Encode(adpcm, size_t(adpcmLen));
            char hdr[96];
            std::snprintf(hdr, sizeof(hdr), "VOICE:%s|%u|%d|", selfId.c_str(), seq, channel);
            outgoingPackets_.push_back(std::string(hdr) + b64);
        }
    }

    void RenderLoop() {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* enumerator = nullptr;
        auto* notifier = new detail::DeviceChangeNotifier(captureInvalidated_, renderInvalidated_);
        HRESULT hrEnum = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hrEnum) && enumerator) enumerator->RegisterEndpointNotificationCallback(notifier);

        while (running_.load()) {
            renderInvalidated_.store(false);
            IMMDevice* device = nullptr;
            IAudioClient* client = nullptr;
            IAudioRenderClient* render = nullptr;
            HRESULT hr = enumerator ? enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device) : E_FAIL;
            if (SUCCEEDED(hr) && device) hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));

            WAVEFORMATEX wfx{WAVE_FORMAT_PCM, 2, kOpusRate, kOpusRate * 4, 4, 16, 0};
            UINT32 bufFrames = 0;
            if (SUCCEEDED(hr) && client) {
                DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 600000, 0, &wfx, nullptr);
                if (SUCCEEDED(hr)) hr = client->GetBufferSize(&bufFrames);
                if (SUCCEEDED(hr)) hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render));
                if (SUCCEEDED(hr) && render) hr = client->Start();
            }

            if (FAILED(hr) || !render || bufFrames == 0) {
                if (render) render->Release();
                if (client) client->Release();
                if (device) device->Release();
                for (int i = 0; i < 15 && running_.load() && !renderInvalidated_.load(); ++i) Sleep(100);
                continue;
            }

            PushLog("ScarlettVoice WASAPI 3D spatial render started (48 kHz stereo)");
            std::vector<int32_t> mixL(kOpusRenderChunk, 0);
            std::vector<int32_t> mixR(kOpusRenderChunk, 0);

            while (running_.load() && !renderInvalidated_.load()) {
                UINT32 padding = 0;
                if (FAILED(client->GetCurrentPadding(&padding))) { renderInvalidated_.store(true); break; }
                UINT32 avail = (bufFrames > padding) ? (bufFrames - padding) : 0;
                if (padding > 1536 || avail < kOpusRenderChunk) { Sleep(5); continue; }

                std::fill(mixL.begin(), mixL.end(), 0);
                std::fill(mixR.begin(), mixR.end(), 0);
                bool anyMixed = MixChunk(mixL.data(), mixR.data(), kOpusRenderChunk);
                if (also_ && also_(mixL.data(), mixR.data(), kOpusRenderChunk)) anyMixed = true;

                BYTE* outBytes = nullptr;
                if (FAILED(render->GetBuffer(kOpusRenderChunk, &outBytes))) { renderInvalidated_.store(true); break; }
                if (anyMixed && outBytes) {
                    int16_t* dst = reinterpret_cast<int16_t*>(outBytes);
                    for (int i = 0; i < kOpusRenderChunk; ++i) {
                        dst[i * 2] = static_cast<int16_t>(detail::ClampInt(mixL[i], -32768, 32767));
                        dst[i * 2 + 1] = static_cast<int16_t>(detail::ClampInt(mixR[i], -32768, 32767));
                    }
                    render->ReleaseBuffer(kOpusRenderChunk, 0);
                } else {
                    render->ReleaseBuffer(kOpusRenderChunk, AUDCLNT_BUFFERFLAGS_SILENT);
                }
            }

            client->Stop();
            render->Release();
            client->Release();
            device->Release();
            if (running_.load() && renderInvalidated_.load()) {
                PushLog("ScarlettVoice render device changed/invalidated -> auto-recovering...");
                Sleep(150);
            }
        }

        if (enumerator) { enumerator->UnregisterEndpointNotificationCallback(notifier); enumerator->Release(); }
        notifier->Release();
        if (SUCCEEDED(hrCo)) CoUninitialize();
    }

public:
    /// What everybody says now, in the two ears. Only the thread of the speakers asks for it, and its self-check.
    bool MixChunk(int32_t* mixL, int32_t* mixR, int count) { return MixChunk(mixL, mixR, count, GetTickCount64()); }
    bool MixChunk(int32_t* mixL, int32_t* mixR, int count, ULONGLONG now) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!clientEnabled_ || !serverEnabled_ || !wanted_.load()) {
            for (auto& kv : speakers_) if (kv.second.opusDec && opus_.decDestroy) opus_.decDestroy(kv.second.opusDec);
            speakers_.clear();
            return false;
        }

        // A player who wants to hear less hears everybody less, also whoever shouts.
        const float usual = serverRangeMeters_, less = (std::min)(1.0f, clientRangeMeters_ / usual);
        // To a server of before nobody says how far they speak: then what a resource says is how far everybody is heard here.
        const float most = manners_.load() ? scriptRangeMeters_.load() : (std::min)(scriptRangeMeters_.load(), talkMetres_.load());
        float rightX = std::cos(camYawRad_), rightY = std::sin(camYawRad_);
        bool any = false;

        for (auto it = speakers_.begin(); it != speakers_.end();) {
            RemoteSpeakerStream& st = it->second;
            if (blockedIds_.count(detail::ToLowerId(it->first)) > 0) {
                st.flow.Clear();
                ++it;
                continue;
            }
            if (st.flow.Empty() && now >= st.lastRxMs && (now - st.lastRxMs) > 5000ULL) {
                if (st.opusDec && opus_.decDestroy) opus_.decDestroy(st.opusDec);
                it = speakers_.erase(it);
                continue;
            }

            float gainL = volumeGain_ * 0.85f, gainR = volumeGain_ * 0.85f;
            const auto toneAt = tones_.find(it->first);
            const Tone tone = toneAt == tones_.end() ? Tone{} : toneAt->second;
            const bool radio = tone.radio || st.way == Way::Radio, phone = !radio && st.way == Way::Call;
            if (tone.volume >= 0.0f) gainL = gainR = volumeGain_ * tone.volume;
            else if (st.way == Way::Mouth && st.hasPos) {
                const float effRange = (std::min)(MetresOf(st.step, usual) * less, most);
                float dx = st.x - listenerPos_.x, dy = st.y - listenerPos_.y, dz = st.z - listenerPos_.z;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist >= effRange) {
                    st.flow.Skip(count, now);
                    ++it;
                    continue;
                }
                float atten = 1.0f;
                const float whole = (std::min)(3.0f, effRange * 0.3f);  // so near it is heard as it is
                if (dist > whole) {
                    float t = (dist - whole) / (effRange - whole);
                    float inv = 1.0f - (std::max)(0.0f, (std::min)(1.0f, t));
                    atten = inv * inv;
                }
                float pan = (dist > 0.5f) ? (std::max)(-1.0f, (std::min)(1.0f, (dx * rightX + dy * rightY) / dist)) : 0.0f;
                gainL = volumeGain_ * atten * (std::max)(0.25f, 1.0f - 0.70f * (std::max)(0.0f, pan));
                gainR = volumeGain_ * atten * (std::max)(0.25f, 1.0f - 0.70f * (std::max)(0.0f, -pan));
            }

            const float own = choices_.VolumeOf(detail::ToLowerId(it->first));
            gainL *= own;
            gainR *= own;

            int16_t said[kOpusRenderChunk]{};
            const int n = (std::min)(count, kOpusRenderChunk);
            const bool sounds = st.flow.Pull(said, n, now, [&](const std::vector<uint8_t>* packet, uint8_t codec, bool fec, int16_t* out) { return DecodeLocked(st, packet, codec, fec, out); });
            if (const bool carrier = radio && st.wire.Carrier(sounds, now); sounds || carrier) {
                for (int i = 0; i < n; ++i) {
                    const float s = radio ? st.wire.Radio(float(said[i]) + st.wire.Hiss()) : phone ? st.wire.Phone(float(said[i])) : float(said[i]);
                    mixL[i] += int32_t(s * gainL);
                    mixR[i] += int32_t(s * gainR);
                }
                any = true;
            }
            ++it;
        }
        return any;
    }
};

}  // namespace scarlett::voice
