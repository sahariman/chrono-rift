#pragma once
#include "game_state.h"

GameState* shm_attach();

void shm_detach(GameState* state);

void append_action_log(GameState* state, const char* msg);

void dump_action_log(const GameState* state);