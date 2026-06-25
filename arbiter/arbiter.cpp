#include <unistd.h>
#include <sys/wait.h>
#include <pthread.h>
#include <signal.h>
#include <cstdio>
#include <ctime>
#include <cstdlib>
#include <cstring>
#include <cerrno>

#include "state_manager.h"
#include "scheduler.h"
#include "artifact_manager.h"
#include "signal_handler.h"
#include "renderer.h"
#include "inventory.h"
#include "ipc_utils.h"
using namespace std;

// Weapon pool that can randomly spawn on the field when an enemy dies.
// Does NOT include artifact weapons (Solar Core / Lunar Blade) — those
// are part of the global artifact table and obtained separately.
static const int DROP_POOL[]     = {WEAPON_IRON_HALBERD, WEAPON_VENOM_DAGGER,
                                    WEAPON_THUNDERSTAFF,  WEAPON_OBSIDIAN_AXE,
                                    WEAPON_FROSTBOW,      WEAPON_SPLINTER_STICK};
static const int DROP_POOL_SIZE  = 6;

// Reuse a dead enemy slot to bring a new enemy into the fight.
// Never expands num_entities (no ASP thread exists for new slots).
// Never reinitialises the semaphore (it is still valid; ASP thread is
// waiting on it and will wake up when arbiter posts it next turn).
static void try_respawn_enemy(GameState* state) {
    int slot = -1;
    for (int i = state->num_players; i < state->num_entities; i++) {
        if (!state->entities[i].alive) { slot = i; break; }
    }
    if (slot == -1) return; // all slots alive — nothing to reuse yet

    Entity& e      = state->entities[slot];
    e.id           = slot;
    e.type         = ENTITY_ENEMY;
    e.hp           = (ROLL_NUMBER % 100) + (rand() % 151 + 50);
    e.max_hp       = e.hp;
    e.damage       = ((ROLL_NUMBER / 10) % 10) + 10;
    e.speed        = rand() % 21 + 10;
    e.max_stamina  = 150;
    e.stamina      = 0;
    e.alive        = 1;
    e.stunned      = 0;
    e.held_weapon_id = WEAPON_NONE;
    memset(e.inventory,         -1, sizeof(e.inventory));
    memset(e.long_term_storage, -1, sizeof(e.long_term_storage));
    e.storage_count = 0;
    // sem_t is already initialised from init_entities — do NOT reinitialise it.
    // The ASP thread is blocked on sem_wait and will process the turn normally.

    char msg[MAX_LOG_LEN];
    snprintf(msg, sizeof(msg), "New enemy appeared! (slot %d, hp %d, spd %d)",
             slot, e.hp, e.speed);
    append_action_log(state, msg);
}

