#ifndef ORRE_XD_BATTLE_RANDOM_H
#define ORRE_XD_BATTLE_RANDOM_H
#include <stdint.h>

typedef enum {
    ORRE_BATTLE_RANDOM_COOP,
    ORRE_BATTLE_RANDOM_VERSUS,
    ORRE_BATTLE_RANDOM_TEAM_BUILD,
} OrreBattleRandomStream;

/* 通信側が状態と抽選回数を持つ。未参加・休止中なら -1 を返す。 */
typedef int32_t (*OrreBattleRandomDraw)(void *context, OrreBattleRandomStream stream);

void orre_battle_set_random_source(OrreBattleRandomDraw draw, void *context);
uint32_t colo_fight_HSD_Rand(void);
void colo_fight_rand_seed(uint32_t seed);
void colo_fight_rand_off(void);
uint32_t colo_fight_rand_state(void);
int32_t colo_online_team_rand(void);
#endif
