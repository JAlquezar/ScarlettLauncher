// SPDX-License-Identifier: Apache-2.0
// Clean-room native Windows WASAPI 3D proximity & radio voice engine for ScarlettNet.asi v2.20.0.
// Uses Windows inbox WASAPI autoconvert (16 kHz mono capture -> 16 kHz stereo mix) + IMA-ADPCM.
#pragma once

#include "GameAbi.h"

#include <audioclient.h>
#include <mmdeviceapi.h>
#include <objbase.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM
#define AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM 0x80000000
#endif
#ifndef AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY
#define AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY 0x08000000
#endif

namespace scarlett::voice {

constexpr int kSampleRate = 16000;
constexpr int kFrameSamples = 320;      // 20 ms @ 16 kHz
constexpr int kRenderChunk = 160;       // 10 ms mix quantum
constexpr size_t kSpeakerRingCap = 4800; // 300 ms max per-speaker jitter buffer

struct SpeakerPos {
    std::string id;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct RemoteSpeakerStream {
    std::deque<int16_t> ring;
    int lastChannel = 0;
    uint32_t lastSeq = 0;
    ULONGLONG lastRxMs = 0;
    bool primed = false;
    bool hasPos = false;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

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

inline int ClampInt(int v, int lo, int hi) {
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
            if (diff < 0) {
                code = 8;
                diff = -diff;
            }
            int mask = 4;
            int tempStep = step;
            for (int bit = 0; bit < 3; ++bit) {
                if (diff >= tempStep) {
                    code |= mask;
                    diff -= tempStep;
                }
                tempStep >>= 1;
                mask >>= 1;
            }
            int vpdiff = step >> 3;
            if (code & 4) vpdiff += step;
            if (code & 2) vpdiff += step >> 1;
            if (code & 1) vpdiff += step >> 2;
            predictor += (code & 8) ? -vpdiff : vpdiff;
            predictor = ClampInt(predictor, -32768, 32767);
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
            predictor += (code & 8) ? -vpdiff : vpdiff;
            predictor = ClampInt(predictor, -32768, 32767);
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

inline int B64Val(char c) {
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
        int a = B64Val(in[i]);
        int b = B64Val(in[i + 1]);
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

}  // namespace detail

class VoiceEngine {
public:
    VoiceEngine() = default;
    ~VoiceEngine() { Stop(); }

    VoiceEngine(const VoiceEngine&) = delete;
    VoiceEngine& operator=(const VoiceEngine&) = delete;

    void Start() {
        if (running_.exchange(true)) return;
        captureThread_ = CreateThread(nullptr, 0, CaptureThreadEntry, this, 0, nullptr);
        renderThread_ = CreateThread(nullptr, 0, RenderThreadEntry, this, 0, nullptr);
    }

    void Stop() {
        if (!running_.exchange(false)) return;
        if (captureThread_) {
            WaitForSingleObject(captureThread_, 1500);
            CloseHandle(captureThread_);
            captureThread_ = nullptr;
        }
        if (renderThread_) {
            WaitForSingleObject(renderThread_, 1500);
            CloseHandle(renderThread_);
            renderThread_ = nullptr;
        }
        std::lock_guard<std::mutex> lock(mu_);
        speakers_.clear();
        outgoingPackets_.clear();
        localTalkChannel_.store(-1);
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

    void SetServerMuted(bool muted) {
        serverMuted_.store(muted);
    }

    void SetInputCaptured(bool captured) {
        inputCaptured_.store(captured);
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
                it->second.x = sp.x;
                it->second.y = sp.y;
                it->second.z = sp.z;
                it->second.hasPos = true;
            }
        }
    }

    void OnVoicePacket(const std::string& payload, ULONGLONG nowMs) {
        // payload: <senderId>|<seq>|<channel>|<b64>
        size_t p1 = payload.find('|');
        size_t p2 = (p1 != std::string::npos) ? payload.find('|', p1 + 1) : std::string::npos;
        size_t p3 = (p2 != std::string::npos) ? payload.find('|', p2 + 1) : std::string::npos;
        if (p1 == std::string::npos || p2 == std::string::npos || p3 == std::string::npos) return;

        std::string senderId = payload.substr(0, p1);
        uint32_t seq = static_cast<uint32_t>(std::strtoul(payload.substr(p1 + 1, p2 - p1 - 1).c_str(), nullptr, 10));
        int channel = static_cast<int>(std::strtol(payload.substr(p2 + 1, p3 - p2 - 1).c_str(), nullptr, 10));
        std::string b64 = payload.substr(p3 + 1);
        if (senderId.empty() || b64.empty()) return;

        std::vector<uint8_t> raw;
        if (!detail::Base64Decode(b64, raw)) return;

        int16_t pcm[kFrameSamples]{};
        int decoded = detail::DecodeAdpcm(raw.data(), static_cast<int>(raw.size()), pcm, kFrameSamples);
        if (decoded <= 0) return;

        std::lock_guard<std::mutex> lock(mu_);
        if (!clientEnabled_ || !serverEnabled_ || senderId == selfId_) return;

        RemoteSpeakerStream& st = speakers_[senderId];
        st.lastChannel = channel;
        st.lastSeq = seq;
        st.lastRxMs = nowMs;
        while (st.ring.size() + static_cast<size_t>(decoded) > kSpeakerRingCap) {
            size_t drop = (std::min)(st.ring.size(), static_cast<size_t>(decoded));
            st.ring.erase(st.ring.begin(), st.ring.begin() + static_cast<ptrdiff_t>(drop));
        }
        st.ring.insert(st.ring.end(), pcm, pcm + decoded);
        if (!st.primed && st.ring.size() >= kFrameSamples) {
            st.primed = true;
        }
    }

    void DrainOutgoingPackets(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (outgoingPackets_.empty()) return;
        out.insert(out.end(), outgoingPackets_.begin(), outgoingPackets_.end());
        outgoingPackets_.clear();
    }

    void DrainLogs(std::vector<std::string>& out) {
        std::lock_guard<std::mutex> lock(mu_);
        if (logs_.empty()) return;
        out.insert(out.end(), logs_.begin(), logs_.end());
        logs_.clear();
    }

    bool IsPeerSpeaking(const std::string& peerId, ULONGLONG nowMs) const {
        if (peerId.empty()) return false;
        std::lock_guard<std::mutex> lock(mu_);
        auto it = speakers_.find(peerId);
        if (it == speakers_.end()) return false;
        return nowMs >= it->second.lastRxMs && (nowMs - it->second.lastRxMs) < 350ULL;
    }

    void GetLocalHudState(
        ULONGLONG nowMs,
        bool& outEnabled,
        bool& outMuted,
        int& outTalkChannel,
        std::string& outKeyLabel) const {
        std::lock_guard<std::mutex> lock(mu_);
        outEnabled = clientEnabled_ && serverEnabled_;
        outMuted = serverMuted_.load();
        int ch = localTalkChannel_.load();
        ULONGLONG exp = localTalkExpiryMs_.load();
        outTalkChannel = (outEnabled && !outMuted && ch >= 0 && nowMs <= exp) ? ch : -1;
        outKeyLabel = pttLabel_;
    }

private:
    mutable std::mutex mu_;
    std::atomic<bool> running_{false};
    std::atomic<bool> serverMuted_{false};
    std::atomic<bool> inputCaptured_{false};
    std::atomic<int> localTalkChannel_{-1};
    std::atomic<ULONGLONG> localTalkExpiryMs_{0};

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
    std::vector<std::string> outgoingPackets_;
    std::vector<std::string> logs_;

    HANDLE captureThread_ = nullptr;
    HANDLE renderThread_ = nullptr;

    void PushLog(const std::string& msg) {
        std::lock_guard<std::mutex> lock(mu_);
        if (logs_.size() < 32) logs_.push_back(msg);
    }

    static DWORD WINAPI CaptureThreadEntry(LPVOID param) {
        static_cast<VoiceEngine*>(param)->CaptureLoop();
        return 0;
    }

    static DWORD WINAPI RenderThreadEntry(LPVOID param) {
        static_cast<VoiceEngine*>(param)->RenderLoop();
        return 0;
    }

    void CaptureLoop() {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioCaptureClient* capture = nullptr;

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hr) && enumerator) {
            hr = enumerator->GetDefaultAudioEndpoint(eCapture, eCommunications, &device);
            if (FAILED(hr) || !device) {
                hr = enumerator->GetDefaultAudioEndpoint(eCapture, eConsole, &device);
            }
        }
        if (SUCCEEDED(hr) && device) {
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
        }

        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = 1;
        wfx.nSamplesPerSec = kSampleRate;
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = 2;
        wfx.nAvgBytesPerSec = kSampleRate * 2;

        if (SUCCEEDED(hr) && client) {
            DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 400000, 0, &wfx, nullptr);
            if (SUCCEEDED(hr)) {
                hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void**>(&capture));
            }
            if (SUCCEEDED(hr) && capture) {
                hr = client->Start();
            }
        }

