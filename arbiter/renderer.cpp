#include "renderer.h"
#include <SFML/Graphics.hpp>
#include <cstring>
#include <cstdio>
#include <cmath>
using namespace sf;

volatile int g_render_running = 1;
static RenderSnapshot g_snap;
static const char* PATH_FONT = "arbiter/font.otf";
static const char* PATH_BG   = "arbiter/background.png";

#define NUM_PLAYER_SPRITES 4
#define NUM_ENEMY_SPRITES  6

static Texture player_textures[NUM_PLAYER_SPRITES];
static bool    player_tex_ok[NUM_PLAYER_SPRITES];
static Texture enemy_textures[NUM_ENEMY_SPRITES];
static bool    enemy_tex_ok[NUM_ENEMY_SPRITES];
static int     entity_sprite_map[MAX_ENTITIES];
static int     entity_was_alive[MAX_ENTITIES];

// layout — matches demo.cpp
static const int WIN_W   = 1600;
static const int WIN_H   = 900;
static const int HUD_H   = 140;
static const int FIELD_H = WIN_H - HUD_H;   // 760

// colour palette
static const Color C_HUD_BG  {7,   5,  16, 248};
static const Color C_HUD_BDR {75,  55, 105};
static const Color C_LOG_BG  {5,   3,  14, 210};
static const Color C_LOG_BDR {55,  38,  80, 200};
static const Color C_HP_FG   {55,  200,  75};
static const Color C_HP_BG_S {15,   45,  20};
static const Color C_HP_EFG  {210,  50,  50};
static const Color C_HP_EBG  {55,   15,  15};
static const Color C_SP_FG   {50,  100, 220};
static const Color C_SP_BG_S {15,   25,  60};
static const Color C_ACTIVE  {255, 230,  80};
static const Color C_TEXT    {200, 200, 200};
static const Color C_DIM     {130, 130, 130};

static const char* ARTIFACT_NAMES[] = {"Solar Core", "Lunar Blade", "Eclipse Relic"};

// snapshot

static void take_snapshot(GameState* state) {
    sem_wait(&state->state_mutex);
    g_snap.num_entities        = state->num_entities;
    g_snap.num_players         = state->num_players;
    g_snap.game_running        = state->game_running;
    g_snap.current_turn_entity = state->current_turn_entity;
    g_snap.dropped_weapon_id   = state->dropped_weapon_id;
    g_snap.kills_total         = state->kills_total;
    g_snap.log_head            = state->log_head;
    g_snap.log_count           = state->log_count;
    for (int i = 0; i < state->num_entities; i++) {
        const Entity& s = state->entities[i];
        auto& d         = g_snap.entities[i];
        d.id             = s.id;
        d.type           = s.type;
        d.hp             = s.hp;
        d.max_hp         = s.max_hp;
        d.stamina        = s.stamina;
        d.max_stamina    = s.max_stamina;
        d.alive          = s.alive;
        d.stunned        = s.stunned;
        d.held_weapon_id = s.held_weapon_id;
        d.storage_count  = s.storage_count;
        d.damage         = s.damage;
        d.speed          = s.speed;
        memcpy(d.inventory,         s.inventory,         sizeof(s.inventory));
        memcpy(d.long_term_storage, s.long_term_storage, sizeof(s.long_term_storage));
    }
    for (int a = 0; a < NUM_ARTIFACTS; a++) {
        g_snap.artifact_exists[a] = state->artifact_table.exists[a];
        g_snap.artifact_owner[a]  = state->artifact_table.owner[a];
    }
    memcpy(g_snap.action_log, state->action_log, sizeof(state->action_log));
    sem_post(&state->state_mutex);
}

// primitive helpers

static void draw_bar(RenderWindow& w, float x, float y, float bw, float bh,
                     float ratio, Color fill, Color bg) {
    RectangleShape back({bw, bh});
    back.setPosition(x, y);
    back.setFillColor(bg);
    w.draw(back);
    if (ratio > 0.f) {
        float c = ratio < 1.f ? ratio : 1.f;
        RectangleShape front({bw * c, bh});
        front.setPosition(x, y);
        front.setFillColor(fill);
        w.draw(front);
    }
}

