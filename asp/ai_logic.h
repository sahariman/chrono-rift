#pragma once
#include "game_state.h"
using namespace std;

struct NpcThreadArgs {
    GameState* state;
    int        npc_id;
};

// thread function: one per npc enemy.
void* npc_thread_func(void* arg);
