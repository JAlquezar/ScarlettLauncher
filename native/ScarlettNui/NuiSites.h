// SPDX-License-Identifier: Apache-2.0
// Which page may see what. Only rules, without WebView2, so that the checks can go through all of them.
// Every resource has its own origin, https://cfx-nui-<resource>/, the one that FiveM uses, so that pages work as they come.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "NuiProtocol.h"
#include "../ScarlettNet/ScriptPackage.h"

#include <cctype>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace scarlett::nui {

constexpr const char* kRootHost = "pages.scarlett.invalid";
constexpr const char* kRootUrl = "https://pages.scarlett.invalid/";
constexpr const char* kSitePrefix = "cfx-nui-";
constexpr const char* kCallPath = "/.scarlett/call/";
constexpr const char* kLogPath = "/.scarlett/log";
constexpr const char* kLinkPath = "/.scarlett/link";

inline std::string LowerOf(std::string s) { for (char& c : s) if (c >= 'A' && c <= 'Z') c = char(c + 32); return s; }

/// The name goes into the name of a host, so it has to be able to be one.
inline bool IsResourceName(const std::string& s) {
    return !s.empty() && s.size() <= 64 && std::all_of(s.begin(), s.end(), [](char c) { return std::isalnum(uint8_t(c)) || c == '-' || c == '_' || c == '.' || c == '+'; });
}

inline std::string OriginOf(const std::string& resource) { return std::string("https://") + kSitePrefix + LowerOf(resource); }

struct Url {
    std::string scheme, host, path, query;  // the scheme and the host in lower case, the path without escapes
    std::string port;
};

inline std::string Unescape(const std::string& s) {
    std::string out;
    const auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; };
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) { out += char(hex(s[i + 1]) * 16 + hex(s[i + 2])); i += 2; }
        else out += s[i];
    }
    return out;
}

inline std::optional<Url> ParseUrl(const std::string& s) {
    const size_t mark = s.find("://");
    if (mark == std::string::npos || mark == 0) return std::nullopt;
    Url u;
    u.scheme = LowerOf(s.substr(0, mark));
    const size_t from = mark + 3, end = s.find_first_of("/?#", from);
    std::string host = LowerOf(s.substr(from, end == std::string::npos ? end : end - from));
    if (host.find('@') != std::string::npos) return std::nullopt;  // a name before the host only serves to deceive
    const size_t colon = host.rfind(':');
    if (colon != std::string::npos && host.find(']', colon) == std::string::npos) { u.port = host.substr(colon + 1); host.resize(colon); }
    u.host = host;
    std::string rest = end == std::string::npos ? "/" : s.substr(end);
    rest = rest.substr(0, rest.find('#'));
    const size_t q = rest.find('?');
    if (q != std::string::npos) { u.query = rest.substr(q + 1); rest.resize(q); }
    u.path = rest.empty() ? "/" : Unescape(rest);
    return u;
}

inline std::string OriginOf(const Url& u) { return u.scheme + "://" + u.host + (u.port.empty() ? "" : ":" + u.port); }

struct Site {
    std::string resource;     // as the server wrote it
    std::string name;         // the same, or with the mark of the loading screen
    std::string page;         // the path of its page, or a whole address when the page lives in another place
    std::string outside;      // the origin of that other place, or nothing
    int layer = 0;
    std::vector<std::string> hosts;  // the places of the internet that its manifest declares
    std::map<std::string, script::PackageFile> files;  // by their path in lower case: Windows does not tell them apart
};

/// What the manifest writes in page_hosts: cdn.example.com, *.example.com, or a whole address. Nothing when it is none of them.
inline std::string HostOf(const std::string& declared) {
    const auto u = ParseUrl(declared.find("://") == std::string::npos ? "https://" + declared : declared);
    return u ? u->host : "";
}
inline bool Declares(const Site& s, const std::string& host) {
    if (!s.outside.empty() && HostOf(s.outside) == host) return true;
    return std::any_of(s.hosts.begin(), s.hosts.end(), [&](const std::string& h) {
        return h == host || (h.size() > 2 && h[0] == '*' && h[1] == '.' && host.size() > h.size() - 1 && host.compare(host.size() - h.size() + 1, h.size() - 1, h, 1, h.size() - 1) == 0);
    });
}