static void draw_text(RenderWindow& w, Font& f, const char* txt,
                      float x, float y, unsigned sz, Color col, bool bold = false) {
    Text t(txt, f, sz);
    t.setPosition(x, y);
    t.setFillColor(col);
    if (bold) t.setStyle(Text::Bold);
    w.draw(t);
}

static void draw_sprite(RenderWindow& w, Texture& tex, bool loaded,
                        float x, float y, float sz, Color tint = Color::White) {
    if (loaded) {
        Sprite spr(tex);
        auto ts = tex.getSize();
        float scale = sz / float(ts.x > ts.y ? ts.x : ts.y);
        spr.setScale(scale, scale);
        spr.setPosition(x, y);
        spr.setColor(tint);
        w.draw(spr);
    } else {
        RectangleShape ph({sz, sz});
        ph.setPosition(x, y);
        ph.setFillColor(tint == Color::White ? Color(100, 80, 160) : tint);
        w.draw(ph);
    }
}

// action log overlay (upper-right)

static void draw_action_log(RenderWindow& w, Font& f) {
    const float LX = WIN_W - 330.f, LY = 10.f;
    const float LW = 315.f, LH = 240.f;

    RectangleShape bg({LW, LH});
    bg.setPosition(LX, LY);
    bg.setFillColor(C_LOG_BG);
    bg.setOutlineThickness(1.5f);
    bg.setOutlineColor(C_LOG_BDR);
    w.draw(bg);

    draw_text(w, f, "ACTION LOG", LX + 8.f, LY + 6.f, 14, Color(170, 140, 215), true);

    RectangleShape sep({LW - 8.f, 1.f});
    sep.setPosition(LX + 4.f, LY + 24.f);
    sep.setFillColor(Color(55, 38, 80, 180));
    w.draw(sep);

    const float LINE_H = 20.f;
    int max_lines = (int)((LH - 28.f) / LINE_H);
    int start = g_snap.log_count > max_lines ? g_snap.log_count - max_lines : 0;

    for (int i = start; i < g_snap.log_count; i++) {
        int idx = (g_snap.log_head + i) % MAX_LOG_ENTRIES;
        float ly = LY + 28.f + (i - start) * LINE_H;
        const char* entry = g_snap.action_log[idx];

        Color col = C_TEXT;
        if (strstr(entry, "GAME OVER") || strstr(entry, "Eclipse") || strstr(entry, "appeared"))
            col = Color{241, 196, 15};
        else if (strstr(entry, "ULTIMATE"))
            col = Color{241, 196, 15};
        else if (strstr(entry, "deadlock"))
            col = Color{231, 76, 60};
        else if (strstr(entry, "defeated") || strstr(entry, "DEAD"))
            col = Color{110, 110, 110};
        else if (strstr(entry, "Enemy") || strstr(entry, "enemy") || strstr(entry, "Stun"))
            col = Color{230, 110, 110};
        else if (strstr(entry, "heal") || strstr(entry, "Heal") || strstr(entry, "picks up"))
            col = Color{140, 225, 145};
        else if (strstr(entry, "dropped") || strstr(entry, "WEAPON ON FIELD") || strstr(entry, "pick up"))
            col = Color{255, 180, 50};

        char clipped[52];
        snprintf(clipped, sizeof(clipped), "%.50s", entry);
        draw_text(w, f, clipped, LX + 8.f, ly, 11, col);
    }
}

// weapon on field: large pulsing notice in the battlefield

static void draw_weapon_notice(RenderWindow& w, Font& f, float pulse) {
    if (g_snap.dropped_weapon_id == WEAPON_NONE) return;

    char txt[72];
    snprintf(txt, sizeof(txt), "WEAPON ON FIELD:  %s  —  Press 8 in terminal to pick up!",
             WEAPONS[g_snap.dropped_weapon_id].name);

    const float NW = 700.f, NH = 36.f;
    float nx = WIN_W / 2.f - NW / 2.f;
    float ny = (float)FIELD_H * 0.49f - NH / 2.f;

    // pulsing border glow
    Uint8 alpha = (Uint8)(160 + 90 * pulse);
    RectangleShape box({NW, NH});
    box.setPosition(nx, ny);
    box.setFillColor(Color(60, 20, 5, 220));
    box.setOutlineThickness(2.f);
    box.setOutlineColor(Color(255, 140, 30, alpha));
    w.draw(box);

    draw_text(w, f, txt, nx + 10.f, ny + 8.f, 13, Color(255, 190, 60, alpha), true);
}

