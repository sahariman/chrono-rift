#pragma once
#include "game_state.h"
using namespace std;

struct PlayerThreadArgs {
    GameState* state;
    int        player_id;
};

// thread function: one per player character.
// idles on turn_ready semaphore; wakes when arbiter posts it.
void* player_thread_func(void* arg);

// display action menu and read player choice.
// returns the action type chosen.
int get_player_action(GameState* state, int player_id, int* target_id, int* weapon_id);
