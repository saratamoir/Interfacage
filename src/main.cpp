/**
 * ============================================================
 * CATCH & DODGE  +  SPACE CRÊPE  +  LABYRINTHE  —  STM32F746G-DISCO
 * LVGL v9  +  MPU6050  +  FreeRTOS
 * Style : Arcade Néon Rétro-Futuriste / Cyberpunk
 * ============================================================
 *
 * MACHINES À ÉTATS :
 * STATE_MENU        — Menu principal (4 boutons)
 * STATE_CATCH_GAME  — Jeu Catch & Dodge (Raquette rétrécissante)
 * STATE_CREPE_GAME  — Jeu Space Crêpe (Top-Down, pseudo-3D)
 * STATE_MAZE_GAME   — Jeu Labyrinthe (18 Niveaux Néons)
 * STATE_SETTINGS    — Valeurs MPU6050 en temps réel
 * ============================================================
 */

#include "lvgl.h"

#ifdef ARDUINO
#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include "lvglDrivers.h"

Adafruit_MPU6050 mpu;

/* ============================================================
 * DEFINES JEU & ÉCRAN
 * ============================================================ */
#define SCREEN_W        480
#define SCREEN_H        272

/* --- Catch & Dodge --- */
#define RAQ_W_INIT       80      /* largeur initiale de la raquette */
#define RAQ_H            15
#define RAQ_Y           240
#define NB_OBJETS         4
#define OBJ_W            22
#define OBJ_H            22
#define OBJ_VITESSE       3
#define CATCH_WIN_BALLS  12      /* boules à attraper pour gagner */

/* --- Space Crêpe (Top-Down) --- */
#define POELE_D          52
#define POELE_MANCHE_W   28
#define POELE_MANCHE_H    8
#define POELE_MARGIN     10
#define CREPE_BASE_W     30
#define CREPE_BASE_H      8
#define CREPE_MAX_W     200
#define CREPE_MAX_H      60
#define CREPE_JUMP_VZ    14.0f
#define CREPE_GRAV_Z      0.38f
#define JUMP_THRESHOLD   17.0f
#define JUMP_COOLDOWN    35
#define TURB_BASE        0.4f
#define TURB_SCORE_FACT  0.012f
#define TURB_MAX         3.5f
#define NB_VOYANTS       8

/* --- Labyrinthe --- */
#define BILLE_D          14     /* Diamètre de la bille */
#define MAX_WALLS        30     /* Jusqu'à 30 murs pour les niveaux extrêmes */
#define MAX_LEVELS       18     /* Nombre total de niveaux */

/* ============================================================
 * PALETTE NÉON ET THÈMES
 * ============================================================ */
#define COL_BG          lv_color_make(  4,   4,  18)
#define COL_BG2         lv_color_make(  2,  10,  22)
#define COL_CYAN        lv_color_make(  0, 240, 255)
#define COL_CYAN_DARK   lv_color_make(  0,  80, 140)
#define COL_CYAN_DIM    lv_color_make(  0,  50,  70)
#define COL_MAGENTA     lv_color_make(255,   0, 180)
#define COL_MAGENTA_DK  lv_color_make( 90,   0,  70)
#define COL_YELLOW      lv_color_make(255, 220,   0)
#define COL_YELLOW_DK   lv_color_make(120,  80,   0)
#define COL_GREEN       lv_color_make(  0, 255, 100)
#define COL_GREEN_DIM   lv_color_make(  0,  80,  30)
#define COL_RED         lv_color_make(255,  40,  40)
#define COL_ORANGE      lv_color_make(255, 120,   0)
#define COL_PURPLE      lv_color_make(160,   0, 255)
#define COL_WHITE       lv_color_make(220, 235, 255)
#define COL_GREY        lv_color_make( 60,  60,  90)
#define COL_GREY_LIGHT  lv_color_make(120, 120, 160)
#define COL_GOLD        lv_color_make(255, 200,  30)
#define COL_METAL       lv_color_make(160, 175, 190)
#define COL_METAL_DK    lv_color_make( 50,  55,  65)

/* ============================================================
 * ÉTATS
 * ============================================================ */
typedef enum {
    STATE_MENU,
    STATE_CATCH_GAME,
    STATE_CREPE_GAME,
    STATE_MAZE_GAME,
    STATE_SETTINGS
} GameState;
volatile GameState current_state = STATE_MENU;

/* ============================================================
 * VARIABLES CATCH & DODGE
 * ============================================================ */
typedef struct {
    int x, y;
    int actif;
    lv_obj_t *obj;
} Objet;

Objet objets[NB_OBJETS];
int   objet_actif_idx = 0;
int   raq_w           = RAQ_W_INIT;
int   raq_x           = (SCREEN_W - RAQ_W_INIT) / 2;
int   score_catch     = 0;
int   vies_catch      = 3;
int   game_over_catch = 0;
int   caught_balls    = 0;
int   catch_win       = 0;

/* ============================================================
 * VARIABLES SPACE CRÊPE
 * ============================================================ */
float poele_cx = SCREEN_W / 2.0f;
float poele_cy = SCREEN_H / 2.0f;
float crepe_lancer_x = SCREEN_W / 2.0f;
float crepe_lancer_y = SCREEN_H / 2.0f;
float crepe_screen_x = SCREEN_W / 2.0f;
float crepe_screen_y = SCREEN_H / 2.0f;
float crepe_vz        = 0.0f;
float crepe_z         = 0.0f;
bool  crepe_en_vol    = false;
bool  crepe_au_repos  = true;
int   jump_cooldown   = 0;
float turb_vx = 0.0f;
float turb_vy = 0.0f;

static uint32_t prng_state = 0xDEADBEEF;
static int32_t prng_next(void) {
    prng_state ^= prng_state << 13;
    prng_state ^= prng_state >> 17;
    prng_state ^= prng_state <<  5;
    return (int32_t)prng_state;
}
static float prng_float(void) { return (float)(prng_next() % 1000) / 1000.0f; }

int   score_crepe     = 0;
int   vies_crepe      = 3;
int   game_over_crepe = 0;
static uint32_t frame_count = 0;

/* ============================================================
 * VARIABLES LABYRINTHE
 * ============================================================ */
typedef struct { int x, y, w, h; } MazeRect;

float bille_x = 0.0f, bille_y = 0.0f, bille_vx = 0.0f, bille_vy = 0.0f;
int maze_level = 0;
bool maze_game_win = false;

/* Les 6 thèmes visuels (bouclent tous les 6 niveaux) */
const lv_color_t thm_bg[6]     = { lv_color_make(15,10,5), lv_color_make(5,15,10), lv_color_make(10,5,15), lv_color_make(0,10,25), lv_color_make(20,5,0), lv_color_make(5,15,25) };
const lv_color_t thm_wall[6]   = { lv_color_make(255,140,0), lv_color_make(50,255,50), lv_color_make(200,40,255), lv_color_make(0,240,255), lv_color_make(255,40,40), lv_color_make(100,200,255) };
const lv_color_t thm_walldk[6] = { lv_color_make(120,40,0), lv_color_make(10,80,10), lv_color_make(80,10,100), lv_color_make(0,80,140), lv_color_make(100,0,0), lv_color_make(20,80,120) };
const lv_color_t thm_goal[6]   = { COL_GREEN, COL_CYAN, COL_GOLD, COL_MAGENTA, COL_YELLOW, COL_WHITE };

/* Niveaux (sans les bordures qui sont générées auto) */
MazeRect lvl_walls[MAX_LEVELS][MAX_WALLS] = {
    // Lvl 1 (Facile - 3 murs)
    { {120, 10, 20, 180}, {240, 80, 20, 192}, {360, 10, 20, 180} },
    // Lvl 2 (Serpentin)
    { {10, 80, 340, 20}, {130, 170, 340, 20} },
    // Lvl 3 (Le Casier)
    { {80, 80, 20, 192}, {80, 80, 320, 20}, {380, 80, 20, 100} },
    // Lvl 4 (Croix centrale)
    { {100, 10, 20, 180}, {380, 80, 20, 180}, {100, 180, 180, 20}, {250, 80, 180, 20} },
    // Lvl 5 (Double couloir)
    { {10, 60, 120, 20}, {60, 160, 120, 20}, {180, 10, 20, 160},{200, 10, 20, 180} },
    // Lvl 6 (Spirale)
    { {10, 60, 400, 20}, {400, 60, 20, 150}, {130, 190, 290, 20}, {130, 120, 20, 90}, {130, 120, 200, 20} },
    // Lvl 7 (Les Piliers)
    { {80,10,20,80}, {80,150,20,122}, {180,60,20,150}, {280,10,20,80}, {280,150,20,122}, {380,60,20,150} },
    // Lvl 8 (L'Entonnoir)
    { {10,60,150,20}, {320,60,150,20}, {100,130,280,20}, {160,200,160,20} },
    // Lvl 9 (Damier)
    { {100,60,80,20}, {300,60,80,20}, {100,180,80,20}, {300,180,80,20}, {230,100,20,70} },
    // Lvl 10 (ZigZag Serré)
    { {10,50,380,20}, {90,110,380,20}, {10,170,380,20}, {90,220,380,20} },
    // Lvl 11 (La Cave)
    { {80,10,20,200}, {150,60,20,212}, {220,10,20,200}, {290,60,20,212}, {360,10,20,200} },
    // Lvl 12 (Blocage central)
    { {100,60,280,20}, {100,60,20,150}, {360,60,20,150}, {180,120,120,20}, {230,140,20,70} },
    // Lvl 13 (Escaliers)
    { {60,60,80,20}, {120,60,20,60}, {120,120,80,20}, {180,120,20,60}, {180,180,80,20}, {240,180,20,60}, {240,240,80,20}, {360,10,20,240} },
    // Lvl 14 (Le Squelette)
    { {100,50,20,200}, {120,130,80,20}, {250,10,20,172}, {270,130,80,20}, {380,50,20,172} },
    // Lvl 15 (Labryrinthe fin)
    { {60,10,20,180}, {60,190,160,20}, {130,60,20,100}, {130,60,160,20}, {270,60,20,190}, {210,130,60,20}, {340,10,20,200} },
    // Lvl 16 (Piège)
    { {80,80,280,20}, {80,80,20,100}, {80,180,140,20}, {200,120,20,80}, {270,120,20,152}, {340,10,20,180} },
    // Lvl 17 (Symétrie Diabolique)
    { {60,60,120,20}, {300,60,120,20}, {60,190,120,20}, {300,190,120,20}, {160,60,20,60}, {300,60,20,60}, {230,120,20,60} },
    // Lvl 18 (L'Enfer Absolu)
    { {40,40,360,20}, {40,40,20,180}, {40,220,400,20}, {420,40,20,130}, {100,100,280,20}, {100,100,20,80}, {100,180,220,20}, {300,140,20,60} }
};

