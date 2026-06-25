#pragma once
#include "game_state.h"
using namespace std;

void tick_all_stamina(GameState* state);

int get_next_ready_entity(GameState* state);

void reset_stamina(GameState* state, int entity_id, int action_type);
