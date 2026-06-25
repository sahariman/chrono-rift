#include "scheduler.h"
using namespace std;

void tick_all_stamina(GameState* state) {
    sem_wait(&state->state_mutex);
    for (int entity_index = 0; entity_index < state->num_entities; entity_index++) {
        Entity& current_entity = state->entities[entity_index];
        if (!current_entity.alive || current_entity.stunned) continue;
        current_entity.stamina += current_entity.speed;
        if (current_entity.stamina > current_entity.max_stamina)
            current_entity.stamina = current_entity.max_stamina;
    }
    sem_post(&state->state_mutex);
}

int get_next_ready_entity(GameState* state) {
    for (int entity_index = 0; entity_index < state->num_entities; entity_index++) {
        Entity& current_entity = state->entities[entity_index];
        if (current_entity.alive && !current_entity.stunned && current_entity.stamina >= current_entity.max_stamina)
            return current_entity.id;
    }
    return -1;
}

void reset_stamina(GameState* state, int entity_id, int action_type) {
    Entity& current_entity = state->entities[entity_id];
    if (action_type == ACTION_SKIP)
        current_entity.stamina = current_entity.max_stamina / 2;
    else
        current_entity.stamina = 0;
}
