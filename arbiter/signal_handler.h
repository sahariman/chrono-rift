#pragma once
#include "game_state.h"
#include <signal.h>
#include <ctime>
using namespace std;

void register_signal_handlers();
void handle_sigterm(int sig);
void handle_sigalrm(int sig);
void send_stun(pid_t target_pid, GameState* state, int target_entity_id);
void send_ultimate(pid_t asp_pid, GameState* state);

extern GameState* g_state;

extern volatile sig_atomic_t g_alarm_fired;

extern volatile sig_atomic_t g_quit_requested;

extern volatile sig_atomic_t g_ultimate_active;

extern int    g_stunned_entity_ids[MAX_ENTITIES];
extern time_t g_stun_start_times[MAX_ENTITIES];
extern int    g_num_stunned;
