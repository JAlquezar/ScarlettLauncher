// SPDX-License-Identifier: Apache-2.0
// The money of the game for the scripts: what its shops, its garages and its cash machines charge. Without the game, with another build of it, or
// while the game has not done yet what it was asked, they answer nothing. A resource does not need them: the one called "scarlett" keeps this money and the one of the server the same.
#pragma once

namespace scarlett::script {

inline void World::DefineMoney() {
    // The cash and the bank of the player in the game.
    Define("ScarlettGameMoney", [this](Resource&, mp::Reader&, mp::Writer& out) {
        int64_t cash = 0, bank = 0;
        if (!game_.Money(cash, bank)) { out.Array(0); return; }
        out.Array(2).Int(cash).Int(bank);
    });
    // (cash, bank). The game does it some frames later: until then nothing is given back, here or above, so that it is not taken for a purchase.
    // Afterwards, what there is: it may have no bank yet, or no place for all of it.
    Define("ScarlettSetGameMoney", [this](Resource&, mp::Reader& a, mp::Writer& out) {
        int64_t cash = a.Int(), bank = a.Int();
        if (!game_.SetMoney(cash, bank)) { out.Array(0); return; }
        out.Array(2).Int(cash).Int(bank);
    });
}

}  // namespace scarlett::script
