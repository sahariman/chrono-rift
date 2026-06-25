#include "signal_handler.h"
#include "ipc_utils.h"
#include <unistd.h>
#include <cstdio>
#include <ctime>
using namespace std;

GameState*            g_state             = nullptr;
volatile sig_atomic_t g_alarm_fired       = 0;
volatile sig_atomic_t g_quit_requested    = 0;
volatile sig_atomic_t g_ultimate_active   = 0;
int    g_stunned_entity_ids[MAX_ENTITIES] = {};
time_t g_stun_start_times[MAX_ENTITIES]  = {};
int    g_num_stunned                      = 0;

void handle_sigterm(int /*sig*/) {
    g_quit_requested = 1;
}

void handle_sigalrm(int /*sig*/) {
    if (g_ultimate_active) {
        g_ultimate_active = 0;
        if (g_state) kill(g_state->asp_pid, SIGCONT);
        return;  // Ultimate timer — do NOT set g_alarm_fired (that flag is for NPC timeout only)
    }
    g_alarm_fired = 1;
}

void register_signal_handlers() {
    struct sigaction sa_term{}, sa_alrm{};

    sa_term.sa_handler = handle_sigterm;
    sigemptyset(&sa_term.sa_mask);
    sa_term.sa_flags = 0;
    sigaction(SIGTERM, &sa_term, nullptr);

    sa_alrm.sa_handler = handle_sigalrm;
    sigemptyset(&sa_alrm.sa_mask);
    sa_alrm.sa_flags = 0;
    sigaction(SIGALRM, &sa_alrm, nullptr);
}

void send_stun(pid_t target_pid, GameState* state, int target_entity_id) {
    state->entities[target_entity_id].stunned = 1;
    // append to stun tracking list (skip if already tracked)
    bool already = false;
    for (int i = 0; i < g_num_stunned; i++)
        if (g_stunned_entity_ids[i] == target_entity_id) { already = true; break; }
    if (!already && g_num_stunned < MAX_ENTITIES) {
        g_stunned_entity_ids[g_num_stunned] = target_entity_id;
        g_stun_start_times[g_num_stunned]   = time(nullptr);
        g_num_stunned++;
    }
    kill(target_pid, SIGUSR1);
    char msg[MAX_LOG_LEN];
    snprintf(msg, sizeof(msg), "entity %d stunned for 3 seconds!", target_entity_id);
    append_action_log(state, msg);
}

void send_ultimate(pid_t asp_pid, GameState* state) {
    g_ultimate_active = 1;
    kill(asp_pid, SIGSTOP);
    alarm(10);
    append_action_log(state, "ULTIMATE ABILITY — ASP frozen for 10 seconds!");
}