        if (FAILED(hr) || !capture) {
            PushLog("ScarlettVoice WASAPI capture unavailable (mic not ready); RX-only mode");
            if (capture) capture->Release();
            if (client) client->Release();
            if (device) device->Release();
            if (enumerator) enumerator->Release();
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return;
        }

        PushLog("ScarlettVoice WASAPI capture started (16 kHz mono -> IMA-ADPCM)");
        std::vector<int16_t> accum;
        accum.reserve(kFrameSamples * 2);
        ULONGLONG openMicHoldUntilMs = 0;

        while (running_.load()) {
            UINT32 packetFrames = 0;
            if (FAILED(capture->GetNextPacketSize(&packetFrames))) break;
            if (packetFrames == 0) {
                Sleep(6);
                continue;
            }

            while (packetFrames > 0 && running_.load()) {
                BYTE* data = nullptr;
                UINT32 framesAvail = 0;
                DWORD bufFlags = 0;
                if (FAILED(capture->GetBuffer(&data, &framesAvail, &bufFlags, nullptr, nullptr))) break;

                if (framesAvail > 0) {
                    if ((bufFlags & AUDCLNT_BUFFERFLAGS_SILENT) != 0 || !data) {
                        accum.insert(accum.end(), framesAvail, 0);
                    } else {
                        const int16_t* samples = reinterpret_cast<const int16_t*>(data);
                        accum.insert(accum.end(), samples, samples + framesAvail);
                    }
                }
                capture->ReleaseBuffer(framesAvail);

                while (accum.size() >= kFrameSamples) {
                    ProcessCapturedFrame(accum.data(), openMicHoldUntilMs);
                    accum.erase(accum.begin(), accum.begin() + kFrameSamples);
                }

                if (FAILED(capture->GetNextPacketSize(&packetFrames))) break;
            }
        }

