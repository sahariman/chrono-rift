#pragma once
#include "game_state.h"
using namespace std;

int try_acquire_artifact(GameState* state, int artifact_idx, int entity_id);

void release_artifact(GameState* state, int artifact_idx, int entity_id);

void check_eclipse_relic(GameState* state);

void* deadlock_detector_thread(void* arg);
