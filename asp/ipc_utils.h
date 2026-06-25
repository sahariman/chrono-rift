#pragma once
#include "game_state.h"

// attach to the existing shared memory segment (called by hip and asp after fork).
GameState* shm_attach();

// detach from shared memory without unlinking it.
void shm_detach(GameState* state);

// append a message to the circular action log inside gamestate.
// caller must not hold state_mutex — this function acquires it internally.
void append_action_log(GameState* state, const char* msg);

// print the full action log to stdout (debug helper).
void dump_action_log(const GameState* state);