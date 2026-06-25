#pragma once
#include "game_state.h"
using namespace std;

// display-only snapshot 
struct RenderSnapshot {
    int    num_entities;
    int    num_players;
    int    game_running;
    int    current_turn_entity;
    int    dropped_weapon_id;
    int    kills_total;
    struct EntityView {
        int id, type, hp, max_hp, stamina, max_stamina;
        int alive, stunned;
        int held_weapon_id;
        int inventory[MAX_INVENTORY];
        int long_term_storage[MAX_STORAGE];
        int storage_count;
        int damage;
        int speed;
    } entities[MAX_ENTITIES];
    int artifact_exists[NUM_ARTIFACTS];
    int artifact_owner[NUM_ARTIFACTS];
    char action_log[MAX_LOG_ENTRIES][MAX_LOG_LEN];
    int  log_head;
    int  log_count;
};

void* render_thread_func(void* arg);

void stop_renderer();

extern volatile int g_render_running;