// enemies: upper field

static void draw_enemies(RenderWindow& w, Font& f, float pulse) {
    int ne = g_snap.num_entities - g_snap.num_players;
    if (ne <= 0) {
        draw_text(w, f, "No enemies remaining.", WIN_W / 2.f - 130.f,
                  FIELD_H * 0.20f, 18, C_DIM);
        return;
    }

    // Keep enemies in the top half and to the left of the action log (x < 1270).
    const float ENEMY_W = WIN_W - 340.f;   // 1260 — log starts at ~1270
    float sz   = ne <= 4 ? 88.f : ne <= 6 ? 72.f : 60.f;
    int   cols = ne <= 5 ? ne : 5;
    int   rows = (ne + cols - 1) / cols;
    float cell_w = ENEMY_W / cols;
    float max_h  = (float)FIELD_H * 0.44f;
    float cell_h = max_h / rows;

    int ei = 0;
    for (int si = g_snap.num_players; si < g_snap.num_entities; si++, ei++) {
        auto& e   = g_snap.entities[si];
        int   col = ei % cols;
        int   row = ei / cols;

        float cx = col * cell_w + cell_w * 0.5f;
        float cy = 35.f + row * cell_h + sz * 0.5f;
        float ex = cx - sz * 0.5f;
        float ey = cy - sz * 0.5f;
        bool  active = (g_snap.current_turn_entity == e.id);

        // targeting reticle (pulsing red ring on active enemy)
        if (active && e.alive) {
            float r = sz * 0.62f;
            CircleShape ring(r);
            ring.setOrigin(r, r);
            ring.setPosition(cx, cy);
            ring.setFillColor(Color::Transparent);
            ring.setOutlineThickness(3.5f);
            ring.setOutlineColor(Color(255, 80, 80, (Uint8)(130 + 120 * pulse)));
            w.draw(ring);
            draw_text(w, f, "TARGET", cx - 30.f, ey - 26.f, 13,
                      Color(255, 110, 110, (Uint8)(190 + 60 * pulse)), true);
        }

        // sprite (dimmed when dead)
        Color tint = e.alive ? Color::White : Color(90, 90, 90, 100);
        int   mi   = entity_sprite_map[e.id < MAX_ENTITIES ? e.id : 0] % NUM_ENEMY_SPRITES;
        draw_sprite(w, enemy_textures[mi], enemy_tex_ok[mi], ex, ey, sz, tint);

        // DEAD label
        if (!e.alive)
            draw_text(w, f, "DEAD", cx - 22.f, cy - 11.f, 18,
                      Color(200, 60, 60, 210), true);

        // STUNNED badge
        if (e.stunned && e.alive) {
            RectangleShape badge({70.f, 18.f});
            badge.setPosition(cx - 35.f, ey - 22.f);
            badge.setFillColor(Color(220, 185, 0, 220));
            w.draw(badge);
            draw_text(w, f, "STUNNED", cx - 33.f, ey - 22.f, 12, Color(20, 15, 0), true);
        }

        // bars + info below sprite
        float bw = sz + 20.f;
        float bx = cx - bw * 0.5f;
        float by = ey + sz + 5.f;

        char nm[22];
        snprintf(nm, sizeof(nm), "Enemy %d", e.id);
        draw_text(w, f, nm, bx, by, 13, active ? C_ACTIVE : Color(220, 200, 255));
        by += 17.f;

        // HP bar
        float hr = e.max_hp > 0 ? (float)e.hp / e.max_hp : 0.f;
        draw_bar(w, bx, by, bw, 8, hr, C_HP_EFG, C_HP_EBG);
        char hpstr[24];
        snprintf(hpstr, sizeof(hpstr), "%d/%d", e.hp, e.max_hp);
        draw_text(w, f, hpstr, bx + bw + 5.f, by - 2.f, 11, Color(180, 140, 140));
        by += 12.f;

        // SP bar
        float sr = e.max_stamina > 0 ? (float)e.stamina / e.max_stamina : 0.f;
        draw_bar(w, bx, by, bw, 6, sr, C_SP_FG, C_SP_BG_S);
        by += 10.f;

        // weapon name (if any)
        if (e.held_weapon_id != WEAPON_NONE) {
            char wn[30];
            snprintf(wn, sizeof(wn), "W: %s", WEAPONS[e.held_weapon_id].name);
            draw_text(w, f, wn, bx, by, 11, Color(170, 150, 210));
            by += 14.f;
        }

        char ds[26];
        snprintf(ds, sizeof(ds), "Dmg:%d  Spd:%d", e.damage, e.speed);
        draw_text(w, f, ds, bx, by, 11, C_DIM);
    }
}

