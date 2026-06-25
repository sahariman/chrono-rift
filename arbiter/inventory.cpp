#include "inventory.h"
using namespace std;

// Place weapon_id in the first contiguous free block that fits.
// Returns the block start index, or -1 if no space found.
int first_fit_allocate(Entity* e, int weapon_id) {
    int required = WEAPONS[weapon_id].slots;
    int consecutive = 0, block_start = -1;
    for (int i = 0; i < MAX_INVENTORY; i++) {
        if (e->inventory[i] == WEAPON_NONE) {
            if (consecutive == 0) block_start = i;
            if (++consecutive >= required) {
                for (int j = block_start; j < block_start + required; j++)
                    e->inventory[j] = weapon_id;
                return block_start;
            }
        } else {
            consecutive = 0;
            block_start = -1;
        }
    }
    return -1;
}

// Remove only the FIRST contiguous block of weapon_id from inventory.
// Handles multiple copies correctly (only removes one copy).
void remove_from_inventory(Entity* e, int weapon_id) {
    int required = WEAPONS[weapon_id].slots;
    int consecutive = 0, block_start = -1;
    for (int i = 0; i < MAX_INVENTORY; i++) {
        if (e->inventory[i] == weapon_id) {
            if (consecutive == 0) block_start = i;
            if (++consecutive == required) {
                for (int j = block_start; j < block_start + required; j++)
                    e->inventory[j] = WEAPON_NONE;
                break;
            }
        } else {
            consecutive = 0;
            block_start = -1;
        }
    }
    // Clear held_weapon_id only if no copies remain in inventory
    if (e->held_weapon_id == weapon_id) {
        bool still_has = false;
        for (int i = 0; i < MAX_INVENTORY; i++)
            if (e->inventory[i] == weapon_id) { still_has = true; break; }
        if (!still_has) e->held_weapon_id = WEAPON_NONE;
    }
}

// Swap out the minimum number of weapons to make room for weapon_id.
// Calls first_fit_allocate internally — caller must NOT call it again.
// Returns 1 if weapon was successfully placed, 0 if storage is full.
int swap_out_weapons(Entity* e, int weapon_id) {
    for (int attempt = 0; attempt < MAX_INVENTORY; attempt++) {
        // Find any weapon in inventory that is not weapon_id
        int evict_id = WEAPON_NONE;
        for (int i = 0; i < MAX_INVENTORY; i++) {
            if (e->inventory[i] != WEAPON_NONE && e->inventory[i] != weapon_id) {
                evict_id = e->inventory[i];
                break;
            }
        }
        if (evict_id == WEAPON_NONE) return 0;  // nothing left to evict
        if (e->storage_count >= MAX_STORAGE) return 0;  // storage full

        e->long_term_storage[e->storage_count++] = evict_id;
        remove_from_inventory(e, evict_id);

        if (first_fit_allocate(e, weapon_id) != -1)
            return 1;  // placed successfully
    }
    return 0;
}

// Move a weapon from long-term storage back into the primary inventory.
// Returns 1 on success, 0 if weapon not in storage or cannot be placed.
int swap_in_weapon(Entity* e, int weapon_id) {
    int storage_idx = -1;
    for (int i = 0; i < e->storage_count; i++) {
        if (e->long_term_storage[i] == weapon_id) { storage_idx = i; break; }
    }
    if (storage_idx == -1) return 0;

    bool placed = false;
    if (first_fit_allocate(e, weapon_id) != -1) {
        placed = true;
    } else {
        placed = (swap_out_weapons(e, weapon_id) != 0);
    }
    if (!placed) return 0;

    // Remove from storage (swap with last element)
    e->long_term_storage[storage_idx] = e->long_term_storage[--e->storage_count];
    return 1;
}

int count_used_slots(const Entity* e) {
    int used = 0;
    for (int i = 0; i < MAX_INVENTORY; i++)
        if (e->inventory[i] != WEAPON_NONE) used++;
    return used;
}

int has_inventory_space(const Entity* e, int weapon_id) {
    int required = WEAPONS[weapon_id].slots;
    int consecutive = 0;
    for (int i = 0; i < MAX_INVENTORY; i++) {
        if (e->inventory[i] == WEAPON_NONE) {
            if (++consecutive >= required) return 1;
        } else {
            consecutive = 0;
        }
    }
    return 0;
}