int lvl_num_walls[MAX_LEVELS] = {3, 2, 3, 4, 4, 5, 6, 4, 5, 4, 5, 5, 8, 5, 7, 6, 7, 9};

MazeRect lvl_starts[MAX_LEVELS] = {
    {30,130,0,0}, {30,30,0,0}, {30,230,0,0}, {30,30,0,0}, {30,30,0,0}, {30,30,0,0},
    {30,130,0,0}, {230,20,0,0}, {30,30,0,0}, {30,20,0,0}, {30,130,0,0}, {240,230,0,0},
    {30,30,0,0}, {30,230,0,0}, {30,30,0,0}, {30,230,0,0}, {230,230,0,0}, {15,15,0,0}
};

MazeRect lvl_goals[MAX_LEVELS] = {
    {420,130,30,30}, {420,210,30,30}, {420,30,30,30}, {420,220,30,30}, {420,220,30,30}, {190,150,30,30},
    {420,130,30,30}, {230,230,30,30}, {420,120,30,30}, {420,230,30,30}, {420,130,30,30}, {240,20,30,30},
    {420,230,30,30}, {420,20,30,30}, {420,130,30,30}, {410,130,30,30}, {230,20,30,30}, {200,140,20,20}
};

/* ============================================================
 * COEFF MPU (calibration)
 * ============================================================ */
float coefp_x = 0.86f;
float coefp_y = 0.30f;

/* ============================================================
 * CONTENEURS PRINCIPAUX
 * ============================================================ */
lv_obj_t *lv_menu_cont;
lv_obj_t *lv_catch_cont;
lv_obj_t *lv_crepe_cont;
lv_obj_t *lv_maze_cont;
lv_obj_t *lv_settings_cont;

/* WIDGETS CATCH & DODGE */
lv_obj_t *lv_raquette, *lv_score_catch_label, *lv_coeur_catch[3], *lv_gameover_catch, *lv_btn_retour_catch;
lv_obj_t *lv_catch_progress_label;
lv_obj_t *lv_gagner_catch;

/* WIDGETS SPACE CRÊPE */
lv_obj_t *lv_grille_h[6], *lv_grille_v[8], *lv_panel_left, *lv_panel_right, *lv_voyants[NB_VOYANTS];
lv_obj_t *lv_poele_disc, *lv_poele_manche, *lv_poele_inner, *lv_crepe;
lv_obj_t *lv_score_crepe_label, *lv_coeur_crepe[3], *lv_gameover_crepe, *lv_btn_retour_crepe, *lv_hint_crepe, *lv_turb_label;

/* WIDGETS LABYRINTHE */
lv_obj_t *lv_maze_bg;
lv_obj_t *lv_maze_walls[MAX_WALLS];
lv_obj_t *lv_maze_goal;
lv_obj_t *lv_maze_bille;
lv_obj_t *lv_maze_win_panel;
lv_obj_t *lv_maze_lvl_label;

/* WIDGET RÉGLAGES */
lv_obj_t *lv_mpu_label;

/* ============================================================
 * LOGIQUE CATCH & DODGE
 * ============================================================ */
void objet_reset(int i) {
    objets[i].x = random(0, SCREEN_W - OBJ_W);
    objets[i].y = -OBJ_H;
    objets[i].actif = 1;
    lv_obj_set_pos(objets[i].obj, objets[i].x, objets[i].y);
    lv_obj_clear_flag(objets[i].obj, LV_OBJ_FLAG_HIDDEN);
}

int check_collision_catch(int ox, int oy) {
    int obj_bas    = oy + OBJ_H;
    int obj_droite = ox + OBJ_W;
    int raq_droite = raq_x + raq_w;
    return (obj_bas >= RAQ_Y) &&
           (obj_bas <= RAQ_Y + RAQ_H + OBJ_VITESSE + 2) &&
           (obj_droite >= raq_x) &&
           (ox <= raq_droite);
}

/* ============================================================
 * LOGIQUE SPACE CRÊPE
 * ============================================================ */
void crepe_reset_in_poele(void) {
    crepe_z         = 0.0f;
    crepe_vz        = 0.0f;
    crepe_en_vol    = false;
    crepe_au_repos  = true;
    turb_vx         = 0.0f;
    turb_vy         = 0.0f;
    crepe_screen_x  = poele_cx;
    crepe_screen_y  = poele_cy;
}

bool check_collision_crepe(void) {
    float dx = crepe_screen_x - poele_cx;
    float dy = crepe_screen_y - poele_cy;
    float dist2 = dx * dx + dy * dy;
    float radius = (float)(POELE_D / 2);
    return (dist2 <= radius * radius);
}

/* ============================================================
 * LOGIQUE LABYRINTHE
 * ============================================================ */