// players: lower field

static void draw_players(RenderWindow& w, Font& f, float pulse, float slow_pulse) {
    int np = g_snap.num_players;
    if (np == 0) return;

    const float SZ     = 100.f;
    const float BASE_Y = (float)FIELD_H * 0.54f;
    float cell_w = (float)WIN_W / np;

    for (int i = 0; i < np; i++) {
        auto& p    = g_snap.entities[i];
        bool  active = (g_snap.current_turn_entity == p.id);
        float cx   = i * cell_w + cell_w * 0.5f;
        float px   = cx - SZ * 0.5f;
        float py   = BASE_Y;

        // gold glow ring for active player
        if (active && p.alive) {
            float r = SZ * 0.62f;
            CircleShape glow(r);
            glow.setOrigin(r, r);
            glow.setPosition(cx, py + SZ * 0.5f);
            glow.setFillColor(Color(255, 220, 50, (Uint8)(10 + 20 * pulse)));
            glow.setOutlineThickness(3.5f);
            glow.setOutlineColor(Color(255, 220, 50, (Uint8)(140 + 115 * pulse)));
            w.draw(glow);
        }

        // sprite
        int mi = entity_sprite_map[p.id < MAX_ENTITIES ? p.id : 0] % NUM_PLAYER_SPRITES;
        draw_sprite(w, player_textures[mi], player_tex_ok[mi], px, py, SZ);

        // DEAD label
        if (!p.alive)
            draw_text(w, f, "DEAD", cx - 22.f, py + SZ * 0.5f - 11.f,
                      18, Color(200, 60, 60, 210), true);

        // STUNNED badge
        if (p.stunned && p.alive) {
            RectangleShape badge({70.f, 18.f});
            badge.setPosition(cx - 35.f, py - 22.f);
            badge.setFillColor(Color(220, 185, 0, 220));
            w.draw(badge);
            draw_text(w, f, "STUNNED", cx - 33.f, py - 22.f, 12, Color(20, 15, 0), true);
        }

        // HP + SP bars below sprite
        float bw = SZ + 20.f;
        float bx = cx - bw * 0.5f;
        float by = py + SZ + 5.f;

        char nm[24];
        snprintf(nm, sizeof(nm), "Player %d", p.id);
        draw_text(w, f, nm, bx, by, 13,
                  active ? C_ACTIVE : Color(200, 200, 255));
        by += 17.f;

        float hr = p.max_hp > 0 ? (float)p.hp / p.max_hp : 0.f;
        draw_bar(w, bx, by, bw, 8, hr, C_HP_FG, C_HP_BG_S);
        by += 11.f;
        float sr = p.max_stamina > 0 ? (float)p.stamina / p.max_stamina : 0.f;
        draw_bar(w, bx, by, bw, 6, sr, C_SP_FG, C_SP_BG_S);
    }

    // active player stat popup — floats beside the active character
    for (int i = 0; i < np; i++) {
        auto& p = g_snap.entities[i];
        if (g_snap.current_turn_entity != p.id) continue;
        if (p.type != ENTITY_PLAYER || !p.alive) break;

        float cw  = (float)WIN_W / np;
        float cx  = i * cw + cw * 0.5f;
        float py  = (float)FIELD_H * 0.54f;

        const float PW = 230.f, PH = 172.f;
        float popup_x = cx + 52.f + 16.f;
        float popup_y = py - 16.f;
        if (popup_x + PW > WIN_W - 4.f)   popup_x = cx - 52.f - PW - 16.f;
        if (popup_y + PH > FIELD_H - 4.f) popup_y = FIELD_H - PH - 4.f;

        RectangleShape box({PW, PH});
        box.setPosition(popup_x, popup_y);
        box.setFillColor(Color(8, 5, 22, 230));
        box.setOutlineThickness(2.f);
        box.setOutlineColor(Color(255, 220, 50, (Uint8)(120 + 130 * slow_pulse)));
        w.draw(box);

        char title[32];
        snprintf(title, sizeof(title), "Player %d — YOUR TURN", p.id);
        draw_text(w, f, title, popup_x + 8.f, popup_y + 7.f, 14, C_ACTIVE, true);

        // HP
        char hp_s[26];
        snprintf(hp_s, sizeof(hp_s), "HP  %d / %d", p.hp, p.max_hp);
        draw_text(w, f, hp_s, popup_x + 8.f, popup_y + 28.f, 13, Color(140, 225, 145));
        float hr = p.max_hp > 0 ? (float)p.hp / p.max_hp : 0.f;
        draw_bar(w, popup_x + 8.f, popup_y + 44.f, PW - 16.f, 8, hr, C_HP_FG, C_HP_BG_S);

        // SP
        char sp_s[26];
        snprintf(sp_s, sizeof(sp_s), "SP  %d / %d", p.stamina, p.max_stamina);
        draw_text(w, f, sp_s, popup_x + 8.f, popup_y + 57.f, 13, Color(120, 155, 225));
        float sr = p.max_stamina > 0 ? (float)p.stamina / p.max_stamina : 0.f;
        draw_bar(w, popup_x + 8.f, popup_y + 73.f, PW - 16.f, 6, sr, C_SP_FG, C_SP_BG_S);

        // Weapon
        char wp_s[44];
        if (p.held_weapon_id != WEAPON_NONE)
            snprintf(wp_s, sizeof(wp_s), "Wpn: %s (%d dmg)",
                     WEAPONS[p.held_weapon_id].name, WEAPONS[p.held_weapon_id].damage);
        else
            snprintf(wp_s, sizeof(wp_s), "Wpn: (none)");
        draw_text(w, f, wp_s, popup_x + 8.f, popup_y + 85.f, 12, Color(195, 175, 255));

        // Dmg / Spd / Storage
        char ds[32];
        snprintf(ds, sizeof(ds), "Dmg: %d   Spd: %d   Stg: %d",
                 p.damage, p.speed, p.storage_count);
        draw_text(w, f, ds, popup_x + 8.f, popup_y + 101.f, 11, C_DIM);

        // Actions hint box
        RectangleShape abg({PW - 16.f, 62.f});
        abg.setPosition(popup_x + 8.f, popup_y + 116.f);
        abg.setFillColor(Color(30, 20, 50, 200));
        w.draw(abg);

        draw_text(w, f, "ACTIONS:", popup_x + 12.f, popup_y + 119.f, 12,
                  Color(180, 160, 230), true);
        draw_text(w, f, "[1] Strike  [2] Exhaust  [3] Use Weapon",
                  popup_x + 12.f, popup_y + 134.f, 11, Color(165, 165, 210));

        if (g_snap.dropped_weapon_id != WEAPON_NONE) {
            draw_text(w, f, "[4] Swap   [5] Heal   [6] Skip   [7] Ult",
                      popup_x + 12.f, popup_y + 149.f, 11, Color(165, 165, 210));
            draw_text(w, f, "[8] PICK UP WEAPON ON FIELD  [9] Quit",
                      popup_x + 12.f, popup_y + 164.f, 11, Color(255, 190, 50), true);
        } else {
            draw_text(w, f, "[4] Swap  [5] Heal  [6] Skip  [7] Ult  [9] Quit",
                      popup_x + 12.f, popup_y + 149.f, 11, Color(165, 165, 210));
        }
        break;
    }
}

