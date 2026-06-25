#pragma once
#include "game_state.h"
using namespace std;

// function declarations

GameState* init_shared_memory();

void destroy_shared_memory(GameState* state);

void init_entities(GameState* state, int num_players, int num_enemies);

int check_game_over(GameState* state);
