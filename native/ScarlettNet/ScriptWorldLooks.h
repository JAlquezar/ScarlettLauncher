// SPDX-License-Identifier: Apache-2.0
// How the player looks is chosen in the page of the resource "character". While it is there, the key of the menu of the plugin opens that one.
// Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

/// Once per frame, before the scripts run.
inline void World::StepLooks() {
    const int key = game_.LooksAsked();  // also when nobody has it: a key of before does not open it later
    const auto order = commands_.find("character");
    const Resource* const r = order == commands_.end() ? nullptr : Find(order->second.instance);
    const bool has = r && r->id == "character" && r->page && pages_ && pages_->PagesDrawn();
    if (has != looksByPage_) game_.LooksByPage(looksByPage_ = has);
    if (!has || key == 0 || focus_.Now().keyboard) return;
    // A resource may have given that key to something else: the gestures come with the same one.
    if (std::any_of(mappings_.begin(), mappings_.end(), [&](const auto& m) { return key > 0 && m.second.code == key; })) return;
    RunCommand("character");
}

}  // namespace scarlett::script
