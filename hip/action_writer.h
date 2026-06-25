#pragma once
#include "game_state.h"
using namespace std;

// producer side of bounded buffer.
// waits for an empty slot, writes the action, signals the arbiter.
void submit_action(GameState* state, int entity_id, int action_type,
                   int target_id, int weapon_id);
