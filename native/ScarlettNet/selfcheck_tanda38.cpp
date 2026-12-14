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
#include "NuiHost.h"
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

static bool TestNuiHostSecurityAndFallback() {
    using namespace scarlett::nui;
    fs::path tmp = fs::temp_directory_path() / "scarlett_t38_nui_check";
    fs::create_directories(tmp);
    fs::path htmlFile = tmp / "index.html";
    const std::string html = "<html><body><h1>Scarlett NUI</h1></body></html>";
    {
        std::ofstream f(htmlFile, std::ios::binary);
        f.write(html.data(), std::streamsize(html.size()));
    }

    std::string sha;
    if (!scarlett::browser::ComputeBufferSha256Hex(reinterpret_cast<const uint8_t*>(html.data()), html.size(), sha)) return false;

    NuiHostManager nui;
    nui.RegisterVirtualAsset("hud/index.html", htmlFile.string(), sha);

    // 1. Valid HTTPS virtual host + valid SHA-256 -> 200 with strict CSP
    auto okResp = nui.ServeRequest("https://scarlett-nui.local/hud/index.html");
    if (okResp.statusCode != 200 || okResp.cspHeader.find("default-src 'none'") == std::string::npos) return false;

    // 2. Reject file://, http://, external origin, and .. path traversal
    if (nui.ServeRequest("file:///C:/Windows/win.ini").statusCode != 403) return false;
    if (nui.ServeRequest("http://scarlett-nui.local/hud/index.html").statusCode != 403) return false;
    if (nui.ServeRequest("https://scarlett-nui.local/hud/../../secret").statusCode != 403) return false;

    // 3. Reject tampered backing file via SHA-256 mismatch (412)
    {
        std::ofstream f(htmlFile, std::ios::binary | std::ios::trunc);
        f << "TAMPERED";
    }
    if (nui.ServeRequest("https://scarlett-nui.local/hud/index.html").statusCode != 412) return false;

    // 4. Focus + Emergency ForceEscapeFocus (Shift+Esc action) + Callback + D3D12 fallback
    nui.SetNuiFocus(true, true);
    nui.SetNuiFocusKeepInput(true);
    if (!nui.HasFocus() || !nui.HasCursor() || !nui.ForceEscapeFocus()) return false;
    if (nui.HasFocus() || nui.HasCursor()) return false;

    bool cbHit = false;
    nui.RegisterNuiCallback("ping", [&](const std::string& body) { cbHit = true; return "{\"pong\":" + body + "}"; });
    std::string cbOut;
    if (!nui.InvokeNuiCallback("ping", "1", cbOut) || !cbHit || cbOut != "{\"pong\":1}") return false;

    nui.SendNuiMessage("{\"type\":\"hud\",\"hp\":95}");
    scarlett::d3d12::OverlayCanvas canvas;
    canvas.Resize(1280, 720);
    nui.RenderFallbackToCanvas(canvas, GetTickCount64());

    fs::remove_all(tmp);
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
    if (!TestNuiHostSecurityAndFallback()) { std::printf("FAIL NuiHostSecurityAndFallback\n"); return 2; }
    if (!TestBrowserAndSnet2Voice()) { std::printf("FAIL BrowserAndSnet2Voice\n"); return 3; }
    std::printf("TANDA38 SELF-CHECK OK (Viewport+16AOB + NUI/CSP/SHA256/ShiftEsc + Browser + Snet2VoiceOpus + VoiceBlocks)\n");
    return 0;
}