// Apply one action from the bounded buffer to the game state.
static void execute_action(GameState* state) {
    ActionSlot& act   = state->action_slot;
    Entity&     actor = state->entities[act.entity_id];
    char        msg[MAX_LOG_LEN];

    sem_wait(&state->state_mutex);

    // quit
    if (act.action_type == ACTION_QUIT) {
        state->game_running = 0;
        sem_post(&state->state_mutex);
        append_action_log(state, "Player quit the game.");
        return;
    }

    // strike
    if (act.action_type == ACTION_STRIKE && act.target_id >= 0) {
        Entity& tgt = state->entities[act.target_id];
        tgt.hp -= actor.damage;
        if (tgt.hp < 0) tgt.hp = 0;
        if (tgt.hp == 0) { tgt.alive = 0; state->kills_total++; }
        snprintf(msg, sizeof(msg),
                 "%s %d strikes %s %d for %d dmg (hp now %d)",
                 actor.type == ENTITY_PLAYER ? "Player" : "Enemy", act.entity_id,
                 tgt.type   == ENTITY_PLAYER ? "Player" : "Enemy", act.target_id,
                 actor.damage, tgt.hp);

    // exhaust: reduce stamina and stun target
    } else if (act.action_type == ACTION_EXHAUST && act.target_id >= 0) {
        Entity& tgt = state->entities[act.target_id];
        tgt.stamina -= actor.damage;
        if (tgt.stamina < 0) tgt.stamina = 0;
        snprintf(msg, sizeof(msg),
                 "Player %d exhausts %s %d — STUNNED! (SP now %d)",
                 act.entity_id,
                 tgt.type == ENTITY_PLAYER ? "Player" : "Enemy", act.target_id,
                 tgt.stamina);
        sem_post(&state->state_mutex);
        append_action_log(state, msg);
        // Deliver SIGUSR1 stun to the appropriate process
        if (tgt.type == ENTITY_ENEMY)
            send_stun(state->asp_pid, state, act.target_id);
        else
            send_stun(state->hip_pid, state, act.target_id);
        return;

    // use weapon
    } else if (act.action_type == ACTION_USE_WEAPON && act.target_id >= 0) {
        // Use the weapon the player explicitly chose; fall back to held weapon
        int wid = (act.weapon_id != WEAPON_NONE) ? act.weapon_id
                                                  : actor.held_weapon_id;
        // Validate weapon is in inventory or held
        bool found = (actor.held_weapon_id == wid);
        if (!found) {
            for (int s = 0; s < MAX_INVENTORY && !found; s++)
                if (actor.inventory[s] == wid) found = true;
        }
        if (wid == WEAPON_NONE || !found) {
            snprintf(msg, sizeof(msg), "Entity %d has no weapon to use.", act.entity_id);
        } else {
            Entity& tgt     = state->entities[act.target_id];
            int     wdmg    = WEAPONS[wid].damage;
            tgt.hp -= wdmg;
            if (tgt.hp < 0) tgt.hp = 0;
            if (tgt.hp == 0) { tgt.alive = 0; state->kills_total++; }
            actor.held_weapon_id = wid; // remember selected weapon
            snprintf(msg, sizeof(msg),
                     "%s %d uses %s on %s %d for %d dmg (hp now %d)",
                     actor.type == ENTITY_PLAYER ? "Player" : "Enemy", act.entity_id,
                     WEAPONS[wid].name,
                     state->entities[act.target_id].type == ENTITY_PLAYER ? "Player" : "Enemy",
                     act.target_id, wdmg, tgt.hp);
        }

    // heal
    } else if (act.action_type == ACTION_HEAL) {
        int amount = actor.max_hp / 10;
        actor.hp  += amount;
        if (actor.hp > actor.max_hp) actor.hp = actor.max_hp;
        snprintf(msg, sizeof(msg), "Player %d heals +%d hp (hp now %d)",
                 act.entity_id, amount, actor.hp);

    // skip
    } else if (act.action_type == ACTION_SKIP) {
        snprintf(msg, sizeof(msg), "%s %d skips turn.",
                 actor.type == ENTITY_PLAYER ? "Player" : "Enemy", act.entity_id);

    // swap in
    } else if (act.action_type == ACTION_SWAP_IN) {
        if (swap_in_weapon(&actor, act.weapon_id))
            snprintf(msg, sizeof(msg), "Player %d swaps in %s from storage.",
                     act.entity_id, WEAPONS[act.weapon_id].name);
        else
            snprintf(msg, sizeof(msg), "Player %d swap-in failed — weapon not in storage.",
                     act.entity_id);

    // pick up weapon or artifact from field
    } else if (act.action_type == ACTION_PICKUP) {
        if (state->dropped_weapon_id != WEAPON_NONE) {
            // Pick up the dropped regular weapon
            int dw = state->dropped_weapon_id;
            bool placed = false;
            if (has_inventory_space(&actor, dw)) {
                first_fit_allocate(&actor, dw);
                placed = true;
            } else {
                placed = (swap_out_weapons(&actor, dw) != 0);
            }
            if (placed) {
                actor.held_weapon_id     = dw;
                state->dropped_weapon_id = WEAPON_NONE;
                snprintf(msg, sizeof(msg), "Player %d picks up %s!",
                         act.entity_id, WEAPONS[dw].name);
            } else {
                snprintf(msg, sizeof(msg), "Player %d — no room for %s (inventory and storage full).",
                         act.entity_id, WEAPONS[dw].name);
            }
        } else {
            // Try to pick up the first free artifact from the artifact table.
            // Release state_mutex before taking artifact_mutex to preserve lock order.
            sem_post(&state->state_mutex);
            int got_art = -1;
            for (int a = 0; a < NUM_ARTIFACTS; a++) {
                if (!state->artifact_table.exists[a]) continue;
                if (state->artifact_table.owner[a] == act.entity_id) continue; // already held
                // resource ordering: attempt this artifact and stop — never skip
                // to a higher-indexed artifact. prevents circular wait: no entity
                // can hold artifact 1 while waiting for artifact 0.
                if (try_acquire_artifact(state, a, act.entity_id))
                    got_art = a;
                break;
            }
            sem_wait(&state->state_mutex);

            if (got_art >= 0) {
                int wid = got_art;
                bool placed = false;
                if (has_inventory_space(&actor, wid)) {
                    first_fit_allocate(&actor, wid);
                    placed = true;
                } else {
                    placed = (swap_out_weapons(&actor, wid) != 0);
                }
                if (placed) {
                    actor.held_weapon_id = wid;
                    snprintf(msg, sizeof(msg), "Player %d picks up %s (artifact)!",
                             act.entity_id, WEAPONS[wid].name);
                } else {
                    // Can't fit it — release ownership immediately
                    release_artifact(state, got_art, act.entity_id);
                    snprintf(msg, sizeof(msg),
                             "Player %d — no inventory space for %s; swap weapons to storage first.",
                             act.entity_id, WEAPONS[wid].name);
                }
            } else {
                snprintf(msg, sizeof(msg), "Player %d — nothing on field to pick up.", act.entity_id);
            }
        }

    // ultimate: both artifacts must be in active inventory (spec section 10)
    } else if (act.action_type == ACTION_ULTIMATE) {
        bool has_solar = false, has_lunar = false;
        for (int s = 0; s < MAX_INVENTORY; s++) {
            if (actor.inventory[s] == WEAPON_SOLAR_CORE)  has_solar = true;
            if (actor.inventory[s] == WEAPON_LUNAR_BLADE) has_lunar = true;
        }
        if (!has_solar || !has_lunar) {
            snprintf(msg, sizeof(msg),
                     "Player %d tried Ultimate — needs Solar Core AND Lunar Blade in inventory!",
                     act.entity_id);
            sem_post(&state->state_mutex);
            append_action_log(state, msg);
            return;
        }
        snprintf(msg, sizeof(msg), "Player %d activates ULTIMATE — ASP frozen for 10 seconds!",
                 act.entity_id);
        sem_post(&state->state_mutex);
        append_action_log(state, msg);
        send_ultimate(state->asp_pid, state);
        return;

    } else {
        snprintf(msg, sizeof(msg), "Entity %d submitted unknown action %d.",
                 act.entity_id, act.action_type);
    }

    sem_post(&state->state_mutex);
    append_action_log(state, msg);

    // Eclipse Relic check (appears after ECLIPSE_RELIC_KILL total kills)
    check_eclipse_relic(state);

    // Post-kill processing when a target was defeated this turn
    if (act.target_id >= 0) {
        Entity& killed = state->entities[act.target_id];
        if (killed.alive == 0 && killed.type == ENTITY_ENEMY) {

            // 50% chance to spawn a random weapon on the field.
            // The enemy's own held weapon is NEVER dropped per spec.
            if (state->dropped_weapon_id == WEAPON_NONE && rand() % 2 == 0) {
                int dw = DROP_POOL[rand() % DROP_POOL_SIZE];
                state->dropped_weapon_id    = dw;
                state->dropped_by_entity    = killed.id;
                state->drop_turns_remaining = 3; // player has 3 turns to pick it up
                char dmsg[MAX_LOG_LEN];
                snprintf(dmsg, sizeof(dmsg),
                         "Enemy %d defeated! %s dropped on field — use action 8 to pick up!",
                         act.target_id, WEAPONS[dw].name);
                append_action_log(state, dmsg);
            } else if (state->dropped_weapon_id == WEAPON_NONE) {
                char dmsg[MAX_LOG_LEN];
                snprintf(dmsg, sizeof(dmsg), "Enemy %d defeated. No weapon dropped.", act.target_id);
                append_action_log(state, dmsg);
            }

            // Respawn a new enemy in a dead slot to keep the 10-kill goal reachable
            try_respawn_enemy(state);
        }
    }

    // Weapon drop timer — count down only on player actions so enemies don't
    // eat up the window. When it expires the weapon goes to a random living enemy.
    if (state->dropped_weapon_id != WEAPON_NONE &&
        state->entities[act.entity_id].type == ENTITY_PLAYER) {
        state->drop_turns_remaining--;
        if (state->drop_turns_remaining <= 0) {
            int living[MAX_ENTITIES];
            int nliving = 0;
            for (int i = state->num_players; i < state->num_entities; i++)
                if (state->entities[i].alive) living[nliving++] = i;

            char amsg[MAX_LOG_LEN];
            if (nliving > 0) {
                int winner = living[rand() % nliving];
                state->entities[winner].held_weapon_id = state->dropped_weapon_id;
                snprintf(amsg, sizeof(amsg), "Enemy %d picked up the %s!",
                         winner, WEAPONS[state->dropped_weapon_id].name);
            } else {
                snprintf(amsg, sizeof(amsg), "Dropped %s disappeared (no enemies to pick it up).",
                         WEAPONS[state->dropped_weapon_id].name);
            }
            state->dropped_weapon_id = WEAPON_NONE;
            append_action_log(state, amsg);
        }
    }
}