/// <resource>#board1
inline bool IsBoard(const std::string& page) {
    const size_t mark = page.find('#'), size = std::strlen(kBoardMark);
    return mark != std::string::npos && page.size() == mark + size + 1 && page.compare(mark, size, kBoardMark) == 0 && page.back() >= '1' && page.back() <= '9';
}

/// The code of the resource is not for pages: neither what it declares about itself nor what runs in the game.
inline bool IsServable(const script::PackageFile& f) {
    const std::string p = LowerOf(f.path);
    return p != "fxmanifest.lua" && p != "__resource.lua" && p != "scarlett.toml" && !(f.script && p.size() > 4 && p.compare(p.size() - 4, 4, ".lua") == 0);
}

class Sites {
public:
    bool Open(Site s, std::string& why) {
        s.name = s.resource;
        s.resource = ResourceOf(s.name);
        if (s.name != s.resource && s.name != s.resource + kLoadingMark && !IsBoard(s.name)) { why = "a page with an unknown name"; return false; }
        if (!IsResourceName(s.resource)) { why = "this name cannot have a page: letters, numbers, '-', '_', '.' and '+' only"; return false; }
        s.outside.clear();
        if (const auto u = ParseUrl(s.page)) {
            if (u->scheme == "nui" || u->host == kSitePrefix + LowerOf(s.resource)) s.page = u->path;
            else if (u->scheme == "https" || (u->scheme == "http" && (u->host == "localhost" || u->host == "127.0.0.1"))) s.outside = OriginOf(*u);
            else { why = "ui_page has to be a file of the resource or an https address"; return false; }
        }
        if (s.outside.empty()) {
            while (!s.page.empty() && s.page.front() == '/') s.page.erase(0, 1);
            const std::string file = LowerOf(s.page.substr(0, s.page.find_first_of("?#")));
            if (s.files.count(file) == 0) { why = "ui_page '" + s.page + "' is not among the files that the resource sends"; return false; }
        }
        const std::string name = LowerOf(s.name);
        sites_[name] = std::move(s);
        return true;
    }
    void Close(const std::string& name) { sites_.erase(LowerOf(name)); }
    void Clear() { sites_.clear(); }
    size_t Count() const { return sites_.size(); }
    bool AnyDeclares(const std::string& host) const { return std::any_of(sites_.begin(), sites_.end(), [&](const auto& kv) { return Declares(kv.second, host); }); }
    /// The ports of this PC where somebody writes the page of a resource: ui_page 'http://localhost:5173'.
    std::vector<int> LocalPorts() const {
        std::vector<int> out;
        for (const auto& kv : sites_)
            if (const auto u = ParseUrl(kv.second.outside); u && u->scheme == "http") out.push_back(u->port.empty() ? 80 : std::atoi(u->port.c_str()));
        return out;
    }

    const Site* Of(const std::string& name) const { const auto it = sites_.find(LowerOf(name)); return it == sites_.end() ? nullptr : &it->second; }
    Site* Of(const std::string& resource) { return const_cast<Site*>(std::as_const(*this).Of(resource)); }

    const Site* OfHost(const std::string& host) const {
        const size_t n = std::strlen(kSitePrefix);
        return host.compare(0, n, kSitePrefix) == 0 ? OfResource(host.substr(n)) : nullptr;
    }
    /// Its page, or its loading screen while there is nothing else. In the process of the objects, any of its pages: they have the same files.
    const Site* OfResource(const std::string& resource) const {
        if (const Site* s = Of(resource)) return s;
        if (const Site* s = Of(resource + kLoadingMark)) return s;
        const auto it = sites_.lower_bound(LowerOf(resource) + kBoardMark);
        return it != sites_.end() && IsBoard(it->first) && LowerOf(it->second.resource) == LowerOf(resource) ? &it->second : nullptr;
    }
    static bool SameResource(const Site* a, const Site* b) { return a == b || (a && b && LowerOf(a->resource) == LowerOf(b->resource)); }
    /// Whose page an origin is. Nothing when it belongs to nobody.
    const Site* OfOrigin(const std::string& origin) const {
        const auto u = ParseUrl(origin);
        if (!u) return nullptr;
        if (u->scheme == "https" && u->port.empty()) if (const Site* s = OfHost(u->host)) return s;
        for (const auto& kv : sites_) if (!kv.second.outside.empty() && kv.second.outside == OriginOf(*u)) return &kv.second;
        return nullptr;
    }

