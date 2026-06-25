#include "state_manager.h"
#include "ipc_utils.h"
#include <sys/mman.h>
#include <fcntl.h>
#include <unistd.h>
#include <cstring>
#include <cstdlib>
#include <cstdio>
using namespace std;

GameState* init_shared_memory() {
    // remove stale segment from any previous run so sem_init starts clean
    shm_unlink(SHM_NAME);

    // initializing shared memory as a file
    int shm_fd = shm_open(SHM_NAME, O_CREAT | O_RDWR, 0600);
    if (shm_fd == -1) { perror("shm_open"); return nullptr; }

    // initialzing size of shared memory
    size_t shm_size = sizeof(GameState);
    if (ftruncate(shm_fd, shm_size) == -1) { perror("ftruncate"); return nullptr; }

    // actually mapping (whatever is written through the state pointer into memory is written here, starting at offset 0)
    GameState* state = static_cast<GameState*>(
        mmap(nullptr, shm_size, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0)
    );
    close(shm_fd);
    if (state == MAP_FAILED) { perror("mmap"); return nullptr; }

    // initializing each and every byte to 0 in case of garbage values
    memset(state, 0, shm_size);

    // second arg 1 means process-shared — all three processes share these
    sem_init(&state->state_mutex,    1, 1);
    sem_init(&state->action_full,    1, 0);
    sem_init(&state->action_empty,   1, 1);
    sem_init(&state->action_mutex,   1, 1);
    sem_init(&state->artifact_mutex, 1, 1);

    srand(ROLL_NUMBER);

    for (int artifact_index = 0; artifact_index < NUM_ARTIFACTS; artifact_index++)
        state->artifact_table.owner[artifact_index] = -1;
    for (int i = 0; i < MAX_ENTITIES; i++)
        state->waiting_for_artifact[i] = -1;
    state->artifact_table.exists[0] = 1; // solar core
    state->artifact_table.exists[1] = 1; // lunar blade
    state->artifact_table.exists[2] = 0; // eclipse relic — not yet

    state->dropped_weapon_id = WEAPON_NONE;
    state->game_running      = 1;

    printf("[arbiter] shared memory ready (%.1f KB)\n", shm_size / 1024.0);
    return state;
}

void destroy_shared_memory(GameState* state) {
    if (!state) return;
    sem_destroy(&state->state_mutex);
    sem_destroy(&state->action_full);
    sem_destroy(&state->action_empty);
    sem_destroy(&state->action_mutex);
    sem_destroy(&state->artifact_mutex);
    for (int entity_index = 0; entity_index < state->num_entities; entity_index++)
        sem_destroy(&state->entities[entity_index].turn_ready);
    munmap(state, sizeof(GameState));
    shm_unlink(SHM_NAME);
}

void init_entities(GameState* state, int num_players, int num_enemies) {
    state->num_players  = num_players;
    state->num_entities = num_players + num_enemies;

    // initializing all players (human)
    for (int player_index = 0; player_index < num_players; player_index++) {
        Entity& entity        = state->entities[player_index];
        entity.id             = player_index;
        entity.type           = ENTITY_PLAYER; //0
        entity.hp             = ROLL_NUMBER + (rand() % 901 + 100);
        entity.max_hp         = entity.hp;
        entity.damage         = (ROLL_NUMBER % 10) + 10;
        entity.speed          = 100 / num_players;
        entity.max_stamina    = 100;
        entity.stamina        = 0;
        entity.alive          = 1;
        entity.stunned        = 0;
        entity.held_weapon_id = WEAPON_NONE;
        memset(entity.inventory,         -1, sizeof(entity.inventory));
        memset(entity.long_term_storage, -1, sizeof(entity.long_term_storage));
        entity.storage_count  = 0;
        sem_init(&entity.turn_ready, 1, 0);
    }

    // small weapon pool that enemies can hold (and drop on death)
    int enemy_weapon_pool[] = {WEAPON_VENOM_DAGGER, WEAPON_SPLINTER_STICK,
                               WEAPON_OBSIDIAN_AXE, WEAPON_FROSTBOW,
                               WEAPON_THUNDERSTAFF, WEAPON_IRON_HALBERD};
    int pool_size = 6;

    for (int enemy_index = 0; enemy_index < num_enemies; enemy_index++) {
        Entity& entity        = state->entities[num_players + enemy_index];
        entity.id             = num_players + enemy_index;
        entity.type           = ENTITY_ENEMY;
        entity.hp             = (ROLL_NUMBER % 100) + (rand() % 151 + 50);
        entity.max_hp         = entity.hp;
        entity.damage         = ((ROLL_NUMBER / 10) % 10) + 10;
        entity.speed          = rand() % 21 + 10;
        entity.max_stamina    = 150;
        entity.stamina        = 0;
        entity.alive          = 1;
        entity.stunned        = 0;
        if (rand() % 2 == 0)
            entity.held_weapon_id = enemy_weapon_pool[rand() % pool_size];
        else
            entity.held_weapon_id = WEAPON_NONE;
        memset(entity.inventory,         -1, sizeof(entity.inventory));
        memset(entity.long_term_storage, -1, sizeof(entity.long_term_storage));
        entity.storage_count  = 0;
        sem_init(&entity.turn_ready, 1, 0);
    }
    // no human players carry weapons initially and half of the enemies do
}

int check_game_over(GameState* state) {
    // win: killed 10 enemies total
    if (state->kills_total >= WIN_KILL_COUNT) {
        state->game_running = 0;
        append_action_log(state, "GAME OVER — players win! 10 enemies defeated.");
        return 1;
    }
    // lose: every player character is dead
    int players_alive = 0;
    for (int player_index = 0; player_index < state->num_players; player_index++)
        if (state->entities[player_index].alive) players_alive++;
    if (players_alive == 0) {
        state->game_running = 0;
        append_action_log(state, "GAME OVER — all players defeated. you lose.");
        return 1;
    }
    return 0;
}
