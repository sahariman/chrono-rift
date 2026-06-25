#pragma once
#include "game_state.h"
using namespace std;

// identical bounded-buffer producer as hip's action_writer.
void submit_action(GameState* state, int entity_id, int action_type,
                   int target_id, int weapon_id);
