#include <iostream>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include "ai_logic.h"
#include "ipc_utils.h"
using namespace std;

static volatile sig_atomic_t g_running = 1;

static void handle_sigterm(int /*sig*/) { g_running = 0; }

int main() {
    struct sigaction signal_action_term{};
    signal_action_term.sa_handler = handle_sigterm;
    sigemptyset(&signal_action_term.sa_mask);
    sigaction(SIGTERM, &signal_action_term, nullptr);

    // sigusr1 and sigalrm are registered per-thread inside npc_thread_func
    // sigstop/sigcont are not catchable — kernel handles them for ultimate ability

    GameState* state = shm_attach();
    if (!state) { fprintf(stderr, "[ASP] Failed to attach shared memory\n"); return 1; }

    state->asp_pid = getpid();
    int num_enemies = state->num_entities - state->num_players;
    printf("[ASP] Attached. PID=%d  Enemies=%d\n", getpid(), num_enemies);

    // spawn one thread per npc enemy
    pthread_t* threads = new pthread_t[num_enemies];
    for (int entity_index = 0; entity_index < num_enemies; entity_index++) {
        auto* thread_args = new NpcThreadArgs{state, state->num_players + entity_index};
        pthread_create(&threads[entity_index], nullptr, npc_thread_func, thread_args);
    }

    while (g_running && state->game_running) usleep(100000);

    // wake all npc threads so they exit cleanly
    for (int entity_index = 0; entity_index < num_enemies; entity_index++)
        sem_post(&state->entities[state->num_players + entity_index].turn_ready);

    for (int entity_index = 0; entity_index < num_enemies; entity_index++)
        pthread_join(threads[entity_index], nullptr);

    delete[] threads;
    shm_detach(state);
    printf("[ASP] Exiting.\n");
    return 0;
}
