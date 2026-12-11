/* KURO Engine Gen3 — 游戏装配入口 */
#include "k_engine.h"

const k_game_hooks* residue_game(void);

void kuro_boot(void) {
    k_engine_set_game(residue_game());
}