        client->Stop();
        capture->Release();
        client->Release();
        device->Release();
        enumerator->Release();
        if (SUCCEEDED(hrCo)) CoUninitialize();
    }

    void ProcessCapturedFrame(const int16_t* pcm320, ULONGLONG& openMicHoldUntilMs) {
        if (serverMuted_.load() || inputCaptured_.load()) {
            localTalkChannel_.store(-1);
            return;
        }

        bool enabled = false;
        bool ptt = true;
        int vkPtt = 0;
        int vkRadio = 0;
        std::string selfId;
        {
            std::lock_guard<std::mutex> lock(mu_);
            enabled = clientEnabled_ && serverEnabled_;
            ptt = pushToTalk_;
            vkPtt = vkPtt_;
            vkRadio = vkRadio_;
            selfId = selfId_;
        }
        if (!enabled || selfId.empty()) {
            localTalkChannel_.store(-1);
            return;
        }

        bool radioDown = (vkRadio != 0) && ((GetAsyncKeyState(vkRadio) & 0x8000) != 0);
        bool pttDown = (vkPtt != 0) && ((GetAsyncKeyState(vkPtt) & 0x8000) != 0);
        ULONGLONG now = GetTickCount64();

        int channel = -1;
        if (radioDown) {
            channel = 1;
        } else if (ptt) {
            if (pttDown) channel = 0;
        } else {
            int64_t sqSum = 0;
            for (int i = 0; i < kFrameSamples; ++i) {
                int64_t s = pcm320[i];
                sqSum += s * s;
            }
            double rms = std::sqrt(static_cast<double>(sqSum) / kFrameSamples);
            if (rms >= 240.0) {
                openMicHoldUntilMs = now + 260ULL;
            }
            if (now <= openMicHoldUntilMs) {
                channel = 0;
            }
        }

        if (channel < 0) {
            localTalkChannel_.store(-1);
            return;
        }

        localTalkChannel_.store(channel);
        localTalkExpiryMs_.store(now + 180ULL);

        uint8_t adpcm[4 + kFrameSamples / 2]{};
        int adpcmLen = detail::EncodeAdpcm(pcm320, kFrameSamples, adpcm);
        if (adpcmLen <= 0) return;
        std::string b64 = detail::Base64Encode(adpcm, static_cast<size_t>(adpcmLen));

        std::lock_guard<std::mutex> lock(mu_);
        uint32_t seq = ++txSeq_;
        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "VOICE:%s|%u|%d|", selfId.c_str(), seq, channel);
        if (outgoingPackets_.size() < 16) {
            outgoingPackets_.push_back(std::string(hdr) + b64);
        }
    }

    void RenderLoop() {
        HRESULT hrCo = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* device = nullptr;
        IAudioClient* client = nullptr;
        IAudioRenderClient* render = nullptr;

        HRESULT hr = CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator));
        if (SUCCEEDED(hr) && enumerator) {
            hr = enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &device);
        }
        if (SUCCEEDED(hr) && device) {
            hr = device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, reinterpret_cast<void**>(&client));
        }

        WAVEFORMATEX wfx{};
        wfx.wFormatTag = WAVE_FORMAT_PCM;
        wfx.nChannels = 2;
        wfx.nSamplesPerSec = kSampleRate;
        wfx.wBitsPerSample = 16;
        wfx.nBlockAlign = 4;
        wfx.nAvgBytesPerSec = kSampleRate * 4;

        UINT32 bufFrames = 0;
        if (SUCCEEDED(hr) && client) {
            DWORD flags = AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
            hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 600000, 0, &wfx, nullptr);
            if (SUCCEEDED(hr)) hr = client->GetBufferSize(&bufFrames);
            if (SUCCEEDED(hr)) hr = client->GetService(__uuidof(IAudioRenderClient), reinterpret_cast<void**>(&render));
            if (SUCCEEDED(hr) && render) hr = client->Start();
        }

        if (FAILED(hr) || !render || bufFrames == 0) {
            PushLog("ScarlettVoice WASAPI render unavailable");
            if (render) render->Release();
            if (client) client->Release();
            if (device) device->Release();
            if (enumerator) enumerator->Release();
            if (SUCCEEDED(hrCo)) CoUninitialize();
            return;
        }

        PushLog("ScarlettVoice WASAPI 3D spatial render started (16 kHz stereo)");
        std::vector<int32_t> mixL(kRenderChunk, 0);
        std::vector<int32_t> mixR(kRenderChunk, 0);

        while (running_.load()) {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding))) break;
            UINT32 avail = (bufFrames > padding) ? (bufFrames - padding) : 0;
            if (padding > 512 || avail < kRenderChunk) {
                Sleep(6);
                continue;
            }

            std::fill(mixL.begin(), mixL.end(), 0);
            std::fill(mixR.begin(), mixR.end(), 0);
            bool anyMixed = MixChunk(mixL.data(), mixR.data(), kRenderChunk);

            BYTE* outBytes = nullptr;
            if (FAILED(render->GetBuffer(kRenderChunk, &outBytes))) break;
            if (anyMixed && outBytes) {
                int16_t* dst = reinterpret_cast<int16_t*>(outBytes);
                for (int i = 0; i < kRenderChunk; ++i) {
                    dst[i * 2] = static_cast<int16_t>(detail::ClampInt(mixL[i], -32768, 32767));
                    dst[i * 2 + 1] = static_cast<int16_t>(detail::ClampInt(mixR[i], -32768, 32767));
                }
                render->ReleaseBuffer(kRenderChunk, 0);
            } else {
                render->ReleaseBuffer(kRenderChunk, AUDCLNT_BUFFERFLAGS_SILENT);
            }
        }

        client->Stop();
        render->Release();
        client->Release();
        device->Release();
        enumerator->Release();
        if (SUCCEEDED(hrCo)) CoUninitialize();
    }

    bool MixChunk(int32_t* mixL, int32_t* mixR, int count) {
        ULONGLONG now = GetTickCount64();
        std::lock_guard<std::mutex> lock(mu_);
        if (!clientEnabled_ || !serverEnabled_) {
            speakers_.clear();
            return false;
        }

        float effRange = (std::min)(clientRangeMeters_, serverRangeMeters_);
        float rightX = std::cos(camYawRad_);
        float rightY = std::sin(camYawRad_);
        bool any = false;

        for (auto it = speakers_.begin(); it != speakers_.end();) {
            RemoteSpeakerStream& st = it->second;
            if (st.ring.empty()) {
                if (now >= st.lastRxMs && (now - st.lastRxMs) > 5000ULL) {
                    it = speakers_.erase(it);
                    continue;
                }
                st.primed = false;
                ++it;
                continue;
            }
            if (!st.primed) {
                ++it;
                continue;
            }

            float gainL = volumeGain_ * 0.85f;
            float gainR = volumeGain_ * 0.85f;
            if (st.lastChannel == 0 && st.hasPos) {
                float dx = st.x - listenerPos_.x;
                float dy = st.y - listenerPos_.y;
                float dz = st.z - listenerPos_.z;
                float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
                if (dist >= effRange) {
                    size_t drop = (std::min)(st.ring.size(), static_cast<size_t>(count));
                    st.ring.erase(st.ring.begin(), st.ring.begin() + static_cast<ptrdiff_t>(drop));
                    ++it;
                    continue;
                }
                float atten = 1.0f;
                if (dist > 3.0f && effRange > 3.5f) {
                    float t = (dist - 3.0f) / (effRange - 3.0f);
                    float inv = 1.0f - (std::max)(0.0f, (std::min)(1.0f, t));
                    atten = inv * inv;
                }
                float pan = 0.0f;
                if (dist > 0.5f) {
                    pan = (dx * rightX + dy * rightY) / dist;
                    pan = (std::max)(-1.0f, (std::min)(1.0f, pan));
                }
                gainL = volumeGain_ * atten * (std::max)(0.25f, 1.0f - 0.70f * (std::max)(0.0f, pan));
                gainR = volumeGain_ * atten * (std::max)(0.25f, 1.0f - 0.70f * (std::max)(0.0f, -pan));
            }

            size_t avail = (std::min)(st.ring.size(), static_cast<size_t>(count));
            for (size_t i = 0; i < avail; ++i) {
                float s = static_cast<float>(st.ring[i]);
                mixL[i] += static_cast<int32_t>(s * gainL);
                mixR[i] += static_cast<int32_t>(s * gainR);
            }
            st.ring.erase(st.ring.begin(), st.ring.begin() + static_cast<ptrdiff_t>(avail));
            if (st.ring.empty()) st.primed = false;
            any = true;
            ++it;
        }
        return any;
    }
};

}  // namespace scarlett::voice