// hud strip: solid panel at bottom

static void draw_hud(RenderWindow& w, Font& f, float pulse) {
    float hy = (float)FIELD_H;

    // solid panel
    RectangleShape hud({(float)WIN_W, (float)HUD_H});
    hud.setPosition(0.f, hy);
    hud.setFillColor(C_HUD_BG);
    w.draw(hud);

    RectangleShape top_border({(float)WIN_W, 2.f});
    top_border.setPosition(0.f, hy);
    top_border.setFillColor(C_HUD_BDR);
    w.draw(top_border);

    // left info block
    draw_text(w, f, "CHRONO RIFT", 12.f, hy + 6.f, 18, Color(220, 175, 80), true);

    // Kills — large and prominent
    char kills[32];
    snprintf(kills, sizeof(kills), "Kills: %d / %d", g_snap.kills_total, WIN_KILL_COUNT);
    draw_text(w, f, kills, 12.f, hy + 30.f, 20, Color(255, 120, 120), true);

    // Active entity
    if (g_snap.current_turn_entity >= 0 &&
        g_snap.current_turn_entity < g_snap.num_entities) {
        auto& act = g_snap.entities[g_snap.current_turn_entity];
        char act_str[64];
        snprintf(act_str, sizeof(act_str), "Active: %s %d%s",
                 act.type == ENTITY_PLAYER ? "Player" : "Enemy",
                 act.id,
                 act.stunned ? "  [STUNNED]" : "");
        draw_text(w, f, act_str, 12.f, hy + 56.f, 14, Color(185, 165, 220));
    }

    // Artifacts row
    float ax = 12.f, ay = hy + 80.f;
    for (int a = 0; a < NUM_ARTIFACTS; a++) {
        if (!g_snap.artifact_exists[a]) continue;
        int owner = g_snap.artifact_owner[a];
        char label[52];
        if (owner == -1)
            snprintf(label, sizeof(label), " %s: FREE ", ARTIFACT_NAMES[a]);
        else
            snprintf(label, sizeof(label), " %s: E%d ", ARTIFACT_NAMES[a], owner);

        float bw = strlen(label) * 8.f + 6.f;
        Color ac = (owner == -1) ? Color{55, 55, 55} : Color{200, 160, 10};
        RectangleShape badge({bw, 20.f});
        badge.setPosition(ax, ay);
        badge.setFillColor(ac);
        w.draw(badge);
        draw_text(w, f, label, ax + 3.f, ay + 2.f, 12, Color(250, 250, 200), true);
        ax += bw + 8.f;
    }

    // Dropped weapon alert (large badge below artifacts)
    if (g_snap.dropped_weapon_id != WEAPON_NONE) {
        char dw[60];
        snprintf(dw, sizeof(dw), " WEAPON ON FIELD: %s — press 8 to pick up! ",
                 WEAPONS[g_snap.dropped_weapon_id].name);
        float bw = strlen(dw) * 8.f + 6.f;
        RectangleShape badge({bw, 22.f});
        float by2 = hy + 105.f;
        badge.setPosition(12.f, by2);
        badge.setFillColor(Color{160, 45, 15});
        badge.setOutlineThickness(1.5f);
        badge.setOutlineColor(Color{255, 140, 30, (Uint8)(160 + 90 * pulse)});
        w.draw(badge);
        draw_text(w, f, dw, 15.f, by2 + 3.f, 13, Color(255, 200, 100), true);
    }

    // Vertical divider
    RectangleShape vdiv({1.5f, (float)HUD_H - 12.f});
    vdiv.setPosition(320.f, hy + 6.f);
    vdiv.setFillColor(Color(65, 50, 90));
    w.draw(vdiv);

    // per-player stat panels
    int np = g_snap.num_players;
    for (int i = 0; i < np; i++) {
        auto& p    = g_snap.entities[i];
        bool  active = (g_snap.current_turn_entity == p.id);
        float px   = 336.f + i * 310.f;

        // active highlight
        if (active) {
            RectangleShape hl({295.f, (float)HUD_H - 8.f});
            hl.setPosition(px - 4.f, hy + 4.f);
            hl.setFillColor(Color(255, 220, 50, (Uint8)(8 + 16 * pulse)));
            w.draw(hl);
        }

        // Name + status badges
        char nm[24];
        snprintf(nm, sizeof(nm), "Player %d", p.id);
        draw_text(w, f, nm, px, hy + 6.f, 16,
                  active ? C_ACTIVE : Color(215, 200, 255), active);
        float badge_x = px + 105.f;
        if (p.stunned) {
            draw_text(w, f, "STUNNED", badge_x, hy + 7.f, 13, Color(240, 195, 0), true);
            badge_x += 90.f;
        }
        if (!p.alive)
            draw_text(w, f, "DEAD", badge_x, hy + 7.f, 13, Color(210, 65, 65), true);

        // HP
        char hp_s[26];
        snprintf(hp_s, sizeof(hp_s), "HP %d / %d", p.hp, p.max_hp);
        draw_text(w, f, hp_s, px, hy + 28.f, 13, Color(140, 225, 145));
        float hr = p.max_hp > 0 ? (float)p.hp / p.max_hp : 0.f;
        draw_bar(w, px, hy + 45.f, 230.f, 10, hr, C_HP_FG, C_HP_BG_S);

        // SP
        char sp_s[26];
        snprintf(sp_s, sizeof(sp_s), "SP %d / %d", p.stamina, p.max_stamina);
        draw_text(w, f, sp_s, px, hy + 60.f, 13, Color(120, 155, 225));
        float sr = p.max_stamina > 0 ? (float)p.stamina / p.max_stamina : 0.f;
        draw_bar(w, px, hy + 77.f, 230.f, 8, sr, C_SP_FG, C_SP_BG_S);

        // Weapon
        char ws[44];
        if (p.held_weapon_id != WEAPON_NONE)
            snprintf(ws, sizeof(ws), "W: %s (%d dmg)",
                     WEAPONS[p.held_weapon_id].name, WEAPONS[p.held_weapon_id].damage);
        else
            snprintf(ws, sizeof(ws), "W: (none)");
        draw_text(w, f, ws, px, hy + 91.f, 12, Color(170, 150, 215));

        // Dmg / Spd / Storage
        char ds[36];
        snprintf(ds, sizeof(ds), "Dmg:%d  Spd:%d  Storage:%d",
                 p.damage, p.speed, p.storage_count);
        draw_text(w, f, ds, px, hy + 107.f, 12, C_DIM);

        // Inventory slot grid (20 coloured slots)
        const float SLOT = 10.f;
        float inv_y = hy + 123.f;
        for (int s = 0; s < MAX_INVENTORY; s++) {
            int wid = p.inventory[s];
            Color fc = {18, 12, 35};
            if (wid != WEAPON_NONE) {
                switch (wid) {
                    case WEAPON_SOLAR_CORE:    fc = {241, 196,  15}; break;
                    case WEAPON_LUNAR_BLADE:   fc = {155,  89, 182}; break;
                    case WEAPON_IRON_HALBERD:  fc = { 52, 152, 219}; break;
                    case WEAPON_VENOM_DAGGER:  fc = { 46, 204, 113}; break;
                    case WEAPON_THUNDERSTAFF:  fc = {230, 126,  34}; break;
                    case WEAPON_OBSIDIAN_AXE:  fc = {149, 165, 166}; break;
                    case WEAPON_FROSTBOW:      fc = { 26, 188, 156}; break;
                    case WEAPON_SPLINTER_STICK:fc = {192,  57,  43}; break;
                    default:                   fc = { 60, 130, 200}; break;
                }
            }
            RectangleShape slot({SLOT, SLOT});
            slot.setPosition(px + s * (SLOT + 1.5f), inv_y);
            slot.setFillColor(fc);
            slot.setOutlineThickness(0.5f);
            slot.setOutlineColor(Color{45, 35, 65});
            w.draw(slot);
        }

        // Divider between player panels
        if (i + 1 < np) {
            RectangleShape pdiv({1.f, (float)HUD_H - 12.f});
            pdiv.setPosition(px + 295.f, hy + 6.f);
            pdiv.setFillColor(Color(45, 35, 65));
            w.draw(pdiv);
        }
    }
}

