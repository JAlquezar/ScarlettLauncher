// SPDX-License-Identifier: Apache-2.0
// What the resources say about the shops of the game, and what they are told of what the player eats. The server writes whether the shops
// are open, what things cost and which systems of the game are on; this game does it. Part of ScriptWorld.h.
#pragma once

namespace scarlett::script {

namespace detail {
/// A thing of the shops: its number with eight hexadecimal digits, a whole number, or a name.
inline uint32_t ItemFrom(const Given& g) {
    if (g.type != Given::Text) return uint32_t(g.AsInt());
    const std::string digits = g.s.rfind("0x", 0) == 0 || g.s.rfind("0X", 0) == 0 ? g.s.substr(2) : g.s;
    const bool hex = digits.size() == 8 && std::all_of(digits.begin(), digits.end(), [](unsigned char c) { return std::isxdigit(c) != 0; });
    return hex ? uint32_t(std::stoul(digits, nullptr, 16)) : Joaat(g.s);
}
inline std::string ItemText(uint32_t item) { char out[9]; std::snprintf(out, sizeof(out), "%08x", item); return out; }
}  // namespace detail

inline void World::StepShops() {
    for (ShopEaten e; game_.TakeEaten(e);) {
        Emit("scarlett:itemConsumed", mp::Writer().Array(2).Text(e.kind).Text(detail::ItemText(e.item)).Take());
        if (!open_) continue;
        Message m;
        m.kind = MessageKind::ClientEvent;
        m.name = "scarlett:itemConsumed";
        m.data = mp::Writer().Array(2).Text(e.kind).Text(detail::ItemText(e.item)).Take();
        Send(m);
    }
    if (now_ < shopsAt_) return;
    shopsAt_ = now_ + 500;
    const std::string mine = kPlayerBag + std::to_string(self_);
    bool closed = false;
    std::map<uint32_t, uint32_t> prices;
    std::map<uint32_t, bool> systems;
    // Each one by itself: one that makes no sense does not take the others with it.
    const auto read = [](const Bytes& said, const std::function<void(mp::Reader&)>& use) {
        try { if (mp::Reader a(said); !a.NextIsNil()) use(a); } catch (const mp::Error&) {}
    };
    for (const std::string& bag : {std::string(kGlobalBag), mine}) {
        read(BagGet(bag, "scarlett:shopsClosed"), [&](mp::Reader& a) { closed = a.Truth() || closed; });
        // {system, whether it is on, ...}. What is said of one player counts more.
        read(BagGet(bag, "scarlett:worldSystems"), [&](mp::Reader& a) { for (size_t n = a.Array() / 2; n > 0; --n) { const auto name = uint32_t(a.Int()); systems[name] = a.Truth(); } });
    }
    // {thing, dollars, ...}
    read(BagGet(kGlobalBag, "scarlett:shopPrices"), [&](mp::Reader& a) { for (size_t n = a.Array() / 2; n > 0; --n) { const auto item = uint32_t(a.Int()); prices[item] = uint32_t(std::clamp<int64_t>(a.Int(), 0, 1000000000)); } });
    game_.Shops(closed, prices);
    game_.WorldSystems(systems);
}

inline void World::DefineShops() {
    Define("ScarlettGetShopPrice", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const int64_t dollars = g.empty() ? -1 : game_.ShopPrice(detail::ItemFrom(g[0]));
        out.Array(1);
        if (dollars < 0) out.Nil(); else out.Int(dollars);
    });
    // What costs that in the shops now, so that whoever sees a price finds which thing it is. A hundred at most.
    Define("ScarlettFindShopItems", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        const auto g = detail::Flatten(a);
        const double dollars = detail::NumberAt(g, 0);
        const auto found = dollars >= 0 && dollars <= 1e9 && !g.empty() ? game_.ShopItems(static_cast<uint32_t>(dollars)) : std::vector<uint32_t>{};
        out.Array(1).Array(found.size());
        for (const uint32_t item : found) out.Text(detail::ItemText(item));
    });
}

}  // namespace scarlett::script
