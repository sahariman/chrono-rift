#pragma once
#include <semaphore.h>

#define ROLL_NUMBER 645 // for roll no requirements
#define SHM_NAME "/chrono_rift_shm" //shared memory identifier

#define MAX_ENTITIES 14 // enemies + players (max 9 enemies + 4 players + spare)
#define MAX_INVENTORY 20 // of one entity
#define MAX_STORAGE 10 //if inventory is full
#define MAX_WEAPONS 8 // 8 weapons in game
#define MAX_LOG_LEN 256 // log appearing at side
#define MAX_LOG_ENTRIES 30
#define NUM_ARTIFACTS 3 // 0=solar core  1=lunar blade  2=eclipse relic
#define WIN_KILL_COUNT 10 // game terminating thing
#define ECLIPSE_RELIC_KILL 5 // eclipse relic appears after this many kills

// weapon identifiers
#define WEAPON_NONE -1
#define WEAPON_SOLAR_CORE 0
#define WEAPON_LUNAR_BLADE 1
#define WEAPON_IRON_HALBERD 2
#define WEAPON_VENOM_DAGGER 3
#define WEAPON_THUNDERSTAFF 4
#define WEAPON_OBSIDIAN_AXE 5
#define WEAPON_FROSTBOW 6
#define WEAPON_SPLINTER_STICK 7

//action identifiers
#define ACTION_NONE 0
#define ACTION_STRIKE 1
#define ACTION_EXHAUST 2
#define ACTION_USE_WEAPON 3
#define ACTION_SWAP_IN 4
#define ACTION_HEAL 5
#define ACTION_SKIP 6
#define ACTION_ULTIMATE 7
#define ACTION_PICKUP 8
#define ACTION_QUIT 9

// entity type identifiers
#define ENTITY_PLAYER 0
#define ENTITY_ENEMY 1

struct WeaponInfo {
  const char *name;
  int slots;
  int damage;
};

inline const WeaponInfo WEAPONS[MAX_WEAPONS] = {
    {"Solar Core", 10, 95},  {"Lunar Blade", 10, 90},   {"Iron Halberd", 7, 55},
    {"Venom Dagger", 4, 30}, {"Thunderstaff", 6, 50},   {"Obsidian Axe", 5, 45},
    {"Frostbow", 6, 48},     {"Splinter Stick", 2, 12},
};


struct Entity {
  int id;
  int type; // entity_player or entity_enemy
  int hp; //current
  int max_hp; // cant exceed
  int damage; // personal damage (without weapon)
  int speed; // to restore stamina
  int stamina;
  int max_stamina; // for turn
  int alive;                          // 1 = alive, 0 = dead
  int stunned;                        // 1 = currently stunned
  int inventory[MAX_INVENTORY];       // weapon id per slot, -1 = free
  int held_weapon_id;                 // weapon currently selected (-1 = none)
  int long_term_storage[MAX_STORAGE]; // swapped-out weapon ids
  int storage_count;
  sem_t turn_ready; // arbiter posts when it's this entity's turn
};

struct ActionSlot {
  int entity_id;
  int action_type;
  int target_id;
  int weapon_id; // used for use_weapon, swap_in, pickup
  int ready;     
};

struct ArtifactTable {
  int exists[NUM_ARTIFACTS]; // 1 = artifact is in the game
  int owner[NUM_ARTIFACTS];  // entity_id holding it, -1 = free
};

struct GameState {
  // semaphores
  sem_t state_mutex;    // readers-writers: guards full game state
  sem_t action_full;    // producer-consumer: action ready to consume (init 0)
  sem_t action_empty;   // producer-consumer: slot free to write (init 1)
  sem_t action_mutex;   // producer-consumer: mutual exclusion on buffer
  sem_t artifact_mutex; // guards artifacttable

  // entities
  int num_players;
  int num_entities;
  Entity entities[MAX_ENTITIES];

  // bounded buffer (single action slot)
  ActionSlot action_slot;

  // artifact table (global resource table)
  ArtifactTable artifact_table;

  // process ids
  int arbiter_pid;
  int hip_pid;
  int asp_pid;

  // game status
  int game_running;        // 1 = in progress, 0 = ended
  int kills_total;         // total enemies killed
  int current_turn_entity; // entity_id whose turn is active

  // weapon drop
  int dropped_weapon_id; // -1 = nothing dropped
  int dropped_by_entity;
  int drop_turns_remaining; // auto-clears when reaches 0

  // per-entity artifact wait (for deadlock detection): -1 = not waiting
  int waiting_for_artifact[MAX_ENTITIES];

  // action log
  char action_log[MAX_LOG_ENTRIES][MAX_LOG_LEN];
  int log_head;
  int log_count;
};
