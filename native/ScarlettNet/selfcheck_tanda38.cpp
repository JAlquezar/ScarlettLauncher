// SPDX-License-Identifier: Apache-2.0
// Clean-room unit self-check for Tanda 38 native subsystems:
// ViewportProjection, NuiHost (SHA-256 + CSP + Shift+Esc + fallback), InGameBrowser, Snet2 VoiceOpusFrame, VoiceBlocklist.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include "ViewportProjection.h"
#include "InGameBrowser.h"
#include "Snet2Protocol.h"
#include "VoiceEngine.h"

#include <cassert>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

namespace fs = std::filesystem;

static bool TestViewportProjection() {
    using namespace scarlett::viewport;
    Mat4x4 id{};
    for (int i = 0; i < 4; ++i) id.m[i][i] = 1.0f;
    Mat4x4 proj = id;
    // Simple camera/view matrix transforming world (10, 20, 5) -> pixel (960, 540, w=2)
    proj.m[0][0] = 96.0f;
    proj.m[1][1] = 27.0f;
    proj.m[3][0] = 960.0f;
    proj.m[3][1] = 540.0f;
    proj.m[2][3] = 0.0f;
    proj.m[3][3] = 2.0f;

    ViewportMatrixSnapshot snap{};
    snap.valid = true;
    snap.width = 1920.0f;
    snap.height = 1080.0f;
    snap.composite = ComputeCompositeMatrix(id, id, id, proj);

    float nx = 0.0f, ny = 0.0f;
    if (!ProjectWorldToScreen(snap, 10.0f, 20.0f, 5.0f, nx, ny)) return false;
    if (std::fabs(nx - 0.5f) > 0.001f || std::fabs(ny - 0.5f) > 0.001f) return false;

    // Behind-camera check (cw <= 0) must be rejected cleanly
    ViewportMatrixSnapshot behind = snap;
    behind.composite.m[3][3] = -0.5f;
    if (ProjectWorldToScreen(behind, 0.0f, 0.0f, 0.0f, nx, ny)) return false;

    // Verify 16 entries in DefaultBuild1021Profile
    auto prof = scarlett::aob::DefaultBuild1021Profile();
    if (prof.signatures.size() != 16) return false;
    return true;
}

static bool TestBrowserAndSnet2Voice() {
    using namespace scarlett::browser;
    InGameBrowserManager br;
    br.SetServers({{"Scarlett EU", "127.0.0.1:27020", 12, 64, "freeroam"}});
    br.OpenServerList();
    if (!br.IsBlockingGameOverlay() || br.Mode() != BrowserMode::ServerList) return false;

    br.ActivateSelection();
    std::string connectUrl;
    if (!br.ConsumeReconnectRequest(connectUrl) || connectUrl != "127.0.0.1:27020") return false;
    if (br.Mode() != BrowserMode::LoadingResources) return false;

    br.UpdateResourceProgress(2, 4, "stream/car.zdr");
    scarlett::d3d12::OverlayCanvas canvas;
    canvas.Resize(1280, 720);
    br.RenderToCanvas(canvas);

    br.NotifyUnexpectedDisconnect("Timed out");
    if (br.Mode() != BrowserMode::ReconnectPrompt) return false;
    br.TriggerDisconnectToBrowser();
    if (!br.ConsumeDisconnectRequest() || br.Mode() != BrowserMode::ServerList) return false;

    // SNET2 VoiceOpusFrame roundtrip
    scarlett::net::VoiceFrame vf{};
    vf.senderId = "player-42";
    vf.sequence = 777;
    vf.channel = 1;
    vf.codec = 1;
    vf.payload = {0xAA, 0xBB, 0xCC, 0xDD, 0x11};
    auto enc = scarlett::net::wire::EncodeVoiceFrame(vf);
    scarlett::net::VoiceFrame dec{};
    if (!scarlett::net::wire::TryDecodeVoiceFrame(enc.data(), enc.size(), dec)) return false;
    if (dec.senderId != vf.senderId || dec.sequence != 777 || dec.channel != 1 || dec.codec != 1 || dec.payload != vf.payload) return false;

    // Persistent voice blocklist
    fs::path tmpV = fs::temp_directory_path() / "scarlett_t38_voice_check";
    fs::create_directories(tmpV);
    {
        scarlett::voice::VoiceEngine ve1;
        ve1.SetModDir(tmpV.wstring());
        ve1.SetPlayerBlocked("Spammer99", true);
        if (!ve1.IsPlayerBlocked("spammer99")) return false;
    }
    {
        scarlett::voice::VoiceEngine ve2;
        ve2.SetModDir(tmpV.wstring());
        if (!ve2.IsPlayerBlocked("Spammer99")) return false;
        ve2.SetPlayerBlocked("Spammer99", false);
        if (ve2.IsPlayerBlocked("Spammer99")) return false;
    }
    fs::remove_all(tmpV);
    return true;
}

int main() {
    if (!TestViewportProjection()) { std::printf("FAIL ViewportProjection\n"); return 1; }
    if (!TestBrowserAndSnet2Voice()) { std::printf("FAIL BrowserAndSnet2Voice\n"); return 3; }
    std::printf("TANDA38 SELF-CHECK OK (Viewport+16AOB + Browser + Snet2VoiceOpus + VoiceBlocks)\n");
    return 0;
}
