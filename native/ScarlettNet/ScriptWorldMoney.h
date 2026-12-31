// SPDX-License-Identifier: Apache-2.0
// The money of the game for the scripts: what its shops, its garages and its cash machines charge. Without the game, or with another build of it,
// they answer nothing. A resource does not need them: the one called "scarlett" keeps this money and the one of the server the same.
#pragma once

namespace scarlett::script {

inline void World::DefineMoney() {
    // The cash and the bank of the player in the game.
    Define("ScarlettGameMoney", [this](Resource&, mp::Reader&, mp::Writer& out) {
        int64_t cash = 0, bank = 0;
        if (!game_.Money(cash, bank)) { out.Array(0); return; }
        out.Array(2).Int(cash).Int(bank);
    });
    // (cash, bank). Gives back what there is now: the game may need a moment, or have no bank yet.
    Define("ScarlettSetGameMoney", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        int64_t cash = a.Int(), bank = a.Int();
        if (!game_.SetMoney(cash, bank)) { out.Array(0); return; }
        out.Array(2).Int(cash).Int(bank);
    });
}

}  // namespace scarlett::script
