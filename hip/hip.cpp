#include <iostream>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include "input_handler.h"
#include "ipc_utils.h"
using namespace std;

static volatile sig_atomic_t g_running = 1;

static void handle_sigterm(int /*sig*/) { g_running = 0; }

int main() {
    // ignore sigstop/sigcont — only asp gets frozen by ultimate
    struct sigaction signal_action_term{};
    signal_action_term.sa_handler = handle_sigterm;
    sigemptyset(&signal_action_term.sa_mask);
    sigaction(SIGTERM, &signal_action_term, nullptr);

    GameState* state = shm_attach();
    if (!state) { fprintf(stderr, "[HIP] Failed to attach shared memory\n"); return 1; }

    state->hip_pid = getpid();
    printf("[HIP] Attached. PID=%d  Players=%d\n", getpid(), state->num_players);

    // spawn one thread per player character
    pthread_t* threads = new pthread_t[state->num_players];
    for (int player_index = 0; player_index < state->num_players; player_index++) {
        auto* thread_args  = new PlayerThreadArgs{state, player_index};
        pthread_create(&threads[player_index], nullptr, player_thread_func, thread_args);
    }

    // wait until game ends or sigterm received
    while (g_running && state->game_running) usleep(100000);

    // wake all player threads so they can exit cleanly
    for (int player_index = 0; player_index < state->num_players; player_index++)
        sem_post(&state->entities[player_index].turn_ready);

    for (int player_index = 0; player_index < state->num_players; player_index++)
        pthread_join(threads[player_index], nullptr);

    delete[] threads;
    shm_detach(state);
    printf("[HIP] Exiting.\n");
    return 0;
}
