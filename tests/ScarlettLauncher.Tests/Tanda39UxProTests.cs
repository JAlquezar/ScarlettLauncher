using System.IO;
using System.IO.Compression;
using System.Net;
using System.Net.Http;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using Microsoft.Win32;
using ScarlettLauncher.Services;
using ScarlettLauncher.Services.Security;
using Xunit;

namespace ScarlettLauncher.Tests;

public sealed class Tanda39UxProTests
{
    private sealed class StubHttpHandler(Func<HttpRequestMessage, HttpResponseMessage> responder) : HttpMessageHandler
    {
        protected override Task<HttpResponseMessage> SendAsync(HttpRequestMessage request, CancellationToken cancellationToken)
            => Task.FromResult(responder(request));
    }

    [Fact]
    public void ScarlettEd25519_SignVerifyAndRejectTamper()
    {
        (byte[] seed, byte[] pub) = ScarlettEd25519.GenerateKeyPair();
        Assert.Equal(32, seed.Length);
        Assert.Equal(32, pub.Length);
        Assert.Equal(pub, ScarlettEd25519.PublicKeyFromSeed(seed));

        byte[] message = Encoding.UTF8.GetBytes("scarlett-tanda39-manifest-payload");
        byte[] sig = ScarlettEd25519.Sign(seed, message);
        Assert.Equal(64, sig.Length);
        Assert.True(ScarlettEd25519.Verify(pub, message, sig));

        byte[] tamperedMsg = Encoding.UTF8.GetBytes("scarlett-tanda39-manifest-PAYLOAd");
        Assert.False(ScarlettEd25519.Verify(pub, tamperedMsg, sig));

        byte[] tamperedSig = (byte[])sig.Clone();
        tamperedSig[0] ^= 0x55;
        Assert.False(ScarlettEd25519.Verify(pub, message, tamperedSig));
    }

    [Fact]
    public void BinaryDeltaPatch_CreateApplyAndRejectCorruption()
    {
        byte[] baseBin = new byte[4096];
        RandomNumberGenerator.Fill(baseBin);
        byte[] targetBin = (byte[])baseBin.Clone();
        Array.Resize(ref targetBin, 4352);
        for (int i = 512; i < 640; i++) targetBin[i] = (byte)(i & 0xFF);
        for (int i = 4096; i < 4352; i++) targetBin[i] = 0x5A;

        byte[] delta = BinaryDeltaPatch.CreateDelta(baseBin, targetBin);
        Assert.True(delta.Length < targetBin.Length);
        Assert.True(BinaryDeltaPatch.ApplyDeltaVerified(baseBin, delta, out byte[] reconstructed, out string err), err);
        Assert.Equal(targetBin, reconstructed);

        byte[] wrongBase = (byte[])baseBin.Clone();
        wrongBase[10] ^= 0x01;
        Assert.False(BinaryDeltaPatch.ApplyDeltaVerified(wrongBase, delta, out _, out string baseErr));
        Assert.Contains("SHA-256", baseErr, StringComparison.OrdinalIgnoreCase);
    }

    [Fact]
    public async Task SignedUpdateService_VerifiesSignatureAppliesDeltaAndFallsBackOnRateLimit()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"sl-t39-upd-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            (byte[] seed, byte[] pub) = ScarlettEd25519.GenerateKeyPair();
            byte[] v1 = Encoding.UTF8.GetBytes(new string('A', 2048));
            byte[] v2 = Encoding.UTF8.GetBytes(new string('A', 1800) + "SCARLETT_V2_PATCHED" + new string('B', 300));
            byte[] delta = BinaryDeltaPatch.CreateDelta(v1, v2);

            string targetExe = Path.Combine(tmp, "ScarlettLauncher.exe");
            await File.WriteAllBytesAsync(targetExe, v1);

            string targetSha = Convert.ToHexString(SHA256.HashData(v2)).ToLowerInvariant();
            string deltaSha = Convert.ToHexString(SHA256.HashData(delta)).ToLowerInvariant();
            string baseSha = Convert.ToHexString(SHA256.HashData(v1)).ToLowerInvariant();

            var manifest = SignedUpdateService.SignManifest(new SignedUpdateManifest(
                "ScarlettLauncher.exe",
                "v2.4.0",
                targetSha,
                v2.Length,
                "https://hub.example/full.bin",
                "https://hub.example/patch.delta",
                baseSha,
                deltaSha,
                string.Empty,
                string.Empty), seed);

