#pragma once
#include "game_state.h"
using namespace std;

int first_fit_allocate(Entity* e, int weapon_id);

int swap_out_weapons(Entity* e, int weapon_id);

int swap_in_weapon(Entity* e, int weapon_id);

void remove_from_inventory(Entity* e, int weapon_id);

int count_used_slots(const Entity* e);

int has_inventory_space(const Entity* e, int weapon_id);