// render thread

void* render_thread_func(void* arg) {
    GameState* state = static_cast<GameState*>(arg);

    RenderWindow window(VideoMode(WIN_W, WIN_H), "Chrono Rift",
                        Style::Titlebar | Style::Close);
    window.setFramerateLimit(30);

    Font font;
    if (!font.loadFromFile("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"))
        if (!font.loadFromFile("/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf"))
            font.loadFromFile(PATH_FONT);

    // background covers field area only
    Texture bg_tex;
    bool    bg_loaded = bg_tex.loadFromFile(PATH_BG);
    Sprite  bg_spr;
    if (bg_loaded) {
        bg_spr.setTexture(bg_tex);
        bg_spr.setScale((float)WIN_W / bg_tex.getSize().x,
                        (float)FIELD_H / bg_tex.getSize().y);
    }

    for (int i = 0; i < NUM_PLAYER_SPRITES; i++) {
        char path[64];
        snprintf(path, sizeof(path), "arbiter/player%d.png", i + 1);
        player_tex_ok[i] = player_textures[i].loadFromFile(path);
    }
    for (int i = 0; i < NUM_ENEMY_SPRITES; i++) {
        char path[64];
        snprintf(path, sizeof(path), "arbiter/enemy%d.png", i + 1);
        enemy_tex_ok[i] = enemy_textures[i].loadFromFile(path);
    }

    srand(42);
    for (int i = 0; i < MAX_ENTITIES; i++) {
        if (i < state->num_players)
            entity_sprite_map[i] = i % NUM_PLAYER_SPRITES;
        else
            entity_sprite_map[i] = rand() % NUM_ENEMY_SPRITES;
        entity_was_alive[i] = 1;
    }

    Clock clock;

    while (window.isOpen() && g_render_running) {
        Event ev;
        while (window.pollEvent(ev))
            if (ev.type == Event::Closed) window.close();

        take_snapshot(state);

        float t          = clock.getElapsedTime().asSeconds();
        float pulse      = 0.5f + 0.5f * std::sin(t * 3.0f);
        float slow_pulse = 0.5f + 0.5f * std::sin(t * 1.8f);

        // pick a new random sprite when an enemy slot comes back alive (respawn)
        for (int i = g_snap.num_players; i < g_snap.num_entities; i++) {
            int alive_now = g_snap.entities[i].alive;
            if (entity_was_alive[i] == 0 && alive_now == 1)
                entity_sprite_map[i] = rand() % NUM_ENEMY_SPRITES;
            entity_was_alive[i] = alive_now;
        }

        // background (field only)
        if (bg_loaded) {
            window.draw(bg_spr);
        } else {
            RectangleShape top({(float)WIN_W, (float)FIELD_H * 0.5f});
            top.setFillColor(Color(20, 15, 40));
            window.draw(top);
            RectangleShape bot({(float)WIN_W, (float)FIELD_H * 0.5f});
            bot.setPosition(0.f, (float)FIELD_H * 0.5f);
            bot.setFillColor(Color(30, 22, 50));
            window.draw(bot);
        }

        // mid-field shadow band (separates enemies from players)
        RectangleShape mid({(float)WIN_W, 18.f});
        mid.setPosition(0.f, (float)FIELD_H * 0.52f);
        mid.setFillColor(Color(0, 0, 0, 55));
        window.draw(mid);

        draw_enemies(window, font, pulse);
        draw_players(window, font, pulse, slow_pulse);
        draw_weapon_notice(window, font, pulse);   // centred mid-field alert
        draw_action_log(window, font);
        draw_hud(window, font, pulse);

        window.display();
    }
    return nullptr;
}

void stop_renderer() { g_render_running = 0; }