    std::string UrlOf(const Site& s) const { return s.outside.empty() ? OriginOf(s.resource) + "/" + s.page : s.page; }

    /// The page of a resource stays in its place: its own origin and nowhere else.
    bool MayGo(const std::string& resource, const std::string& url) const {
        if (url == "about:blank" || url == "about:srcdoc") return true;
        const Site* s = Of(resource);
        const auto u = ParseUrl(url);
        if (!s || !u) return false;
        if (u->scheme == "https" && u->port.empty() && SameResource(OfHost(u->host), s) && u->path.compare(0, 11, "/.scarlett/") != 0) return true;
        return !s->outside.empty() && OriginOf(*u) == s->outside;
    }

    enum class Kind { Pass, Root, File, Call, Log, Link, Allowed, Refused, Missing };
    struct Verdict {
        Kind kind = Kind::Pass;
        const Site* site = nullptr;                 // whose file, or who calls
        const script::PackageFile* file = nullptr;
        std::string name;                           // of the callback, with what follows it
        std::string allow;                          // the origin that may read the answer
        std::string why;
    };

    /// What to do with a request. The origin is empty when Chromium does not say it: then nobody can read the answer.
    Verdict Decide(const std::string& method, const std::string& url, const std::string& origin) const {
        Verdict v;
        const auto u = ParseUrl(url);
        if (!u) { v.kind = Kind::Pass; return v; }
        if (u->host == kRootHost) { v.kind = u->path == "/" ? Kind::Root : Kind::Missing; return v; }
        const bool ours = u->host.compare(0, std::strlen(kSitePrefix), kSitePrefix) == 0 || u->scheme == "nui";
        if (!ours) return v;
        const Site* site = u->scheme == "nui" ? OfResource(u->host) : OfHost(u->host);
        const Site* asker = origin.empty() ? nullptr : OfOrigin(origin);
        if (!origin.empty() && !SameResource(asker, site)) { v.kind = Kind::Refused; v.site = asker; v.why = "it belongs to another resource"; return v; }
        if (!site) { v.kind = Kind::Missing; return v; }
        v.site = site;
        v.allow = origin;
        const std::string callPath = kCallPath;
        const bool special = u->path.compare(0, 11, "/.scarlett/") == 0;
        // Before it asks from another place, Chromium asks whether it may.
        if (method == "OPTIONS") { v.kind = origin.empty() ? Kind::Refused : Kind::Allowed; return v; }
        if (special || (method != "GET" && method != "HEAD")) {
            if (origin.empty() && method != "GET" && method != "HEAD") { v.kind = Kind::Refused; v.why = "a call without origin"; return v; }
            if (u->path == kLogPath) { v.kind = Kind::Log; return v; }
            if (u->path == kLinkPath) { v.kind = Kind::Link; return v; }
            std::string target = LowerOf(site->resource), name = u->path.substr(1);
            if (u->path.compare(0, callPath.size(), callPath) == 0) {
                const std::string rest = u->path.substr(callPath.size());
                const size_t cut = rest.find('/');
                target = LowerOf(rest.substr(0, cut));
                name = cut == std::string::npos ? "" : rest.substr(cut + 1);
            } else if (special) { v.kind = Kind::Missing; return v; }
            if (target.compare(0, std::strlen(kSitePrefix), kSitePrefix) == 0) target.erase(0, std::strlen(kSitePrefix));
            if (target != LowerOf(site->resource)) { v.kind = Kind::Refused; v.why = "a page may only call its own resource, and this call was for '" + target + "'"; return v; }
            v.kind = Kind::Call;
            v.name = name + (u->query.empty() ? "" : "?" + u->query);
            return v;
        }
        std::string path = LowerOf(u->path.substr(1));
        if (path.empty() && site->outside.empty()) path = LowerOf(site->page);
        auto f = script::IsPackagePath(path) ? site->files.find(path) : site->files.end();
        if (f == site->files.end())  // its loading screen can be of the version before
            if (const Site* first = Of(site->resource + kLoadingMark); first && script::IsPackagePath(path) && first->files.count(path)) { site = first; f = site->files.find(path); }
        if (f == site->files.end() || !IsServable(f->second)) { v.kind = Kind::Missing; return v; }
        v.kind = Kind::File;
        v.file = &f->second;
        return v;
    }

