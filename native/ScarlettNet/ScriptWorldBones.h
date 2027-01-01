// SPDX-License-Identifier: Apache-2.0
// The bones of a person for the resources of FiveM, which know them by the numbers of GTA V: what they hang from a hand, where the head is
// and where a shot went in. Part of ScriptWorld.h; the numbers are in BoneTags.h.
#pragma once

namespace scarlett::script {

inline void World::DefineBones() {
    // Which of them this body has: the one that is asked for, or the one that takes its place.
    const auto find = [this](Resource& r, int64_t who, int32_t asked, int32_t& tag) -> int64_t {
        const bones::Meant meant = bones::FromGtaV(asked);
        for (const int32_t t : {meant.first, meant.then}) {
            if (t == 0) continue;
            const Bytes got = Ask(r, "GetPedBoneIndex", mp::Writer().Array(2).Int(who).Int(t).Take());
            mp::Reader index(got);
            if (index.Array() == 0) continue;
            const int64_t i = index.Int();
            if (i >= 0) { tag = t; return i; }
        }
        tag = meant.first;
        return -1;
    };
    DefineFiveM("GetPedBoneIndex", [find](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 2) throw mp::Error("GetPedBoneIndex: somebody and the number of a bone");
        const int32_t asked = static_cast<int32_t>(g[1].AsInt());
        int32_t tag = 0;
        // The first one carries all the others, and there it has the number zero.
        out.Array(1).Int(asked == 0 ? 0 : find(r, g[0].AsInt(), asked, tag));
    });
    DefineFiveM("GetPedBoneCoords", [this, find](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.size() < 2) throw mp::Error("GetPedBoneCoords: somebody and the number of a bone");
        int32_t tag = 0;
        if (find(r, g[0].AsInt(), static_cast<int32_t>(g[1].AsInt()), tag) < 0) {
            out.Raw(Ask(r, "GetEntityCoords", mp::Writer().Array(1).Int(g[0].AsInt()).Take()));
            return;
        }
        mp::Writer ask;
        ask.Array(5).Int(g[0].AsInt()).Int(tag);
        for (size_t i = 2; i < 5; ++i) ask.Number(detail::NumberAt(g, i));
        out.Raw(Ask(r, "GetPedBoneCoords", ask.Data()));
    });
    // Whether there is one, and which. What another player did to this one came through the network, and the game did not see where.
    DefineFiveM("GetPedLastDamageBone", [this](Resource& r, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        if (g.empty()) throw mp::Error("GetPedLastDamageBone: somebody");
        const Bytes got = Ask(r, "GetPedLastDamageBone", mp::Writer().Array(1).Int(g[0].AsInt()).Take());
        mp::Reader said(got);
        const size_t n = said.Array();
        const bool any = n > 0 && said.Truth();
        const int64_t bone = n > 1 ? said.Int() : 0;
        const bool real = any && bone > 0 && bone <= 0xFFFF;
        out.Array(2).Bool(real).Int(real ? bones::ToGtaV(static_cast<int32_t>(bone)) : 0);
    });
}

}  // namespace scarlett::script
