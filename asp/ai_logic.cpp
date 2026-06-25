#include "ai_logic.h"
#include "action_writer.h"
#include <signal.h>
#include <unistd.h>
using namespace std;

static volatile int g_asp_stunned = 0;

static void handle_sigusr1_asp(int /*sig*/) {
    g_asp_stunned = 1;
    alarm(3);  // SIGALRM clears stun after exactly 3 seconds
}

static void handle_sigalrm_asp(int /*sig*/) {
    g_asp_stunned = 0;
}

// Per spec: enemies only perform Strike or Skip.
// Always strike the lowest-HP alive player; skip if no targets.
static int decide_action(GameState* state, int npc_id, int* target_id) {
    int best_target = -1, lowest_hp = 0x7fffffff;
    for (int i = 0; i < state->num_players; i++) {
        if (state->entities[i].alive && state->entities[i].hp < lowest_hp) {
            lowest_hp   = state->entities[i].hp;
            best_target = i;
        }
    }
    if (best_target == -1) return ACTION_SKIP;
    *target_id = best_target;
    return ACTION_STRIKE;
}

void* npc_thread_func(void* arg) {
    NpcThreadArgs* thread_args = static_cast<NpcThreadArgs*>(arg);
    GameState*     state       = thread_args->state;
    int            npc_id      = thread_args->npc_id;

    // Register stun signal handlers for this thread
    struct sigaction sa_usr1 = {};
    sa_usr1.sa_handler = handle_sigusr1_asp;
    sigemptyset(&sa_usr1.sa_mask);
    sigaction(SIGUSR1, &sa_usr1, nullptr);

    struct sigaction sa_alrm = {};
    sa_alrm.sa_handler = handle_sigalrm_asp;
    sigemptyset(&sa_alrm.sa_mask);
    sigaction(SIGALRM, &sa_alrm, nullptr);

    while (state->game_running) {
        // Block until arbiter grants this NPC its turn
        sem_wait(&state->entities[npc_id].turn_ready);
        if (!state->game_running) break;
        if (!state->entities[npc_id].alive) continue;

        // Stunned: auto-skip without processing action
        if (g_asp_stunned) {
            submit_action(state, npc_id, ACTION_SKIP, -1, WEAPON_NONE);
            continue;
        }

        int target_id = -1;
        int action    = decide_action(state, npc_id, &target_id);
        submit_action(state, npc_id, action, target_id, WEAPON_NONE);
    }

    delete thread_args;
    return nullptr;
}
