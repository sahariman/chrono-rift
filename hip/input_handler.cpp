#include "input_handler.h"
#include "action_writer.h"
#include <cstdio>
#include <cstdlib>
#include <signal.h>
#include <unistd.h>
#include <pthread.h>
using namespace std;

static volatile int g_hip_stunned = 0;
static pthread_mutex_t g_stdin_mutex = PTHREAD_MUTEX_INITIALIZER;

static void handle_sigusr1_hip(int /*sig*/) {
    g_hip_stunned = 1;
    alarm(3);  // SIGALRM clears stun after exactly 3 seconds
}

static void handle_sigalrm_hip(int /*sig*/) {
    g_hip_stunned = 0;
}

static void print_status(GameState* state, int player_id) {
    Entity& p = state->entities[player_id];
    printf("\n=== Your Turn (Player %d) ===\n", player_id);
    printf("HP: %d/%d  |  SP: %d/%d  |  Dmg: %d  |  Spd: %d\n",
           p.hp, p.max_hp, p.stamina, p.max_stamina, p.damage, p.speed);

    // Inventory — show unique weapons only
    printf("Inventory: ");
    bool displayed[MAX_WEAPONS] = {};
    bool any_inv = false;
    for (int i = 0; i < MAX_INVENTORY; i++) {
        int w = p.inventory[i];
        if (w != WEAPON_NONE && !displayed[w]) {
            printf("[ID %d: %s (%d dmg, %d slots)] ", w, WEAPONS[w].name,
                   WEAPONS[w].damage, WEAPONS[w].slots);
            displayed[w] = true;
            any_inv = true;
        }
    }
    if (!any_inv) printf("(empty)");
    printf("\n");

    // Long-term storage
    if (p.storage_count > 0) {
        printf("Storage:   ");
        for (int i = 0; i < p.storage_count; i++) {
            int w = p.long_term_storage[i];
            printf("[ID %d: %s (%d dmg)] ", w, WEAPONS[w].name, WEAPONS[w].damage);
        }
        printf("\n");
    }

    // Dropped weapon alert
    if (state->dropped_weapon_id != WEAPON_NONE) {
        int dw = state->dropped_weapon_id;
        printf("*** WEAPON ON FIELD: ID %d - %s (%d slots, %d dmg) — use action 8 to pick up ***\n",
               dw, WEAPONS[dw].name, WEAPONS[dw].slots, WEAPONS[dw].damage);
    }

    // Artifact table
    const char* anames[] = {"Solar Core", "Lunar Blade", "Eclipse Relic"};
    for (int a = 0; a < NUM_ARTIFACTS; a++) {
        if (!state->artifact_table.exists[a]) continue;
        int owner = state->artifact_table.owner[a];
        if (owner == -1)
            printf("Artifact: %s — FREE (on field)\n", anames[a]);
        else
            printf("Artifact: %s — held by entity %d\n", anames[a], owner);
    }
}

static void list_alive_enemies(GameState* state) {
    printf("Alive enemies:\n");
    bool any = false;
    for (int i = state->num_players; i < state->num_entities; i++) {
        Entity& e = state->entities[i];
        if (e.alive) {
            printf("  ID %-2d  HP %d/%d  SP %d/%d%s\n",
                   e.id, e.hp, e.max_hp, e.stamina, e.max_stamina,
                   e.stunned ? "  [STUNNED]" : "");
            any = true;
        }
    }
    if (!any) printf("  (none alive)\n");
}

