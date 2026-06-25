#include "artifact_manager.h"
#include "ipc_utils.h"
#include <unistd.h>
#include <cstdio>
using namespace std;

int try_acquire_artifact(GameState* state, int artifact_idx, int entity_id) {
    sem_wait(&state->artifact_mutex);
    int acquired = 0;
    if (state->artifact_table.exists[artifact_idx] &&
        state->artifact_table.owner[artifact_idx] == -1) {
        state->artifact_table.owner[artifact_idx] = entity_id;
        state->waiting_for_artifact[entity_id] = -1; // no longer waiting
        acquired = 1;
    } else if (state->artifact_table.exists[artifact_idx] &&
               state->artifact_table.owner[artifact_idx] != entity_id) {
        // artifact exists but held by someone else — record the circular wait candidate
        state->waiting_for_artifact[entity_id] = artifact_idx;
    }
    sem_post(&state->artifact_mutex);
    return acquired;
}

void release_artifact(GameState* state, int artifact_idx, int entity_id) {
    sem_wait(&state->artifact_mutex);
    if (state->artifact_table.owner[artifact_idx] == entity_id) {
        state->artifact_table.owner[artifact_idx] = -1;
        state->waiting_for_artifact[entity_id] = -1;
    }
    sem_post(&state->artifact_mutex);
}

void check_eclipse_relic(GameState* state) {
    sem_wait(&state->artifact_mutex);
    int should_log = 0;
    if (state->kills_total >= ECLIPSE_RELIC_KILL &&
        !state->artifact_table.exists[2]) {
        state->artifact_table.exists[2] = 1;
        should_log = 1;
    }
    sem_post(&state->artifact_mutex);
    if (should_log)
        append_action_log(state, "Eclipse Relic has appeared on the field!");
}

void* deadlock_detector_thread(void* arg) {
    GameState* state = static_cast<GameState*>(arg);

    while (state->game_running) {
        usleep(500000); // check every 500ms

        sem_wait(&state->artifact_mutex);
        int num_artifacts = 0;
        for (int artifact_index = 0; artifact_index < NUM_ARTIFACTS; artifact_index++)
            if (state->artifact_table.exists[artifact_index]) num_artifacts++;

        // true circular wait: entity A holds artifact a and waits for b,
        // entity B holds artifact b and waits for a
        for (int a = 0; a < num_artifacts && state->game_running; a++) {
            for (int b = a + 1; b < num_artifacts; b++) {
                int owner_a = state->artifact_table.owner[a];
                int owner_b = state->artifact_table.owner[b];
                if (owner_a == -1 || owner_b == -1 || owner_a == owner_b) continue;
                if (state->waiting_for_artifact[owner_a] != b) continue;
                if (state->waiting_for_artifact[owner_b] != a) continue;

                // circular wait confirmed — evict entity with higher id
                int evicted = (owner_a > owner_b) ? owner_a : owner_b;
                for (int i = 0; i < NUM_ARTIFACTS; i++)
                    if (state->artifact_table.owner[i] == evicted)
                        state->artifact_table.owner[i] = -1;
                state->waiting_for_artifact[evicted] = -1;
                char msg[MAX_LOG_LEN];
                snprintf(msg, sizeof(msg),
                         "deadlock detected — entity %d forced to release artifacts.",
                         evicted);
                printf("%s\n", msg);
                sem_post(&state->artifact_mutex);
                append_action_log(state, msg);
                sem_wait(&state->artifact_mutex);
            }
        }
        sem_post(&state->artifact_mutex);
    }
    return nullptr;
}