// Fork and exec hip and asp; arbiter keeps their PIDs for signals and waitpid.
static void spawn_processes(GameState* state) {
    pid_t hip_pid = fork();
    if (hip_pid == 0) {
        execl("./hip/hip", "hip", nullptr);
        perror("execl hip failed");
        _exit(1);
    }
    if (hip_pid < 0) { perror("fork hip"); return; }
    state->hip_pid = hip_pid;

    pid_t asp_pid = fork();
    if (asp_pid == 0) {
        execl("./asp/asp", "asp", nullptr);
        perror("execl asp failed");
        _exit(1);
    }
    if (asp_pid < 0) { perror("fork asp"); return; }
    state->asp_pid = asp_pid;

    printf("[arbiter] hip pid=%d  asp pid=%d\n", hip_pid, asp_pid);
}

// Ticks stamina every real second, independent of whether game_loop is blocked
// on player input.  Runs as a detached background thread so enemies are never
// starved by slow human players.
static void* stamina_tick_thread(void* arg) {
    GameState* state = static_cast<GameState*>(arg);
    while (state->game_running) {
        sleep(1);
        if (state->game_running)
            tick_all_stamina(state);
    }
    return nullptr;
}

// Main scheduler loop — runs until game ends or player quits.
static void game_loop(GameState* state) {
    while (state->game_running && !g_quit_requested) {

        // clear expired stuns — iterate backwards so removal doesn't skip entries
        time_t now = time(nullptr);
        for (int i = g_num_stunned - 1; i >= 0; i--) {
            if (now - g_stun_start_times[i] >= 3) {
                state->entities[g_stunned_entity_ids[i]].stunned = 0;
                g_stunned_entity_ids[i] = g_stunned_entity_ids[--g_num_stunned];
                g_stun_start_times[i]   = g_stun_start_times[g_num_stunned];
            }
        }

        int next_id = get_next_ready_entity(state);
        if (next_id == -1) {
            usleep(50000); // 50 ms sleep — keeps CPU idle while waiting
            continue;
        }

        state->current_turn_entity = next_id;
        Entity& actor = state->entities[next_id];

        // While Ultimate is active ASP is frozen — auto-skip enemy turns so we
        // never block on sem_wait(action_full) waiting for a frozen process.
        if (g_ultimate_active && actor.type == ENTITY_ENEMY) {
            reset_stamina(state, next_id, ACTION_SKIP);
            continue;
        }

        // Reset alarm flag for every entity's turn (not just enemies).
        // A stale g_alarm_fired from the Ultimate 10s timer or a previous NPC
        // timeout must not bleed into the current turn's timeout check.
        g_alarm_fired = 0;

        // 3-second NPC timeout: if ASP doesn't respond, treat it as Skip.
        // Track whether we set an alarm so we only cancel OUR alarm, never the
        // Ultimate's 10-second alarm(10) which is also delivered via SIGALRM.
        bool set_npc_alarm = (actor.type == ENTITY_ENEMY && !g_ultimate_active);
        if (set_npc_alarm) alarm(3);

        sem_post(&actor.turn_ready);   // wake the hip/asp thread that owns this entity
        // Retry sem_wait on EINTR unless it's the NPC timeout alarm.
        // The Ultimate's SIGALRM must not break a player's wait.
        while (sem_wait(&state->action_full) == -1 && errno == EINTR) {
            if (g_alarm_fired || g_quit_requested) break;
        }
        if (set_npc_alarm) alarm(0);   // cancel NPC timeout — never touch Ultimate timer

        if (g_quit_requested) break;

        // If NPC timeout fired before asp submitted, insert a Skip
        if (g_alarm_fired && state->action_slot.ready == 0) {
            state->action_slot.entity_id   = next_id;
            state->action_slot.action_type = ACTION_SKIP;
            state->action_slot.target_id   = -1;
            state->action_slot.weapon_id   = WEAPON_NONE;
            state->action_slot.ready       = 1;
        }

        // Save action type before releasing the slot (hip/asp may overwrite it immediately)
        int saved_action = state->action_slot.action_type;

        execute_action(state);

        state->action_slot.ready = 0;
        sem_post(&state->action_empty); // slot is free again

        reset_stamina(state, next_id, saved_action);
        check_game_over(state);
    }
}

