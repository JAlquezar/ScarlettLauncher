// SPDX-License-Identifier: Apache-2.0
// The page of the panel goes inside of the plugin (see panel/panel.rc). Here it becomes a package like the ones of the resources.
#pragma once

#include "ScriptPackage.h"

#include <functional>
#include <memory>

namespace scarlett::panel {

/// No resource of a server can have a page with this name.
inline constexpr const char* kName = "scarlett.panel";
inline constexpr const char* kPage = "index.html";

struct File { const char* path; int number; };
/// The numbers are the ones of panel.rc.
inline constexpr File kFiles[] = {{kPage, 101}, {"style.css", 102}, {"app.js", 103}, {"words.js", 104}, {"kit.woff2", 105}};

using Reader = std::function<bool(const File&, script::Bytes&)>;

inline Reader FromModule(HMODULE module) {
    return [module](const File& f, script::Bytes& out) {
        const HRSRC found = FindResourceW(module, MAKEINTRESOURCEW(f.number), MAKEINTRESOURCEW(10));  // RT_RCDATA
        const HGLOBAL loaded = found ? LoadResource(module, found) : nullptr;
        const auto* data = loaded ? static_cast<const uint8_t*>(LockResource(loaded)) : nullptr;
        if (!data) return false;
        out.assign(data, data + SizeofResource(module, found));
        return true;
    };
}

/// Leaves them where the process of the pages reads. Null when one is missing.
inline std::shared_ptr<const script::Package> Pack(const script::PackageStore& store, const Reader& read) {
    auto package = std::make_shared<script::Package>();
    package->id = kName;
    for (const File& f : kFiles) {
        script::Bytes data;
        if (!read(f, data)) return nullptr;
        script::PackageFile file;
        file.path = f.path;
        file.bytes = data.size();
        file.sha = store.Add(data);
        if (file.sha.empty()) return nullptr;
        package->files.push_back(std::move(file));
    }
    return package;
}

}  // namespace scarlett::panel