            using var okHttp = new HttpClient(new StubHttpHandler(req =>
            {
                if (req.RequestUri!.AbsolutePath.EndsWith("patch.delta"))
                    return new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent(delta) };
                return new HttpResponseMessage(HttpStatusCode.OK) { Content = new ByteArrayContent(v2) };
            }));

            // Reject invalid signature with a different public key
            (_, byte[] wrongPub) = ScarlettEd25519.GenerateKeyPair();
            await Assert.ThrowsAsync<UnauthorizedAccessException>(() =>
                SignedUpdateService.ApplyVerifiedUpdateAsync(manifest, wrongPub, targetExe, okHttp));

            // Apply verified delta
            SignedUpdateApplyResult deltaRes = await SignedUpdateService.ApplyVerifiedUpdateAsync(manifest, pub, targetExe, okHttp);
            Assert.True(deltaRes.UsedDelta);
            Assert.Equal(targetSha, deltaRes.FinalSha256);
            Assert.Equal(v2, await File.ReadAllBytesAsync(targetExe));

            // Rate-limit fallback: GitHub 403 -> Hub mirror
            using var fallbackHttp = new HttpClient(new StubHttpHandler(req =>
            {
                Assert.Contains("/api/v1/releases/latest", req.RequestUri!.ToString());
                var payload = JsonSerializer.Serialize(new
                {
                    tag = "v2.4.0",
                    title = "Release v2.4.0",
                    body = "Signed mirror",
                    htmlUrl = "https://hub.example/releases/v2.4.0",
                    assets = Array.Empty<object>(),
                });
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent(payload, Encoding.UTF8, "application/json"),
                };
            }));

            ReleaseInfo? rel = await SignedUpdateService.FetchReleaseWithHubFallbackAsync(
                "Jalquezar",
                "ScarlettLauncher",
                "https://hub.example",
                fallbackHttp,
                githubFetcher: _ => throw new HttpRequestException("Rate limit exceeded", null, HttpStatusCode.Forbidden));
            Assert.NotNull(rel);
            Assert.Equal("v2.4.0", rel!.Tag);
        }
        finally
        {
            try { Directory.Delete(tmp, recursive: true); } catch { }
        }
    }

    [Fact]
    public void DeepLinkService_ParsesUriAndRegistersTestSubkey()
    {
        string built = DeepLinkService.BuildConnectUri("http://198.51.100.42:27020", "ROOM99", "Miami RP");
        Assert.True(DeepLinkService.TryParseConnectUri(built, out DeepLinkConnectTarget? target));
        Assert.NotNull(target);
        Assert.Equal("http://198.51.100.42:27020", target!.ServerAddress);
        Assert.Equal("ROOM99", target.RoomCode);
        Assert.Equal("Miami RP", target.ServerName);

        Assert.False(DeepLinkService.TryParseConnectUri("https://example.com/connect?server=1.2.3.4", out _));

        string testSubkey = $@"Software\Classes\scarlett-test-{Guid.NewGuid():N}";
        try
        {
            Assert.True(DeepLinkService.RegisterCurrentUserProtocol(@"C:\Scarlett\ScarlettLauncher.exe", testSubkey));
            using RegistryKey? cmd = Registry.CurrentUser.OpenSubKey($@"{testSubkey}\shell\open\command");
            Assert.Equal("\"C:\\Scarlett\\ScarlettLauncher.exe\" \"%1\"", cmd?.GetValue(null) as string);
        }
        finally
        {
            try { Registry.CurrentUser.DeleteSubKeyTree(testSubkey, throwOnMissingSubKey: false); } catch { }
        }
    }

    [Fact]
    public void CrashBundleAndStreamerPrivacy_RedactsSensitiveTokensAndAddresses()
    {
        Assert.Equal("https://[hidden-host]", StreamerPrivacyService.MaskServerAddress("https://198.51.100.77:27020", true));
        Assert.Equal("AB***", StreamerPrivacyService.MaskRoomCode("AB9912", true));
        Assert.Equal("AB9912", StreamerPrivacyService.MaskRoomCode("AB9912", false));

        string tmp = Path.Combine(Path.GetTempPath(), $"sl-t39-crash-{Guid.NewGuid():N}");
        string installDir = Path.Combine(tmp, "game");
        string modsDir = Path.Combine(installDir, "mods");
        Directory.CreateDirectory(modsDir);
        try
        {
            File.WriteAllText(
                Path.Combine(modsDir, "ScarlettNet.log"),
                "Connecting from C:\\Users\\SecretOperator\\AppData\\Local\\ScarlettLauncher\\config.json to http://203.0.113.99:27020 with session_token=super-secret-xyz and scarlett://connect?server=198.51.100.12");

            File.WriteAllText(Path.Combine(modsDir, "scarlett_net.log"), "ScarlettNet v2.35.0 to 203.0.113.99 with session_token=super-secret-xyz");

            var cfg = new AppConfig
            {
                MasterServerUrl = "https://203.0.113.10:27020",
                CoopRelayAddress = "203.0.113.99:27019",
                StreamerPrivacyMode = true,
            };
            cfg.Profile.PlayerId = "player-abcdef123456";
            cfg.Profile.Nickname = "LuciaStreamer";

            string zipPath = Path.Combine(tmp, "bundle.zip");
            CrashBundleResult result = CrashBundleService.ExportRedactedBundle(cfg, installDir, zipPath);
            Assert.True(result.Ok, result.Message);
            Assert.True(result.IncludedFileCount >= 3);

            using ZipArchive archive = ZipFile.OpenRead(zipPath);
            using var cfgReader = new StreamReader(archive.GetEntry("config-redacted.json")!.Open());
            string cfgText = cfgReader.ReadToEnd();
            Assert.DoesNotContain("203.0.113.99", cfgText);
            Assert.DoesNotContain("203.0.113.10", cfgText);

            using var logReader = new StreamReader(archive.GetEntry("ScarlettNet.redacted.log")!.Open());
            string logText = logReader.ReadToEnd();
            Assert.DoesNotContain("203.0.113.99", logText);
            Assert.DoesNotContain("super-secret-xyz", logText);
            Assert.DoesNotContain("198.51.100.12", logText);
            Assert.DoesNotContain("SecretOperator", logText);
            using var realReader = new StreamReader(archive.GetEntry("scarlett_net.redacted.log")!.Open()); // the name that the plugin writes
            string realText = realReader.ReadToEnd();
            Assert.Contains("v2.35.0", realText);
            Assert.DoesNotContain("203.0.113.99", realText);
            Assert.DoesNotContain("super-secret-xyz", realText);
        }
        finally
        {
            try { Directory.Delete(tmp, recursive: true); } catch { }
        }
    }

    [Fact]
    public async Task IdentityBackupAndWhitelistClient_WorkEndToEnd()
    {
        string tmp = Path.Combine(Path.GetTempPath(), $"sl-t39-id-{Guid.NewGuid():N}");
        Directory.CreateDirectory(tmp);
        try
        {
            string keyFile = Path.Combine(tmp, "identity.json");
            string backupFile = Path.Combine(tmp, "backup.scid.json");
            Assert.True(IdentityBackupService.ExportIdentityBackup(keyFile, backupFile, "player-main-01", "JasonV"));

            string restoredKeyFile = Path.Combine(tmp, "restored.json");
            IdentityRestoreResult okRes = IdentityBackupService.RestoreIdentityBackup(backupFile, restoredKeyFile);
            Assert.True(okRes.Ok, okRes.Message);
            Assert.Equal("player-main-01", okRes.PlayerId);
            Assert.Equal("JasonV", okRes.Nickname);
            // It is the same player afterwards, and still is the next time.
            byte[] original = ScarlettEd25519.LoadOrCreateIdentity(keyFile).PublicKey;
            Assert.Equal(original, ScarlettEd25519.LoadOrCreateIdentity(restoredKeyFile).PublicKey);
            Assert.Equal(original, ScarlettEd25519.LoadOrCreateIdentity(restoredKeyFile).PublicKey);
            // Files that older versions restored.
            string older = Path.Combine(tmp, "older.json");
            await File.WriteAllTextAsync(older, JsonSerializer.Serialize(new { SeedBase64 = Convert.ToBase64String(ScarlettEd25519.LoadOrCreateIdentity(keyFile).Seed) }));
            Assert.Equal(original, ScarlettEd25519.LoadOrCreateIdentity(older).PublicKey);
            // What is not understood is kept.
            string strange = Path.Combine(tmp, "strange.json");
            await File.WriteAllTextAsync(strange, "something else");
            ScarlettEd25519.LoadOrCreateIdentity(strange);
            Assert.Equal("something else", await File.ReadAllTextAsync(Assert.Single(Directory.GetFiles(tmp, "strange.json.unknown-*"))));

            // Tampering invalidates self-signature
            string tamperedJson = (await File.ReadAllTextAsync(backupFile)).Replace("JasonV", "Spoofed");
            string tamperedFile = Path.Combine(tmp, "tampered.scid.json");
            await File.WriteAllTextAsync(tamperedFile, tamperedJson);
            IdentityRestoreResult badRes = IdentityBackupService.RestoreIdentityBackup(tamperedFile, restoredKeyFile);
            Assert.False(badRes.Ok);

            // Whitelist client HTTP mock
            using var wlHttp = new HttpClient(new StubHttpHandler(req =>
            {
                string body = JsonSerializer.Serialize(new WhitelistRequestStatusPayload(
                    Ok: true,
                    Whitelisted: false,
                    Status: "pending",
                    WhitelistEnabled: true,
                    Request: new WhitelistRequestRecordPayload(
                        "req-42", "player-main-01", "JasonV", "", "Test", "pending", "", "", DateTimeOffset.UtcNow, null)));
                return new HttpResponseMessage(HttpStatusCode.OK)
                {
                    Content = new StringContent(body, Encoding.UTF8, "application/json"),
                };
            }));

            WhitelistRequestStatusPayload? wl = await ScarlettServerClient.SubmitWhitelistRequestAsync(
                "http://localhost:27020", "player-main-01", "JasonV", "Test", null, CancellationToken.None, wlHttp);
            Assert.NotNull(wl);
            Assert.True(wl!.Ok);
            Assert.Equal("pending", wl.Status);
            Assert.Equal("req-42", wl.Request?.Id);
        }
        finally
        {
            try { Directory.Delete(tmp, recursive: true); } catch { }
        }
    }
}