    /// Only the web goes out of the game, and never a program of this computer.
    static bool IsLink(const std::string& url) {
        const auto u = ParseUrl(url);
        return u && url.size() <= 2048 && (u->scheme == "https" || u->scheme == "http") && !u->host.empty()
            && std::none_of(url.begin(), url.end(), [](char c) { return uint8_t(c) <= 32 || c == '"' || c == '\'' || c == '`' || c == '<' || c == '>' || c == '\\' || c == '^' || c == '|'; });
    }

private:
    std::map<std::string, Site> sites_;
};

inline const char* TypeOf(const std::string& path) {
    static const std::map<std::string, const char*> types = {
        {"html", "text/html; charset=utf-8"}, {"htm", "text/html; charset=utf-8"}, {"js", "text/javascript; charset=utf-8"}, {"mjs", "text/javascript; charset=utf-8"},
        {"css", "text/css; charset=utf-8"}, {"json", "application/json; charset=utf-8"}, {"map", "application/json"}, {"txt", "text/plain; charset=utf-8"}, {"xml", "text/xml"},
        {"svg", "image/svg+xml"}, {"png", "image/png"}, {"jpg", "image/jpeg"}, {"jpeg", "image/jpeg"}, {"gif", "image/gif"}, {"webp", "image/webp"}, {"avif", "image/avif"}, {"ico", "image/x-icon"}, {"bmp", "image/bmp"},
        {"woff", "font/woff"}, {"woff2", "font/woff2"}, {"ttf", "font/ttf"}, {"otf", "font/otf"}, {"eot", "application/vnd.ms-fontobject"},
        {"mp3", "audio/mpeg"}, {"ogg", "audio/ogg"}, {"oga", "audio/ogg"}, {"opus", "audio/ogg"}, {"wav", "audio/wav"}, {"m4a", "audio/mp4"}, {"flac", "audio/flac"},
        {"webm", "video/webm"}, {"mp4", "video/mp4"}, {"ogv", "video/ogg"}, {"wasm", "application/wasm"}, {"pdf", "application/pdf"}};
    const size_t dot = path.rfind('.');
    const auto it = dot == std::string::npos ? types.end() : types.find(LowerOf(path.substr(dot + 1)));
    return it == types.end() ? "application/octet-stream" : it->second;
}

/// The part of a file that a player of sound or video asks for. Nothing when the whole file has to go.
struct Part { uint64_t from = 0, to = 0; bool valid = false; };
inline std::optional<Part> ParsePart(const std::string& header, uint64_t size) {
    if (header.compare(0, 6, "bytes=") != 0 || header.find(',') != std::string::npos) return std::nullopt;
    const size_t dash = header.find('-', 6);
    if (dash == std::string::npos) return std::nullopt;
    const std::string a = header.substr(6, dash - 6), b = header.substr(dash + 1);
    const auto number = [](const std::string& s) { return s.size() <= 18 && s.find_first_not_of("0123456789") == std::string::npos; };
    if (!number(a) || !number(b) || (a.empty() && b.empty())) return std::nullopt;
    Part p;
    if (a.empty()) { const uint64_t last = std::stoull(b); p.from = last >= size ? 0 : size - last; p.to = size; p.valid = last > 0 && size > 0; return p; }
    p.from = std::stoull(a);
    p.to = b.empty() ? size : (std::min)(size, std::stoull(b) + 1);
    p.valid = p.from < p.to;
    return p;
}

}  // namespace scarlett::nui
