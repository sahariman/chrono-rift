#include "action_writer.h"
using namespace std;

void submit_action(GameState* state, int entity_id, int action_type,
                   int target_id, int weapon_id) {
    sem_wait(&state->action_empty);
    sem_wait(&state->action_mutex);

    state->action_slot.entity_id   = entity_id;
    state->action_slot.action_type = action_type;
    state->action_slot.target_id   = target_id;
    state->action_slot.weapon_id   = weapon_id;
    state->action_slot.ready       = 1;

    sem_post(&state->action_mutex);
    sem_post(&state->action_full);
}