static int prompt_player_count() {
    int count = 0;
    while (count < 1 || count > 4) {
        printf("=== CHRONO RIFT ===\n");
        printf("Select your party size (1-4): ");
        fflush(stdout);
        char buf[8];
        if (!fgets(buf, sizeof(buf), stdin)) return 1;
        count = atoi(buf);
        if (count < 1 || count > 4)
            printf("Invalid. Enter a number from 1 to 4.\n");
    }
    return count;
}

int main() {
    register_signal_handlers();

    int num_players = prompt_player_count();

    GameState* state = init_shared_memory();
    if (!state) return 1;
    g_state = state;
    state->arbiter_pid = getpid();

    // Enemy count: random 2-9 per run, using wall-clock time so it varies
    // even though srand(ROLL_NUMBER) fixes all other randomized values.
    int num_enemies = 2 + (int)(time(nullptr) % 8);
    if (num_players + num_enemies > MAX_ENTITIES - 1)
        num_enemies = MAX_ENTITIES - 1 - num_players;

    printf("[arbiter] starting with %d players, %d enemies\n", num_players, num_enemies);

    init_entities(state, num_players, num_enemies);

    // Background thread: tick stamina every real second regardless of player input latency
    pthread_t tick_thread;
    pthread_create(&tick_thread, nullptr, stamina_tick_thread, state);
    pthread_detach(tick_thread);

    // Background thread: detect circular artifact waits (deadlock)
    pthread_t deadlock_thread;
    pthread_create(&deadlock_thread, nullptr, deadlock_detector_thread, state);
    pthread_detach(deadlock_thread);

    // Background thread: SFML renderer reads a snapshot, never touches sem_t directly
    pthread_t render_thread;
    pthread_create(&render_thread, nullptr, render_thread_func, state);
    pthread_detach(render_thread);

    spawn_processes(state);
    game_loop(state);

    // shutdown
    stop_renderer();
    state->game_running = 0;

    // Wake any threads still blocked on turn_ready so they can exit cleanly
    for (int i = 0; i < state->num_entities; i++)
        sem_post(&state->entities[i].turn_ready);

    kill(state->hip_pid, SIGTERM);
    kill(state->asp_pid, SIGTERM);
    waitpid(state->hip_pid, nullptr, 0);
    waitpid(state->asp_pid, nullptr, 0);

    destroy_shared_memory(state);
    printf("[arbiter] game over. goodbye.\n");
    return 0;
}