void load_maze_level(int level) {
    maze_level = level;
    bille_vx = 0.0f; bille_vy = 0.0f;
    bille_x = (float)lvl_starts[level].x;
    bille_y = (float)lvl_starts[level].y;

    int t = level % 6; /* Cycle sur les 6 thèmes visuels */
    lv_obj_set_style_bg_color(lv_maze_bg, thm_bg[t], 0);
    lv_obj_set_style_bg_grad_color(lv_maze_bg, lv_color_make(0,0,0), 0);
    lv_obj_set_style_bg_grad_dir(lv_maze_bg, LV_GRAD_DIR_VER, 0);

    for(int i=0; i<MAX_WALLS; i++) lv_obj_add_flag(lv_maze_walls[i], LV_OBJ_FLAG_HIDDEN);

    /* Murs 0 à 3 = BORDURES DE L'ÉCRAN */
    MazeRect borders[4] = { {0,0,480,10}, {0,262,480,10}, {0,0,10,272}, {470,0,10,272} };
    for(int i=0; i<4; i++) {
        lv_obj_set_pos(lv_maze_walls[i], borders[i].x, borders[i].y);
        lv_obj_set_size(lv_maze_walls[i], borders[i].w, borders[i].h);
        lv_obj_set_style_bg_color(lv_maze_walls[i], thm_wall[t], 0);
        lv_obj_set_style_bg_grad_color(lv_maze_walls[i], thm_walldk[t], 0);
        lv_obj_set_style_bg_grad_dir(lv_maze_walls[i], LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_color(lv_maze_walls[i], lv_color_white(), 0);
        lv_obj_set_style_border_width(lv_maze_walls[i], 1, 0);
        lv_obj_set_style_border_opa(lv_maze_walls[i], LV_OPA_40, 0);
        lv_obj_set_style_shadow_color(lv_maze_walls[i], thm_wall[t], 0);
        lv_obj_set_style_shadow_width(lv_maze_walls[i], 18, 0);
        lv_obj_set_style_shadow_opa(lv_maze_walls[i], LV_OPA_80, 0);
        lv_obj_clear_flag(lv_maze_walls[i], LV_OBJ_FLAG_HIDDEN);
    }

    /* Murs intérieurs du niveau (commencent à l'index 4) */
    for(int i=0; i<lvl_num_walls[level]; i++) {
        int w_idx = i + 4;
        lv_obj_set_pos(lv_maze_walls[w_idx], lvl_walls[level][i].x, lvl_walls[level][i].y);
        lv_obj_set_size(lv_maze_walls[w_idx], lvl_walls[level][i].w, lvl_walls[level][i].h);
        lv_obj_set_style_bg_color(lv_maze_walls[w_idx], thm_wall[t], 0);
        lv_obj_set_style_bg_grad_color(lv_maze_walls[w_idx], thm_walldk[t], 0);
        lv_obj_set_style_bg_grad_dir(lv_maze_walls[w_idx], LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_border_color(lv_maze_walls[w_idx], lv_color_white(), 0);
        lv_obj_set_style_border_width(lv_maze_walls[w_idx], 1, 0);
        lv_obj_set_style_border_opa(lv_maze_walls[w_idx], LV_OPA_40, 0);
        lv_obj_set_style_shadow_color(lv_maze_walls[w_idx], thm_wall[t], 0);
        lv_obj_set_style_shadow_width(lv_maze_walls[w_idx], 18, 0);
        lv_obj_set_style_shadow_opa(lv_maze_walls[w_idx], LV_OPA_80, 0);
        lv_obj_clear_flag(lv_maze_walls[w_idx], LV_OBJ_FLAG_HIDDEN);
    }

    /* Portail d'arrivée */
    lv_obj_set_pos(lv_maze_goal, lvl_goals[level].x, lvl_goals[level].y);
    lv_obj_set_size(lv_maze_goal, lvl_goals[level].w, lvl_goals[level].h);
    lv_obj_set_style_bg_color(lv_maze_goal, thm_goal[t], 0);
    lv_obj_set_style_bg_grad_color(lv_maze_goal, lv_color_make(0, 0, 0), 0);
    lv_obj_set_style_bg_grad_dir(lv_maze_goal, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_border_color(lv_maze_goal, thm_goal[t], 0);
    lv_obj_set_style_border_width(lv_maze_goal, 2, 0);
    lv_obj_set_style_shadow_color(lv_maze_goal, thm_goal[t], 0);
    lv_obj_set_style_shadow_width(lv_maze_goal, 25, 0);
    lv_obj_set_style_shadow_opa(lv_maze_goal, LV_OPA_COVER, 0);

    lv_obj_set_pos(lv_maze_bille, (int)bille_x, (int)bille_y);
    char buf[16];
    snprintf(buf, sizeof(buf), "NIVEAU %d", level + 1);
    lv_label_set_text(lv_maze_lvl_label, buf);
}

/* ============================================================
 * HELPERS VISUELS
 * ============================================================ */
static lv_obj_t *create_screen_container(void) {
    lv_obj_t *cont = lv_obj_create(lv_screen_active());
    lv_obj_set_size(cont, SCREEN_W, SCREEN_H);
    lv_obj_set_pos(cont, 0, 0);
    lv_obj_set_style_bg_color(cont, COL_BG, 0);
    lv_obj_set_style_bg_opa(cont, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(cont, 0, 0);
    lv_obj_set_style_pad_all(cont, 0, 0);
    lv_obj_set_style_radius(cont, 0, 0);
    lv_obj_clear_flag(cont, LV_OBJ_FLAG_SCROLLABLE);
    return cont;
}

static void apply_neon_border(lv_obj_t *obj, lv_color_t col_border, int width, int shadow_w) {
    lv_obj_set_style_border_color(obj, col_border, 0);
    lv_obj_set_style_border_width(obj, width, 0);
    lv_obj_set_style_border_opa(obj, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(obj, col_border, 0);
    lv_obj_set_style_shadow_width(obj, shadow_w, 0);
    lv_obj_set_style_shadow_spread(obj, shadow_w / 3, 0);
    lv_obj_set_style_shadow_opa(obj, LV_OPA_70, 0);
}

static void style_neon_button(lv_obj_t *btn, lv_color_t col_accent) {
    lv_obj_set_style_bg_color(btn, lv_color_make(8, 8, 30), 0);
    lv_obj_set_style_bg_opa(btn, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(btn, 10, 0);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE);
    apply_neon_border(btn, col_accent, 2, 12);
}

/* Score HUD encadré */
static lv_obj_t *create_score_hud(lv_obj_t *parent, int x, int y) {
    lv_obj_t *box = lv_obj_create(parent);
    lv_obj_set_size(box, 130, 30);
    lv_obj_set_pos(box, x, y);
    lv_obj_set_style_bg_color(box, lv_color_make(0, 8, 20), 0);
    lv_obj_set_style_bg_opa(box, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(box, 6, 0);
    lv_obj_set_style_pad_all(box, 0, 0);
    lv_obj_clear_flag(box, LV_OBJ_FLAG_SCROLLABLE);
    apply_neon_border(box, COL_CYAN, 1, 8);

    lv_obj_t *lbl_title = lv_label_create(box);
    lv_label_set_text(lbl_title, "SCORE:");
    lv_obj_set_style_text_color(lbl_title, COL_CYAN, 0);
    lv_obj_set_style_text_letter_space(lbl_title, 1, 0);
    lv_obj_set_pos(lbl_title, 6, 7);

    lv_obj_t *lbl_val = lv_label_create(box);
    lv_label_set_text(lbl_val, "0");
    lv_obj_set_style_text_color(lbl_val, COL_WHITE, 0);
    lv_obj_set_pos(lbl_val, 80, 7);

    return lbl_val;
}

/* Cœurs HUD */
static void create_hearts_hud(lv_obj_t *parent, lv_obj_t *coeurs[3], int x, int y) {
    lv_obj_t *vies_cont = lv_obj_create(parent);
    lv_obj_set_size(vies_cont, 90, 30);
    lv_obj_set_pos(vies_cont, x, y);
    lv_obj_set_style_bg_opa(vies_cont, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(vies_cont, 0, 0);
    lv_obj_set_style_pad_all(vies_cont, 0, 0);
    lv_obj_clear_flag(vies_cont, LV_OBJ_FLAG_SCROLLABLE);

    for (int h = 0; h < 3; h++) {
        coeurs[h] = lv_label_create(vies_cont);
        lv_label_set_text(coeurs[h], "\xE2\x99\xA5");
        lv_obj_set_style_text_color(coeurs[h], COL_MAGENTA, 0);
        lv_obj_set_style_shadow_color(coeurs[h], COL_MAGENTA, 0);
        lv_obj_set_style_shadow_width(coeurs[h], 8, 0);
        lv_obj_set_style_shadow_opa(coeurs[h], LV_OPA_60, 0);
        lv_obj_set_pos(coeurs[h], 4 + h * 28, 6);
    }
}

/* Panneau Game Over / Victoire réutilisable */
static lv_obj_t *create_gameover_panel(lv_obj_t *parent, lv_event_cb_t back_cb, lv_obj_t **out_btn, const char *title, lv_color_t color) {
    lv_obj_t *panel = lv_obj_create(parent);
    lv_obj_set_size(panel, 300, 180);
    lv_obj_align(panel, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(panel, lv_color_make(5, 0, 20), 0);
    lv_obj_set_style_bg_opa(panel, LV_OPA_90, 0);
    lv_obj_set_style_radius(panel, 16, 0);
    lv_obj_set_style_pad_all(panel, 0, 0);
    lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(panel, LV_OBJ_FLAG_OVERFLOW_VISIBLE);
    apply_neon_border(panel, color, 2, 20);

    lv_obj_t *lbl_go = lv_label_create(panel);
    lv_label_set_text(lbl_go, title);
    lv_obj_set_style_text_color(lbl_go, color, 0);
    lv_obj_set_style_text_letter_space(lbl_go, 4, 0);
    lv_obj_set_style_shadow_color(lbl_go, color, 0);
    lv_obj_set_style_shadow_width(lbl_go, 16, 0);
    lv_obj_set_style_shadow_opa(lbl_go, LV_OPA_70, 0);
    lv_obj_align(lbl_go, LV_ALIGN_TOP_MID, 0, 24);

    lv_obj_t *lbl_sub = lv_label_create(panel);
    lv_label_set_text(lbl_sub, "PRESS TO CONTINUE");
    lv_obj_set_style_text_color(lbl_sub, COL_GREY_LIGHT, 0);
    lv_obj_set_style_text_letter_space(lbl_sub, 1, 0);
    lv_obj_align(lbl_sub, LV_ALIGN_TOP_MID, 0, 62);

    lv_obj_t *btn = lv_button_create(panel);
    lv_obj_set_size(btn, 200, 46);
    lv_obj_align(btn, LV_ALIGN_BOTTOM_MID, 0, -18);
    lv_obj_add_event_cb(btn, back_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn, COL_MAGENTA);

    lv_obj_t *lbl_btn = lv_label_create(btn);
    lv_label_set_text(lbl_btn, LV_SYMBOL_LEFT "  Menu Principal");
    lv_obj_set_style_text_color(lbl_btn, COL_MAGENTA, 0);
    lv_obj_center(lbl_btn);

    lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
    if (out_btn) *out_btn = btn;
    return panel;
}

/* ============================================================
 * CALLBACKS BOUTONS
 * ============================================================ */
static void btn_back_cb(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        lv_obj_add_flag(lv_settings_cont,  LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lv_catch_cont,     LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lv_crepe_cont,     LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(lv_maze_cont,      LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(lv_menu_cont,    LV_OBJ_FLAG_HIDDEN);
        current_state = STATE_MENU;
    }
}

static void btn_settings_cb(lv_event_t *e) {
    if (lv_event_get_code(e) == LV_EVENT_CLICKED) {
        lv_obj_add_flag(lv_menu_cont,       LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(lv_settings_cont, LV_OBJ_FLAG_HIDDEN);
        current_state = STATE_SETTINGS;
    }
}

static void btn_catch_cb(lv_event_t *e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    score_catch     = 0;
    vies_catch      = 3;
    game_over_catch = 0;
    catch_win       = 0;
    caught_balls    = 0;
    raq_w           = RAQ_W_INIT;
    raq_x           = (SCREEN_W - raq_w) / 2;

    lv_obj_add_flag(lv_gameover_catch, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_gagner_catch,   LV_OBJ_FLAG_HIDDEN);

    /* Remet la raquette à sa taille et position initiales */
    lv_obj_clear_flag(lv_raquette, LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_width(lv_raquette, raq_w);
    lv_obj_set_x(lv_raquette, raq_x);
    lv_obj_set_style_bg_color(lv_raquette, COL_CYAN, 0);
    lv_obj_set_style_shadow_color(lv_raquette, COL_CYAN, 0);

    for (int h = 0; h < 3; h++) {
        lv_obj_set_style_text_color(lv_coeur_catch[h], COL_MAGENTA, 0);
        lv_obj_set_style_shadow_opa(lv_coeur_catch[h], LV_OPA_60, 0);
    }
    lv_label_set_text(lv_score_catch_label, "0");
    lv_label_set_text(lv_catch_progress_label, "0 / 12");

    for (int i = 0; i < NB_OBJETS; i++) {
        lv_obj_add_flag(objets[i].obj, LV_OBJ_FLAG_HIDDEN);
        objets[i].actif = 0;
    }
    objet_actif_idx = 0;
    objet_reset(objet_actif_idx);

    lv_obj_add_flag(lv_menu_cont,    LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lv_catch_cont, LV_OBJ_FLAG_HIDDEN);
    current_state = STATE_CATCH_GAME;
}

static void btn_crepe_cb(lv_event_t *e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;

    score_crepe     = 0;
    vies_crepe      = 3;
    game_over_crepe = 0;
    jump_cooldown   = 0;
    frame_count     = 0;
    poele_cx        = SCREEN_W / 2.0f;
    poele_cy        = SCREEN_H / 2.0f;

    crepe_reset_in_poele();

    lv_obj_add_flag(lv_gameover_crepe, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lv_hint_crepe,   LV_OBJ_FLAG_HIDDEN);

    for (int h = 0; h < 3; h++) {
        lv_obj_set_style_text_color(lv_coeur_crepe[h], COL_MAGENTA, 0);
        lv_obj_set_style_shadow_opa(lv_coeur_crepe[h], LV_OPA_60, 0);
    }
    lv_label_set_text(lv_score_crepe_label, "0");

    lv_obj_add_flag(lv_menu_cont,    LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lv_crepe_cont, LV_OBJ_FLAG_HIDDEN);
    current_state = STATE_CREPE_GAME;
}

static void btn_maze_cb(lv_event_t *e) {
    if (lv_event_get_code(e) != LV_EVENT_CLICKED) return;
    maze_game_win = false;
    
    lv_obj_add_flag(lv_maze_win_panel, LV_OBJ_FLAG_HIDDEN);
    load_maze_level(0); /* Démarre au niveau 1 */
    
    lv_obj_add_flag(lv_menu_cont, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(lv_maze_cont, LV_OBJ_FLAG_HIDDEN);
    current_state = STATE_MAZE_GAME;
}

/* ============================================================
 * UI_INIT
 * ============================================================ */
void ui_init(void) {

    lv_obj_set_style_bg_color(lv_screen_active(), COL_BG, 0);
    lv_obj_set_style_bg_opa(lv_screen_active(), LV_OPA_COVER, 0);

    /* 5 conteneurs plein écran */
    lv_menu_cont     = create_screen_container();
    lv_catch_cont    = create_screen_container();
    lv_crepe_cont    = create_screen_container();
    lv_maze_cont     = create_screen_container();
    lv_settings_cont = create_screen_container();

    lv_obj_add_flag(lv_catch_cont,    LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_crepe_cont,    LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_maze_cont,     LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_settings_cont, LV_OBJ_FLAG_HIDDEN);

    /* ══════════════════════════════════════════════════════════
     * ÉCRAN 1 : MENU PRINCIPAL 
     * ══════════════════════════════════════════════════════════ */

    lv_obj_t *lbl_title = lv_label_create(lv_menu_cont);
    lv_label_set_text(lbl_title, "ARCADE STATION");
    lv_obj_set_style_text_color(lbl_title, COL_CYAN, 0);
    lv_obj_set_style_text_letter_space(lbl_title, 5, 0);
    lv_obj_set_style_shadow_color(lbl_title, COL_CYAN, 0);
    lv_obj_set_style_shadow_width(lbl_title, 22, 0);
    lv_obj_set_style_shadow_opa(lbl_title, LV_OPA_60, 0);
    lv_obj_align(lbl_title, LV_ALIGN_TOP_MID, 0, 15);

    /* Bouton CATCH & DODGE */
    lv_obj_t *btn_catch = lv_button_create(lv_menu_cont);
    lv_obj_set_size(btn_catch, 240, 44);
    lv_obj_align(btn_catch, LV_ALIGN_CENTER, 0, -45);
    lv_obj_add_event_cb(btn_catch, btn_catch_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn_catch, COL_GREEN);
    lv_obj_set_style_bg_color(btn_catch, lv_color_make(0, 28, 14), 0);

    lv_obj_t *lbl_catch_m = lv_label_create(btn_catch);
    lv_label_set_text(lbl_catch_m, LV_SYMBOL_PLAY "  CATCH & DODGE");
    lv_obj_set_style_text_color(lbl_catch_m, COL_GREEN, 0);
    lv_obj_set_style_text_letter_space(lbl_catch_m, 2, 0);
    lv_obj_center(lbl_catch_m);

    /* Bouton SPACE CRÊPE */
    lv_obj_t *btn_crepe_m = lv_button_create(lv_menu_cont);
    lv_obj_set_size(btn_crepe_m, 240, 44);
    lv_obj_align(btn_crepe_m, LV_ALIGN_CENTER, 0, 10);
    lv_obj_add_event_cb(btn_crepe_m, btn_crepe_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn_crepe_m, COL_YELLOW);
    lv_obj_set_style_bg_color(btn_crepe_m, lv_color_make(28, 22, 0), 0);

    lv_obj_t *lbl_crepe_m = lv_label_create(btn_crepe_m);
    lv_label_set_text(lbl_crepe_m, LV_SYMBOL_PLAY "  SPACE CREPE");
    lv_obj_set_style_text_color(lbl_crepe_m, COL_YELLOW, 0);
    lv_obj_set_style_text_letter_space(lbl_crepe_m, 2, 0);
    lv_obj_center(lbl_crepe_m);

    /* Bouton LABYRINTHE */
    lv_obj_t *btn_maze_m = lv_button_create(lv_menu_cont);
    lv_obj_set_size(btn_maze_m, 240, 44);
    lv_obj_align(btn_maze_m, LV_ALIGN_CENTER, 0, 65);
    lv_obj_add_event_cb(btn_maze_m, btn_maze_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn_maze_m, COL_PURPLE);
    lv_obj_set_style_bg_color(btn_maze_m, lv_color_make(18, 0, 28), 0);

    lv_obj_t *lbl_maze_m = lv_label_create(btn_maze_m);
    lv_label_set_text(lbl_maze_m, LV_SYMBOL_PLAY "  LABYRINTHE");
    lv_obj_set_style_text_color(lbl_maze_m, COL_PURPLE, 0);
    lv_obj_set_style_text_letter_space(lbl_maze_m, 2, 0);
    lv_obj_center(lbl_maze_m);

    /* Bouton Réglages */
    lv_obj_t *btn_sett = lv_button_create(lv_menu_cont);
    lv_obj_set_size(btn_sett, 120, 36);
    lv_obj_align(btn_sett, LV_ALIGN_BOTTOM_RIGHT, -10, -10);
    lv_obj_add_event_cb(btn_sett, btn_settings_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn_sett, COL_GREY_LIGHT);

    lv_obj_t *lbl_sett = lv_label_create(btn_sett);
    lv_label_set_text(lbl_sett, LV_SYMBOL_SETTINGS "  Reglages");
    lv_obj_set_style_text_color(lbl_sett, COL_GREY_LIGHT, 0);
    lv_obj_center(lbl_sett);

    /* ══════════════════════════════════════════════════════════
     * ÉCRAN 2 : CATCH & DODGE (Mise à jour avec l'objectif)
     * ══════════════════════════════════════════════════════════ */
    lv_obj_t *terrain_catch = lv_obj_create(lv_catch_cont);
    lv_obj_set_size(terrain_catch, SCREEN_W, 1);
    lv_obj_set_pos(terrain_catch, 0, RAQ_Y - 4);
    lv_obj_set_style_bg_color(terrain_catch, COL_CYAN, 0);
    lv_obj_set_style_bg_opa(terrain_catch, LV_OPA_20, 0);
    lv_obj_set_style_border_width(terrain_catch, 0, 0);

    lv_raquette = lv_obj_create(lv_catch_cont);
    lv_obj_set_size(lv_raquette, RAQ_W_INIT, RAQ_H);
    lv_obj_set_pos(lv_raquette, raq_x, RAQ_Y);
    lv_obj_set_style_radius(lv_raquette, 7, 0);
    lv_obj_clear_flag(lv_raquette, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(lv_raquette, 0, 0);
    lv_obj_set_style_bg_color(lv_raquette, COL_CYAN, 0);
    lv_obj_set_style_bg_grad_color(lv_raquette, COL_CYAN_DARK, 0);
    lv_obj_set_style_bg_grad_dir(lv_raquette, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(lv_raquette, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(lv_raquette, COL_CYAN, 0);
    lv_obj_set_style_shadow_width(lv_raquette, 18, 0);
    lv_obj_set_style_shadow_spread(lv_raquette, 4, 0);
    lv_obj_set_style_shadow_opa(lv_raquette, LV_OPA_80, 0);

    lv_color_t balle_col[4] = { COL_RED, COL_YELLOW, COL_GREEN, COL_PURPLE };
    lv_color_t balle_dk[4] = {
        lv_color_make(80, 0, 0), lv_color_make(90, 70, 0),
        lv_color_make(0, 70, 30), lv_color_make(50, 0, 90)
    };
    for (int i = 0; i < NB_OBJETS; i++) {
        objets[i].obj = lv_obj_create(lv_catch_cont);
        lv_obj_set_size(objets[i].obj, OBJ_W, OBJ_H);
        lv_obj_set_style_radius(objets[i].obj, LV_RADIUS_CIRCLE, 0);
        lv_obj_clear_flag(objets[i].obj, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_style_border_width(objets[i].obj, 1, 0);
        lv_obj_set_style_border_color(objets[i].obj, lv_color_white(), 0);
        lv_obj_set_style_border_opa(objets[i].obj, LV_OPA_30, 0);
        lv_obj_set_style_bg_color(objets[i].obj, balle_col[i % 4], 0);
        lv_obj_set_style_bg_grad_color(objets[i].obj, balle_dk[i % 4], 0);
        lv_obj_set_style_bg_grad_dir(objets[i].obj, LV_GRAD_DIR_VER, 0);
        lv_obj_set_style_bg_opa(objets[i].obj, LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_color(objets[i].obj, balle_col[i % 4], 0);
        lv_obj_set_style_shadow_width(objets[i].obj, 10, 0);
        lv_obj_set_style_shadow_spread(objets[i].obj, 2, 0);
        lv_obj_set_style_shadow_opa(objets[i].obj, LV_OPA_60, 0);
        lv_obj_add_flag(objets[i].obj, LV_OBJ_FLAG_HIDDEN);
    }

    lv_score_catch_label = create_score_hud(lv_catch_cont, 8, 6);
    create_hearts_hud(lv_catch_cont, lv_coeur_catch, SCREEN_W - 100, 6);

    /* Compteur de boules attrapées — centré en haut */
    lv_catch_progress_label = lv_label_create(lv_catch_cont);
    lv_label_set_text(lv_catch_progress_label, "0 / 12");
    lv_obj_set_style_text_color(lv_catch_progress_label, COL_YELLOW, 0);
    lv_obj_set_style_shadow_color(lv_catch_progress_label, COL_YELLOW, 0);
    lv_obj_set_style_shadow_width(lv_catch_progress_label, 6, 0);
    lv_obj_set_style_shadow_opa(lv_catch_progress_label, LV_OPA_40, 0);
    lv_obj_align(lv_catch_progress_label, LV_ALIGN_TOP_MID, 0, 10);

    lv_gameover_catch = create_gameover_panel(lv_catch_cont, btn_back_cb, &lv_btn_retour_catch, "GAME OVER", COL_RED);

    /* Panneau VICTOIRE Catch & Dodge */
    lv_gagner_catch = create_gameover_panel(lv_catch_cont, btn_back_cb, NULL, "VICTOIRE !", COL_GREEN);

    /* ══════════════════════════════════════════════════════════
     * ÉCRAN 3 : SPACE CRÊPE — VUE DU DESSUS 
     * ══════════════════════════════════════════════════════════ */
    lv_obj_t *floor_bg = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(floor_bg, SCREEN_W, SCREEN_H);
    lv_obj_set_pos(floor_bg, 0, 0);
    lv_obj_set_style_bg_color(floor_bg, lv_color_make(3, 6, 20), 0);
    lv_obj_set_style_bg_grad_color(floor_bg, lv_color_make(0, 14, 30), 0);
    lv_obj_set_style_bg_grad_dir(floor_bg, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(floor_bg, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(floor_bg, 0, 0);
    lv_obj_set_style_pad_all(floor_bg, 0, 0);
    lv_obj_set_style_radius(floor_bg, 0, 0);
    lv_obj_clear_flag(floor_bg, LV_OBJ_FLAG_SCROLLABLE);

    int grid_step_h = SCREEN_H / 7;
    for (int g = 0; g < 6; g++) {
        lv_grille_h[g] = lv_obj_create(lv_crepe_cont);
        lv_obj_set_size(lv_grille_h[g], SCREEN_W, 1);
        lv_obj_set_pos(lv_grille_h[g], 0, grid_step_h * (g + 1));
        lv_obj_set_style_bg_color(lv_grille_h[g], COL_CYAN_DIM, 0);
        lv_obj_set_style_bg_opa(lv_grille_h[g], LV_OPA_30, 0);
        lv_obj_set_style_border_width(lv_grille_h[g], 0, 0);
        lv_obj_set_style_pad_all(lv_grille_h[g], 0, 0);
        lv_obj_set_style_radius(lv_grille_h[g], 0, 0);
    }
    int grid_step_v = SCREEN_W / 9;
    for (int g = 0; g < 8; g++) {
        lv_grille_v[g] = lv_obj_create(lv_crepe_cont);
        lv_obj_set_size(lv_grille_v[g], 1, SCREEN_H);
        lv_obj_set_pos(lv_grille_v[g], grid_step_v * (g + 1), 0);
        lv_obj_set_style_bg_color(lv_grille_v[g], COL_CYAN_DIM, 0);
        lv_obj_set_style_bg_opa(lv_grille_v[g], LV_OPA_30, 0);
        lv_obj_set_style_border_width(lv_grille_v[g], 0, 0);
        lv_obj_set_style_pad_all(lv_grille_v[g], 0, 0);
        lv_obj_set_style_radius(lv_grille_v[g], 0, 0);
    }

    lv_panel_left = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_panel_left, 40, SCREEN_H);
    lv_obj_set_pos(lv_panel_left, 0, 0);
    lv_obj_set_style_bg_color(lv_panel_left, lv_color_make(8, 12, 28), 0);
    lv_obj_set_style_bg_grad_color(lv_panel_left, lv_color_make(2, 4, 16), 0);
    lv_obj_set_style_bg_grad_dir(lv_panel_left, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(lv_panel_left, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(lv_panel_left, 0, 0);
    lv_obj_set_style_radius(lv_panel_left, 0, 0);
    lv_obj_set_style_pad_all(lv_panel_left, 0, 0);
    lv_obj_clear_flag(lv_panel_left, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_side(lv_panel_left, LV_BORDER_SIDE_RIGHT, 0);
    lv_obj_set_style_border_color(lv_panel_left, COL_CYAN_DIM, 0);
    lv_obj_set_style_border_width(lv_panel_left, 1, 0);
    lv_obj_set_style_border_opa(lv_panel_left, LV_OPA_60, 0);

    lv_panel_right = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_panel_right, 40, SCREEN_H);
    lv_obj_set_pos(lv_panel_right, SCREEN_W - 40, 0);
    lv_obj_set_style_bg_color(lv_panel_right, lv_color_make(2, 4, 16), 0);
    lv_obj_set_style_bg_grad_color(lv_panel_right, lv_color_make(8, 12, 28), 0);
    lv_obj_set_style_bg_grad_dir(lv_panel_right, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(lv_panel_right, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(lv_panel_right, 0, 0);
    lv_obj_set_style_radius(lv_panel_right, 0, 0);
    lv_obj_set_style_pad_all(lv_panel_right, 0, 0);
    lv_obj_clear_flag(lv_panel_right, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_side(lv_panel_right, LV_BORDER_SIDE_LEFT, 0);
    lv_obj_set_style_border_color(lv_panel_right, COL_CYAN_DIM, 0);
    lv_obj_set_style_border_width(lv_panel_right, 1, 0);
    lv_obj_set_style_border_opa(lv_panel_right, LV_OPA_60, 0);

    lv_color_t vc[NB_VOYANTS] = { COL_GREEN, COL_CYAN, COL_GREEN, COL_YELLOW, COL_RED, COL_MAGENTA, COL_CYAN, COL_GREEN };
    for (int v = 0; v < NB_VOYANTS; v++) {
        lv_voyants[v] = lv_obj_create(lv_crepe_cont);
        lv_obj_set_size(lv_voyants[v], 8, 8);
        lv_obj_set_style_radius(lv_voyants[v], LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_border_width(lv_voyants[v], 0, 0);
        lv_obj_set_style_bg_color(lv_voyants[v], vc[v], 0);
        lv_obj_set_style_bg_opa(lv_voyants[v], LV_OPA_COVER, 0);
        lv_obj_set_style_shadow_color(lv_voyants[v], vc[v], 0);
        lv_obj_set_style_shadow_width(lv_voyants[v], 10, 0);
        lv_obj_set_style_shadow_opa(lv_voyants[v], LV_OPA_80, 0);

        if (v < 4) { lv_obj_set_pos(lv_voyants[v], 16, 30 + v * 55); }
        else       { lv_obj_set_pos(lv_voyants[v], SCREEN_W - 24, 30 + (v - 4) * 55); }
    }

    lv_obj_t *zone_ring = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(zone_ring, 180, 180);
    lv_obj_align(zone_ring, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_radius(zone_ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(zone_ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_color(zone_ring, COL_CYAN_DIM, 0);
    lv_obj_set_style_border_width(zone_ring, 1, 0);
    lv_obj_set_style_border_opa(zone_ring, LV_OPA_40, 0);
    lv_obj_set_style_shadow_color(zone_ring, COL_CYAN, 0);
    lv_obj_set_style_shadow_width(zone_ring, 6, 0);
    lv_obj_set_style_shadow_opa(zone_ring, LV_OPA_20, 0);
    lv_obj_clear_flag(zone_ring, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t *cross_h = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(cross_h, 20, 1);
    lv_obj_align(cross_h, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(cross_h, COL_CYAN_DIM, 0);
    lv_obj_set_style_bg_opa(cross_h, LV_OPA_40, 0);
    lv_obj_set_style_border_width(cross_h, 0, 0);

    lv_obj_t *cross_v = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(cross_v, 1, 20);
    lv_obj_align(cross_v, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(cross_v, COL_CYAN_DIM, 0);
    lv_obj_set_style_bg_opa(cross_v, LV_OPA_40, 0);
    lv_obj_set_style_border_width(cross_v, 0, 0);

    int px0 = (int)poele_cx - POELE_D / 2;
    int py0 = (int)poele_cy - POELE_D / 2;

    lv_poele_manche = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_poele_manche, POELE_MANCHE_W, POELE_MANCHE_H);
    lv_obj_set_pos(lv_poele_manche, px0 + POELE_D - 4, py0 + (POELE_D - POELE_MANCHE_H) / 2);
    lv_obj_set_style_radius(lv_poele_manche, 4, 0);
    lv_obj_clear_flag(lv_poele_manche, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(lv_poele_manche, 0, 0);
    lv_obj_set_style_bg_color(lv_poele_manche, lv_color_make(80, 45, 10), 0);
    lv_obj_set_style_bg_grad_color(lv_poele_manche, lv_color_make(35, 18, 4), 0);
    lv_obj_set_style_bg_grad_dir(lv_poele_manche, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(lv_poele_manche, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(lv_poele_manche, lv_color_make(60, 30, 0), 0);
    lv_obj_set_style_shadow_width(lv_poele_manche, 4, 0);
    lv_obj_set_style_shadow_opa(lv_poele_manche, LV_OPA_40, 0);

    lv_poele_disc = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_poele_disc, POELE_D, POELE_D);
    lv_obj_set_pos(lv_poele_disc, px0, py0);
    lv_obj_set_style_radius(lv_poele_disc, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(lv_poele_disc, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(lv_poele_disc, 2, 0);
    lv_obj_set_style_border_color(lv_poele_disc, lv_color_make(210, 220, 230), 0);
    lv_obj_set_style_border_opa(lv_poele_disc, LV_OPA_60, 0);
    lv_obj_set_style_bg_color(lv_poele_disc, COL_METAL, 0);
    lv_obj_set_style_bg_grad_color(lv_poele_disc, COL_METAL_DK, 0);
    lv_obj_set_style_bg_grad_dir(lv_poele_disc, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(lv_poele_disc, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(lv_poele_disc, COL_YELLOW, 0);
    lv_obj_set_style_shadow_width(lv_poele_disc, 14, 0);
    lv_obj_set_style_shadow_spread(lv_poele_disc, 3, 0);
    lv_obj_set_style_shadow_opa(lv_poele_disc, LV_OPA_50, 0);

    int inner_d = POELE_D - 14;
    lv_poele_inner = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_poele_inner, inner_d, inner_d);
    lv_obj_set_pos(lv_poele_inner, px0 + 7, py0 + 7);
    lv_obj_set_style_radius(lv_poele_inner, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(lv_poele_inner, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(lv_poele_inner, 1, 0);
    lv_obj_set_style_border_color(lv_poele_inner, lv_color_make(130, 140, 150), 0);
    lv_obj_set_style_border_opa(lv_poele_inner, LV_OPA_50, 0);
    lv_obj_set_style_bg_color(lv_poele_inner, lv_color_make(30, 32, 35), 0);
    lv_obj_set_style_bg_grad_color(lv_poele_inner, lv_color_make(15, 16, 18), 0);
    lv_obj_set_style_bg_grad_dir(lv_poele_inner, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(lv_poele_inner, LV_OPA_COVER, 0);

    lv_crepe = lv_obj_create(lv_crepe_cont);
    lv_obj_set_size(lv_crepe, CREPE_BASE_W, CREPE_BASE_H);
    lv_obj_set_pos(lv_crepe, (int)poele_cx - CREPE_BASE_W / 2, (int)poele_cy - CREPE_BASE_H / 2);
    lv_obj_set_style_radius(lv_crepe, LV_RADIUS_CIRCLE, 0);
    lv_obj_clear_flag(lv_crepe, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_set_style_border_width(lv_crepe, 1, 0);
    lv_obj_set_style_border_color(lv_crepe, COL_GOLD, 0);
    lv_obj_set_style_border_opa(lv_crepe, LV_OPA_70, 0);
    lv_obj_set_style_bg_color(lv_crepe, COL_GOLD, 0);
    lv_obj_set_style_bg_grad_color(lv_crepe, COL_YELLOW_DK, 0);
    lv_obj_set_style_bg_grad_dir(lv_crepe, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(lv_crepe, LV_OPA_COVER, 0);
    lv_obj_set_style_shadow_color(lv_crepe, COL_YELLOW, 0);
    lv_obj_set_style_shadow_width(lv_crepe, 10, 0);
    lv_obj_set_style_shadow_spread(lv_crepe, 2, 0);
    lv_obj_set_style_shadow_opa(lv_crepe, LV_OPA_60, 0);

    lv_score_crepe_label = create_score_hud(lv_crepe_cont, 48, 6);
    create_hearts_hud(lv_crepe_cont, lv_coeur_crepe, SCREEN_W - 108, 6);

    lv_turb_label = lv_label_create(lv_crepe_cont);
    lv_label_set_text(lv_turb_label, "TURB: --");
    lv_obj_set_style_text_color(lv_turb_label, COL_ORANGE, 0);
    lv_obj_set_style_shadow_color(lv_turb_label, COL_ORANGE, 0);
    lv_obj_set_style_shadow_width(lv_turb_label, 6, 0);
    lv_obj_set_style_shadow_opa(lv_turb_label, LV_OPA_40, 0);
    lv_obj_align(lv_turb_label, LV_ALIGN_TOP_MID, 0, 10);

    lv_hint_crepe = lv_label_create(lv_crepe_cont);
    lv_label_set_text(lv_hint_crepe, "Secouez vers le haut pour lancer !");
    lv_obj_set_style_text_color(lv_hint_crepe, COL_YELLOW, 0);
    lv_obj_set_style_shadow_color(lv_hint_crepe, COL_YELLOW, 0);
    lv_obj_set_style_shadow_width(lv_hint_crepe, 6, 0);
    lv_obj_set_style_shadow_opa(lv_hint_crepe, LV_OPA_40, 0);
    lv_obj_align(lv_hint_crepe, LV_ALIGN_BOTTOM_MID, 0, -10);

    lv_gameover_crepe = create_gameover_panel(lv_crepe_cont, btn_back_cb, &lv_btn_retour_crepe, "GAME OVER", COL_RED);

    /* ══════════════════════════════════════════════════════════
     * ÉCRAN 4 : LABYRINTHE
     * ══════════════════════════════════════════════════════════ */
    lv_maze_bg = lv_obj_create(lv_maze_cont);
    lv_obj_set_size(lv_maze_bg, SCREEN_W, SCREEN_H);
    lv_obj_set_style_radius(lv_maze_bg, 0, 0);
    lv_obj_set_style_border_width(lv_maze_bg, 0, 0);
    lv_obj_set_style_pad_all(lv_maze_bg, 0, 0);
    lv_obj_clear_flag(lv_maze_bg, LV_OBJ_FLAG_SCROLLABLE);

    /* Création des murs génériques (masqués par défaut) */
    for(int i = 0; i < MAX_WALLS; i++) {
        lv_maze_walls[i] = lv_obj_create(lv_maze_bg);
        lv_obj_set_style_radius(lv_maze_walls[i], 0, 0);
        lv_obj_set_style_border_width(lv_maze_walls[i], 0, 0);
        lv_obj_add_flag(lv_maze_walls[i], LV_OBJ_FLAG_HIDDEN);
    }

    /* Arrivée */
    lv_maze_goal = lv_obj_create(lv_maze_bg);
    lv_obj_set_style_radius(lv_maze_goal, 5, 0);
    lv_obj_set_style_border_width(lv_maze_goal, 0, 0);
    lv_obj_set_style_shadow_width(lv_maze_goal, 15, 0);
    lv_obj_clear_flag(lv_maze_goal, LV_OBJ_FLAG_SCROLLABLE);

    /* Bille */
    lv_maze_bille = lv_obj_create(lv_maze_bg);
    lv_obj_set_size(lv_maze_bille, BILLE_D, BILLE_D);
    lv_obj_set_style_radius(lv_maze_bille, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(lv_maze_bille, 0, 0);
    lv_obj_set_style_bg_color(lv_maze_bille, COL_METAL, 0);
    lv_obj_set_style_bg_grad_color(lv_maze_bille, COL_METAL_DK, 0);
    lv_obj_set_style_bg_grad_dir(lv_maze_bille, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_shadow_color(lv_maze_bille, lv_color_make(0,0,0), 0);
    lv_obj_set_style_shadow_width(lv_maze_bille, 6, 0);
    lv_obj_set_style_shadow_opa(lv_maze_bille, LV_OPA_60, 0);
    lv_obj_clear_flag(lv_maze_bille, LV_OBJ_FLAG_SCROLLABLE);

    /* Indication du niveau */
    lv_maze_lvl_label = lv_label_create(lv_maze_bg);
    lv_obj_set_style_text_color(lv_maze_lvl_label, COL_WHITE, 0);
    lv_obj_align(lv_maze_lvl_label, LV_ALIGN_TOP_LEFT, 20, 20);

    /* Panneau de Victoire Globale */
    lv_maze_win_panel = create_gameover_panel(lv_maze_cont, btn_back_cb, NULL, "VICTOIRE !", COL_GOLD);

    /* ══════════════════════════════════════════════════════════
     * ÉCRAN 5 : RÉGLAGES
     * ══════════════════════════════════════════════════════════ */
    lv_obj_t *sett_title = lv_label_create(lv_settings_cont);
    lv_label_set_text(sett_title, "MPU6050 — VALEURS EN DIRECT");
    lv_obj_set_style_text_color(sett_title, COL_CYAN, 0);
    lv_obj_set_style_text_letter_space(sett_title, 3, 0);
    lv_obj_set_style_shadow_color(sett_title, COL_CYAN, 0);
    lv_obj_set_style_shadow_width(sett_title, 12, 0);
    lv_obj_set_style_shadow_opa(sett_title, LV_OPA_50, 0);
    lv_obj_align(sett_title, LV_ALIGN_TOP_MID, 0, 28);

    lv_obj_t *sett_line = lv_obj_create(lv_settings_cont);
    lv_obj_set_size(sett_line, 360, 1);
    lv_obj_align(sett_line, LV_ALIGN_TOP_MID, 0, 60);
    lv_obj_set_style_bg_color(sett_line, COL_CYAN, 0);
    lv_obj_set_style_bg_opa(sett_line, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(sett_line, 0, 0);

    lv_obj_t *mpu_cont = lv_obj_create(lv_settings_cont);
    lv_obj_set_size(mpu_cont, 280, 120);
    lv_obj_align(mpu_cont, LV_ALIGN_CENTER, 0, 0);
    lv_obj_set_style_bg_color(mpu_cont, lv_color_make(0, 8, 20), 0);
    lv_obj_set_style_bg_opa(mpu_cont, LV_OPA_COVER, 0);
    lv_obj_set_style_radius(mpu_cont, 10, 0);
    lv_obj_clear_flag(mpu_cont, LV_OBJ_FLAG_SCROLLABLE);
    apply_neon_border(mpu_cont, COL_MAGENTA, 1, 10);

    lv_mpu_label = lv_label_create(mpu_cont);
    lv_label_set_text(lv_mpu_label, "X:  0.00 m/s2\n\nY:  0.00 m/s2\n\nZ:  0.00 m/s2");
    lv_obj_set_style_text_color(lv_mpu_label, COL_WHITE, 0);
    lv_obj_set_style_text_line_space(lv_mpu_label, 4, 0);
    lv_obj_align(lv_mpu_label, LV_ALIGN_CENTER, 0, 0);

    lv_obj_t *btn_back = lv_button_create(lv_settings_cont);
    lv_obj_set_size(btn_back, 120, 40);
    lv_obj_align(btn_back, LV_ALIGN_BOTTOM_LEFT, 18, -18);
    lv_obj_add_event_cb(btn_back, btn_back_cb, LV_EVENT_CLICKED, NULL);
    style_neon_button(btn_back, COL_RED);

    lv_obj_t *lbl_back_sett = lv_label_create(btn_back);
    lv_label_set_text(lbl_back_sett, LV_SYMBOL_LEFT "  Retour");
    lv_obj_set_style_text_color(lbl_back_sett, COL_RED, 0);
    lv_obj_center(lbl_back_sett);

    lv_obj_t *lbl_axis = lv_label_create(lv_settings_cont);
    lv_label_set_text(lbl_axis, "X/Y = Axes 2D  |  Z = lancer");
    lv_obj_set_style_text_color(lbl_axis, COL_YELLOW, 0);
    lv_obj_align(lbl_axis, LV_ALIGN_BOTTOM_MID, 0, -22);
}

/* ============================================================
 * MYSETUP
 * ============================================================ */
void mySetup(void) {
    Serial.begin(115200);
    Serial.println("[SYSTEME] Configuration du capteur...");
    Wire.begin();

    if (!mpu.begin()) {
        Serial.println("[ERREUR] MPU6050 introuvable !");
        while (1) { delay(10); }
    }

    mpu.setAccelerometerRange(MPU6050_RANGE_8_G);
    mpu.setGyroRange(MPU6050_RANGE_500_DEG);
    mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

    Serial.println("[SYSTEME] Generation des ecrans...");
    ui_init();
    Serial.println("[SYSTEME] Console prete au menu principal.");
}

void loop(void) { /* FreeRTOS */ }

/* ============================================================
 * MYTASK — tâche FreeRTOS 50 FPS (20 ms)
 * ============================================================ */
void myTask(void *pvParameters) {
    TickType_t xLastWakeTime = xTaskGetTickCount();

    while (1) {
        frame_count++;
        sensors_event_t a, g, temp;
        mpu.getEvent(&a, &g, &temp);

        float ax = a.acceleration.x - coefp_x;
        float ay = a.acceleration.y - coefp_y;

        /* ══════════════════════════════════════════════
         * STATE_CATCH_GAME
         * ══════════════════════════════════════════════ */
        if (current_state == STATE_CATCH_GAME && !game_over_catch && !catch_win) {

            int vitesse = 0;
            if      (ax < -2.0f) vitesse =  8;
            else if (ax < -0.5f) vitesse =  3;
            else if (ax >  2.0f) vitesse = -8;
            else if (ax >  0.5f) vitesse = -3;

            raq_x = constrain(raq_x + vitesse, 0, SCREEN_W - raq_w);

            int  i                = objet_actif_idx;
            bool changement_balle = false;
            bool balle_attrapee   = false;

            if (objets[i].actif) {
                objets[i].y += OBJ_VITESSE;
                if (check_collision_catch(objets[i].x, objets[i].y)) {
                    score_catch += 10;
                    changement_balle = true;
                    balle_attrapee   = true;
                } else if (objets[i].y > SCREEN_H) {
                    vies_catch--;
                    changement_balle = true;
                    balle_attrapee   = false;
                }
            }

            if (lvglLock(pdMS_TO_TICKS(10))) {
                lv_obj_set_x(lv_raquette, raq_x);

                if (changement_balle) {
                    lv_obj_add_flag(objets[i].obj, LV_OBJ_FLAG_HIDDEN);
                    objets[i].actif = 0;

                    if (balle_attrapee) {
                        /* ── Rétrécissement linéaire de la raquette ── */
                        caught_balls++;
                        int boules_restantes = CATCH_WIN_BALLS - caught_balls;
                        raq_w = (RAQ_W_INIT * boules_restantes) / CATCH_WIN_BALLS;

                        if (caught_balls >= CATCH_WIN_BALLS) {
                            catch_win = 1;
                            raq_w     = 0;
                            lv_obj_set_width(lv_raquette, 1);
                            lv_obj_add_flag(lv_raquette, LV_OBJ_FLAG_HIDDEN);
                            lv_obj_clear_flag(lv_gagner_catch, LV_OBJ_FLAG_HIDDEN);
                        } else {
                            raq_x = constrain(raq_x, 0, SCREEN_W - raq_w);
                            lv_obj_set_width(lv_raquette, raq_w);
                            lv_obj_set_x(lv_raquette, raq_x);

                            lv_color_t raq_col;
                            int pct = (caught_balls * 100) / CATCH_WIN_BALLS;
                            if      (pct < 34) raq_col = COL_CYAN;
                            else if (pct < 67) raq_col = COL_YELLOW;
                            else               raq_col = COL_RED;
                            
                            lv_obj_set_style_bg_color(lv_raquette, raq_col, 0);
                            lv_obj_set_style_shadow_color(lv_raquette, raq_col, 0);

                            objet_actif_idx = (objet_actif_idx + 1) % NB_OBJETS;
                            objet_reset(objet_actif_idx);
                        }
                    } else {
                        /* Balle manquée : vie perdue */
                        if (vies_catch <= 0) {
                            game_over_catch = 1;
                            lv_obj_clear_flag(lv_gameover_catch, LV_OBJ_FLAG_HIDDEN);
                        } else {
                            int ci = vies_catch;
                            lv_obj_set_style_text_color(lv_coeur_catch[ci], COL_GREY, 0);
                            lv_obj_set_style_shadow_opa(lv_coeur_catch[ci], LV_OPA_TRANSP, 0);
                            objet_actif_idx = (objet_actif_idx + 1) % NB_OBJETS;
                            objet_reset(objet_actif_idx);
                        }
                    }
                } else {
                    lv_obj_set_pos(objets[i].obj, objets[i].x, objets[i].y);
                }

                char buf[16];
                snprintf(buf, sizeof(buf), "%d", score_catch);
                lv_label_set_text(lv_score_catch_label, buf);

                char pbuf[16];
                snprintf(pbuf, sizeof(pbuf), "%d / 12", caught_balls);
                lv_label_set_text(lv_catch_progress_label, pbuf);

                lvglUnlock();
            }
        }

        /* ══════════════════════════════════════════════
         * STATE_CREPE_GAME  — Top-Down, pseudo-3D
         * ══════════════════════════════════════════════ */
        else if (current_state == STATE_CREPE_GAME && !game_over_crepe) {

            float vx_poele = 0.0f, vy_poele = 0.0f;
            if      (ax < -2.0f) vx_poele =  8.0f;
            else if (ax < -0.5f) vx_poele =  3.0f;
            else if (ax >  2.0f) vx_poele = -8.0f;
            else if (ax >  0.5f) vx_poele = -3.0f;

            if      (ay < -2.0f) vy_poele =  8.0f;
            else if (ay < -0.5f) vy_poele =  3.0f;
            else if (ay >  2.0f) vy_poele = -8.0f;
            else if (ay >  0.5f) vy_poele = -3.0f;

            float half_d = (float)(POELE_D / 2);
            float margin = (float)POELE_MARGIN;
            float panel_w = 40.0f;
            poele_cx = constrain(poele_cx + vx_poele,
                                 panel_w + half_d + margin,
                                 (float)SCREEN_W - panel_w - half_d - margin);
            poele_cy = constrain(poele_cy + vy_poele,
                                 32.0f + half_d + margin,
                                 (float)SCREEN_H - half_d - margin);

            if (crepe_au_repos) {
                crepe_screen_x = poele_cx;
                crepe_screen_y = poele_cy;
            }

            if (jump_cooldown > 0) jump_cooldown--;

            float az = a.acceleration.z;
            if (crepe_au_repos && jump_cooldown == 0 &&
                (az > JUMP_THRESHOLD || az < -(JUMP_THRESHOLD - 4.0f)))
            {
                crepe_vz            = CREPE_JUMP_VZ;
                crepe_z             = 0.0f;
                crepe_en_vol        = true;
                crepe_au_repos      = false;
                jump_cooldown       = JUMP_COOLDOWN;
                crepe_lancer_x      = poele_cx;
                crepe_lancer_y      = poele_cy;
                crepe_screen_x      = poele_cx;
                crepe_screen_y      = poele_cy;
                turb_vx = 0.0f;
                turb_vy = 0.0f;
            }

            bool event_crepe         = false;
            bool crepe_rattrapee_ok  = false;

            if (crepe_en_vol) {
                crepe_vz -= CREPE_GRAV_Z;
                crepe_z  += crepe_vz;

                float turb_amp = TURB_BASE + (float)score_crepe * TURB_SCORE_FACT;
                if (turb_amp > TURB_MAX) turb_amp = TURB_MAX;

                if ((frame_count % 8) == 0) {
                    turb_vx += prng_float() * turb_amp;
                    turb_vy += prng_float() * turb_amp;
                    turb_vx *= 0.7f;
                    turb_vy *= 0.7f;
                }
                crepe_screen_x += turb_vx;
                crepe_screen_y += turb_vy;

                if (crepe_screen_x < 44.0f) {
                    crepe_screen_x = 44.0f; turb_vx = fabsf(turb_vx);
                }
                if (crepe_screen_x > (float)(SCREEN_W - 44)) {
                    crepe_screen_x = (float)(SCREEN_W - 44); turb_vx = -fabsf(turb_vx);
                }
                if (crepe_screen_y < 34.0f) {
                    crepe_screen_y = 34.0f; turb_vy = fabsf(turb_vy);
                }
                if (crepe_screen_y > (float)(SCREEN_H - 14)) {
                    crepe_screen_y = (float)(SCREEN_H - 14); turb_vy = -fabsf(turb_vy);
                }

                if (crepe_z <= 0.0f && crepe_vz < 0.0f) {
                    crepe_z      = 0.0f;
                    crepe_vz     = 0.0f;
                    crepe_en_vol = false;
                    event_crepe  = true;

                    if (check_collision_crepe()) {
                        score_crepe += 10;
                        crepe_rattrapee_ok = true;
                    } else {
                        vies_crepe--;
                    }
                }
            }

            float crepe_z_max = (CREPE_JUMP_VZ * CREPE_JUMP_VZ) / (2.0f * CREPE_GRAV_Z);
            float norm_z = (crepe_z_max > 0.0f) ?
                           constrain(crepe_z / crepe_z_max, 0.0f, 1.0f) : 0.0f;

            int cw = (int)(CREPE_BASE_W + norm_z * (float)(CREPE_MAX_W - CREPE_BASE_W));
            int ch = (int)(CREPE_BASE_H + norm_z * (float)(CREPE_MAX_H - CREPE_BASE_H));

            lv_opa_t crepe_opa = (lv_opa_t)(LV_OPA_60 + (int)(norm_z * (LV_OPA_COVER - LV_OPA_60)));
            int glow_w = (int)(10.0f + norm_z * 20.0f);
            bool voyant_tick = ((frame_count % 25) == 0);

            if (lvglLock(pdMS_TO_TICKS(10))) {

                int pd = POELE_D;
                int px = (int)poele_cx - pd / 2;
                int py = (int)poele_cy - pd / 2;
                lv_obj_set_pos(lv_poele_disc,  px, py);
                lv_obj_set_pos(lv_poele_inner, px + 7, py + 7);
                lv_obj_set_pos(lv_poele_manche,
                               px + pd - 4,
                               py + (pd - POELE_MANCHE_H) / 2);

                lv_obj_set_size(lv_crepe, cw, ch);
                lv_obj_set_pos(lv_crepe,
                               (int)crepe_screen_x - cw / 2,
                               (int)crepe_screen_y - ch / 2);
                lv_obj_set_style_bg_opa(lv_crepe, crepe_opa, 0);
                lv_obj_set_style_shadow_width(lv_crepe, glow_w, 0);

                if (!crepe_au_repos) {
                    lv_obj_add_flag(lv_hint_crepe, LV_OBJ_FLAG_HIDDEN);
                }

                if (event_crepe) {
                    if (crepe_rattrapee_ok) {
                        crepe_reset_in_poele();
                        lv_obj_set_size(lv_crepe, CREPE_BASE_W, CREPE_BASE_H);
                        lv_obj_set_pos(lv_crepe,
                                       (int)poele_cx - CREPE_BASE_W / 2,
                                       (int)poele_cy - CREPE_BASE_H / 2);
                        lv_obj_set_style_bg_opa(lv_crepe, LV_OPA_COVER, 0);
                        lv_obj_set_style_shadow_width(lv_crepe, 10, 0);
                        lv_obj_clear_flag(lv_hint_crepe, LV_OBJ_FLAG_HIDDEN);
                    } else {
                        if (vies_crepe <= 0) {
                            game_over_crepe = 1;
                            lv_obj_clear_flag(lv_gameover_crepe, LV_OBJ_FLAG_HIDDEN);
                        } else {
                            int ci = vies_crepe;
                            lv_obj_set_style_text_color(lv_coeur_crepe[ci], COL_GREY, 0);
                            lv_obj_set_style_shadow_opa(lv_coeur_crepe[ci], LV_OPA_TRANSP, 0);
                            crepe_reset_in_poele();
                            lv_obj_set_size(lv_crepe, CREPE_BASE_W, CREPE_BASE_H);
                            lv_obj_set_pos(lv_crepe,
                                           (int)poele_cx - CREPE_BASE_W / 2,
                                           (int)poele_cy - CREPE_BASE_H / 2);
                            lv_obj_set_style_bg_opa(lv_crepe, LV_OPA_COVER, 0);
                            lv_obj_set_style_shadow_width(lv_crepe, 10, 0);
                            lv_obj_clear_flag(lv_hint_crepe, LV_OBJ_FLAG_HIDDEN);
                        }
                    }
                }

                char buf[16];
                snprintf(buf, sizeof(buf), "%d", score_crepe);
                lv_label_set_text(lv_score_crepe_label, buf);

                float ta = TURB_BASE + (float)score_crepe * TURB_SCORE_FACT;
                if (ta > TURB_MAX) ta = TURB_MAX;
                const char *turb_str;
                lv_color_t   turb_col;
                if      (ta < 0.8f)  { turb_str = "TURB: LOW";  turb_col = COL_GREEN;   }
                else if (ta < 1.6f)  { turb_str = "TURB: MED";  turb_col = COL_YELLOW;  }
                else if (ta < 2.8f)  { turb_str = "TURB: HIGH"; turb_col = COL_ORANGE;  }
                else                 { turb_str = "TURB: MAX!"; turb_col = COL_RED;      }
                lv_label_set_text(lv_turb_label, turb_str);
                lv_obj_set_style_text_color(lv_turb_label, turb_col, 0);
                lv_obj_set_style_shadow_color(lv_turb_label, turb_col, 0);

                if (voyant_tick) {
                    for (int v = 0; v < NB_VOYANTS; v++) {
                        bool allume = ((frame_count / 25 + v) % 3) != 0;
                        lv_obj_set_style_bg_opa(lv_voyants[v],
                            allume ? LV_OPA_COVER : LV_OPA_20, 0);
                        lv_obj_set_style_shadow_opa(lv_voyants[v],
                            allume ? LV_OPA_80 : LV_OPA_10, 0);
                    }
                }

                lvglUnlock();
            }
        }

        /* ══════════════════════════════════════════════
         * STATE_MAZE_GAME  — Inertie & Labyrinthe
         * ══════════════════════════════════════════════ */
        else if (current_state == STATE_MAZE_GAME && !maze_game_win) {

            /* Accélération sur X et Y */
            bille_vx -= ax * 0.5f;
            bille_vy -= ay * 0.5f;

            /* Friction du sol */
            bille_vx *= 0.88f; 
            bille_vy *= 0.88f;
            
            float next_x = bille_x + bille_vx;
            float next_y = bille_y + bille_vy;

            /* Hitbox de la bille */
            float b_right = next_x + BILLE_D;
            float b_bottom = next_y + BILLE_D;
            bool hit_wall = false;

            /* 1. Collision avec les 4 bordures extérieures de l'écran */
            if (next_x < 10.0f || b_right > (SCREEN_W - 10.0f) || 
                next_y < 10.0f || b_bottom > (SCREEN_H - 10.0f)) {
                hit_wall = true;
            }

            /* 2. Collision avec les murs intérieurs du niveau */
            if (!hit_wall) {
                for(int i = 0; i < lvl_num_walls[maze_level]; i++) {
                    MazeRect w = lvl_walls[maze_level][i];
                    if (next_x < w.x + w.w && b_right > w.x && next_y < w.y + w.h && b_bottom > w.y) {
                        hit_wall = true;
                        break;
                    }
                }
            }

            if (lvglLock(pdMS_TO_TICKS(10))) {
                if (hit_wall) {
                    /* On a touché un mur : Restart immédiat ! */
                    bille_x = (float)lvl_starts[maze_level].x;
                    bille_y = (float)lvl_starts[maze_level].y;
                    bille_vx = 0.0f;
                    bille_vy = 0.0f;
                } else {
                    /* On continue à avancer */
                    bille_x = next_x;
                    bille_y = next_y;
                    
                    /* Vérification de la zone d'Arrivée */
                    MazeRect goal = lvl_goals[maze_level];
                    if (bille_x < goal.x + goal.w && bille_x + BILLE_D > goal.x && 
                        bille_y < goal.y + goal.h && bille_y + BILLE_D > goal.y) {
                        
                        /* On a atteint le but ! */
                        if (maze_level < MAX_LEVELS - 1) {
                            load_maze_level(maze_level + 1); /* Niveau Suivant */
                        } else {
                            maze_game_win = true; /* Fin du jeu ultime */
                            lv_obj_clear_flag(lv_maze_win_panel, LV_OBJ_FLAG_HIDDEN);
                        }
                    }
                }
                
                /* Application de la position sur l'UI LVGL */
                lv_obj_set_pos(lv_maze_bille, (int)bille_x, (int)bille_y);
                lvglUnlock();
            }
        }

        /* ══════════════════════════════════════════════
         * STATE_SETTINGS
         * ══════════════════════════════════════════════ */
        else if (current_state == STATE_SETTINGS) {
            if (lvglLock(pdMS_TO_TICKS(10))) {
                String txt = "X:  " + String(a.acceleration.x, 2) + " m/s2\n\n" +
                             "Y:  " + String(a.acceleration.y, 2) + " m/s2\n\n" +
                             "Z:  " + String(a.acceleration.z, 2) + " m/s2";
                lv_label_set_text(lv_mpu_label, txt.c_str());
                lvglUnlock();
            }
        }

        vTaskDelayUntil(&xLastWakeTime, pdMS_TO_TICKS(20));
    }
}

#else
#include <cstdio>
int main(void) {
    lv_init();
    return 0;
}
#endif