int get_player_action(GameState* state, int player_id, int* target_id, int* weapon_id) {
    print_status(state, player_id);

    printf("\nActions:\n");
    printf("  1) Strike        2) Exhaust (stun)  3) Use Weapon\n");
    printf("  4) Swap In       5) Heal             6) Skip\n");
    printf("  7) Ultimate");
    bool has_free_artifact = false;
    for (int a = 0; a < NUM_ARTIFACTS; a++) {
        if (state->artifact_table.exists[a] && state->artifact_table.owner[a] == -1) {
            has_free_artifact = true; break;
        }
    }
    if (state->dropped_weapon_id != WEAPON_NONE)
        printf("     8) Pick Up Weapon");
    else if (has_free_artifact)
        printf("     8) Pick Up Artifact");
    printf("     9) Quit\n");
    printf("Choice: ");
    fflush(stdout);

    char buf[16];
    if (!fgets(buf, sizeof(buf), stdin) || g_hip_stunned)
        return ACTION_SKIP;

    int choice = atoi(buf);

    // Actions that require selecting an enemy target
    if (choice == 1 || choice == 2 || choice == 3) {
        list_alive_enemies(state);
        printf("Target enemy ID: ");
        fflush(stdout);
        char tbuf[8];
        if (fgets(tbuf, sizeof(tbuf), stdin))
            *target_id = atoi(tbuf);
    }

    // Use Weapon: show inventory and ask which weapon
    if (choice == 3) {
        Entity& p = state->entities[player_id];
        printf("Your inventory weapons:\n");
        bool disp[MAX_WEAPONS] = {};
        bool any_w = false;
        for (int i = 0; i < MAX_INVENTORY; i++) {
            int w = p.inventory[i];
            if (w != WEAPON_NONE && !disp[w]) {
                printf("  ID %d: %s (%d dmg)\n", w, WEAPONS[w].name, WEAPONS[w].damage);
                disp[w] = true;
                any_w = true;
            }
        }
        if (!any_w) { printf("  (no weapons in inventory)\n"); return ACTION_SKIP; }
        printf("Weapon ID: ");
        fflush(stdout);
        char wbuf[8];
        if (fgets(wbuf, sizeof(wbuf), stdin))
            *weapon_id = atoi(wbuf);
    }

    // Swap In: show storage and ask which weapon to bring back
    if (choice == 4) {
        Entity& p = state->entities[player_id];
        if (p.storage_count == 0) {
            printf("Long-term storage is empty — skipping turn.\n");
            return ACTION_SKIP;
        }
        printf("Weapons in long-term storage:\n");
        for (int i = 0; i < p.storage_count; i++) {
            int w = p.long_term_storage[i];
            printf("  ID %d: %s (%d dmg, %d slots)\n",
                   w, WEAPONS[w].name, WEAPONS[w].damage, WEAPONS[w].slots);
        }
        printf("Weapon ID to swap in: ");
        fflush(stdout);
        char wbuf[8];
        if (fgets(wbuf, sizeof(wbuf), stdin))
            *weapon_id = atoi(wbuf);
    }

    switch (choice) {
        case 1: return ACTION_STRIKE;
        case 2: return ACTION_EXHAUST;
        case 3: return ACTION_USE_WEAPON;
        case 4: return ACTION_SWAP_IN;
        case 5: return ACTION_HEAL;
        case 6: return ACTION_SKIP;
        case 7: return ACTION_ULTIMATE;
        case 8: {
            bool free_art = false;
            for (int a = 0; a < NUM_ARTIFACTS; a++)
                if (state->artifact_table.exists[a] && state->artifact_table.owner[a] == -1)
                    { free_art = true; break; }
            return (state->dropped_weapon_id != WEAPON_NONE || free_art) ? ACTION_PICKUP : ACTION_SKIP;
        }
        case 9: return ACTION_QUIT;
        default:
            printf("Invalid choice — skipping.\n");
            return ACTION_SKIP;
    }
}

void* player_thread_func(void* arg) {
    PlayerThreadArgs* thread_args = static_cast<PlayerThreadArgs*>(arg);
    GameState* state     = thread_args->state;
    int        player_id = thread_args->player_id;

    // Register stun signal handlers for this thread
    struct sigaction sa_usr1 = {};
    sa_usr1.sa_handler = handle_sigusr1_hip;
    sigemptyset(&sa_usr1.sa_mask);
    sigaction(SIGUSR1, &sa_usr1, nullptr);

    struct sigaction sa_alrm = {};
    sa_alrm.sa_handler = handle_sigalrm_hip;
    sigemptyset(&sa_alrm.sa_mask);
    sigaction(SIGALRM, &sa_alrm, nullptr);

    while (state->game_running) {
        // Block until arbiter grants this player's turn
        sem_wait(&state->entities[player_id].turn_ready);
        if (!state->game_running) break;

        if (g_hip_stunned) {
            printf("[Player %d] Stunned! Turn skipped.\n", player_id);
            submit_action(state, player_id, ACTION_SKIP, -1, WEAPON_NONE);
            continue;
        }

        // Only this player's thread should prompt when it's this player's turn
        if (state->current_turn_entity != player_id) continue;

        // Hold the stdin lock for the entire input sequence.
        // Re-check current_turn_entity after acquiring it — another thread
        // may have raced past the check above and claimed stdin first.
        pthread_mutex_lock(&g_stdin_mutex);
        if (state->current_turn_entity != player_id) {
            pthread_mutex_unlock(&g_stdin_mutex);
            continue;
        }

        int target_id = -1, w_id = WEAPON_NONE;
        int action = get_player_action(state, player_id, &target_id, &w_id);
        pthread_mutex_unlock(&g_stdin_mutex);

        // spec §10: quit is signalled by HIP sending SIGTERM to the arbiter.
        // also submit the action so the arbiter's sem_wait(action_full) unblocks
        // cleanly regardless of delivery order.
        if (action == ACTION_QUIT && state->arbiter_pid > 0)
            kill(state->arbiter_pid, SIGTERM);

        submit_action(state, player_id, action, target_id, w_id);
    }

    delete thread_args;
    return nullptr;
}
