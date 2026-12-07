/* 莫斯电码树: learn Morse with a binary tree. Joystick left = dit, right = dah. */
#include "hachi.h"

void *memcpy(void *d, const void *s, unsigned long n) {
    unsigned char *a = d; const unsigned char *b = s;
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, unsigned long n) {
    unsigned char *a = d;
    while (n--) *a++ = (unsigned char)c;
    return d;
}

#include "morse.c"
#include "sprites/tree_bg.h"
#include "sprites/edge1l.h"
#include "sprites/edge1r.h"
#include "sprites/edge2l.h"
#include "sprites/edge2r.h"
#include "sprites/edge3l.h"
#include "sprites/edge3r.h"
#include "sprites/edge4l.h"
#include "sprites/edge4r.h"
#include "sprites/node_hi.h"
#include "sprites/node_bad.h"
#include "sprites/node_ok.h"
#include "sprites/node_box.h"
#include "sprites/root_hi.h"
#include "sprites/lamp_on.h"
#include "sprites/lamp_off.h"
#include "sprites/arr_l.h"
#include "sprites/arr_r.h"
#include "sprites/arr_u.h"
#include "sprites/arr_d.h"

/* ---------- palette and layout ---------- */
#define C_BG 0x0e1822
#define C_BAR 0x0a131b
#define C_LINE 0x23323f
#define C_CREAM 0xf2e6c9
#define C_MUTED 0x8a9aa8
#define C_DIM 0x6b7c8a
#define C_LOCKED 0x34444f
#define C_AMBER 0xffb340
#define C_RED 0xff5a4f
#define C_GREEN 0x5cc878
#define C_CYAN 0x4fd1c5
#define C_INK 0x0e1822

#define TREE_TOP 48
#define TREE_Y0 70
#define TREE_ROW 52
#define PANEL_Y 300
#define FOOT_Y 444
#define TEXT_LIMIT 238000

#define TONE_HZ 700
#define VOLUME 80
#define FLASH_MS 500
#define DEMO_STEP_MS 380
#define RESULT_MS 900
#define CHALLENGE_MS 60000

/* save slots */
enum { S_LEVEL, S_MASTERED, S_BEST_SCORE, S_BEST_STREAK, S_BEST_RATE, S_SETTINGS };
#define SET_SPEED_MASK 3
#define SET_MUTE 4
#define SET_TUTORIAL_DONE 8

enum { SC_TUTORIAL, SC_MENU, SC_FREE, SC_PRACTICE, SC_LISTEN, SC_CHALLENGE, SC_SETTINGS };
enum { LBL_FULL, LBL_PROGRESS };

static const unsigned char ADV[95] = {5,4,6,11,9,13,12,3,5,5,7,10,4,7,4,7,10,7,9,10,10,10,10,9,10,10,4,4,10,10,10,8,13,11,11,11,12,10,9,12,12,4,8,11,9,14,12,13,10,13,10,10,10,11,11,16,11,10,10,6,6,6,7,7,4,9,10,9,10,9,6,10,9,4,4,8,4,14,9,9,10,10,6,8,6,9,8,13,8,8,8,6,4,6,9};

static const char *const WORDS[] = {
    "CAT", "DOG", "SUN", "MOON", "STAR", "TREE", "FISH", "BIRD", "WIND", "RAIN",
    "SNOW", "FIRE", "HOME", "BOOK", "CODE", "WAVE", "SHIP", "SEA", "SKY", "MAP",
    "KEY", "BOX", "CUP", "HAT", "RED", "BLUE", "GOLD", "TIME", "NOTE", "SONG",
    "LAMP", "DESK", "MILK", "TEA", "RICE", "CAKE", "PARK", "ROAD", "CITY", "HILL",
    "LAKE", "ROCK", "LEAF", "ROSE", "BEAR", "WOLF", "FROG", "DUCK", "JAZZ", "QUIZ",
    "ZERO", "JUMP", "VOTE", "WAX", "YES", "HELLO", "RADIO", "MORSE", "SIGNAL", "QUICK",
};
#define N_WORDS ((int)(sizeof WORDS / sizeof WORDS[0]))

static const char *const MENU_NAMES[] = {"自由发报", "发报练习", "听码", "限时挑战", "设置"};
static const char *const MENU_INFO[][2] = {
    {"随便发，屏幕实时翻译", "树上全部字母都能打"},
    {"照着题目发电码", "答对 3 次算掌握，解锁下一层"},
    {"听声音，把电码发回来", "答完会演示正确路径"},
    {"60 秒内发得越多越好", "全部解锁后出英文单词"},
    {"电码速度和声音", "敲击和听码使用同一速度"},
};
static const char *const SPEED_NAMES[] = {"慢", "中", "快"};
static const int SPEED_DIT[] = {160, 110, 80};

/* ---------- state ---------- */
static uint32_t g_now;
static int scene;
static keyer_t key;
static progress_t prog;
static int settings, best_score, best_streak, best_rate;
static int saved_level = -1;
static uint32_t saved_mastered = 0xFFFFFFFFu;
static uint32_t rng = 0x9e3779b9u;

static uint32_t lamp_until;
static int flash_node, flash_kind; /* kind: 0 path, 1 ok, 2 bad */
static uint32_t flash_until;
static const char *status_msg; static int status_rgb; static uint32_t status_until;

/* demo / playback of a letter's path */
static char demo_code[5]; static int demo_len, demo_step, demo_active, demo_sound;
static uint32_t demo_at;
static int demo_then; /* 0 nothing, 1 next question */

/* question modes */
static char target; static char last_target;
static uint32_t next_at; /* 0 = none */
static int menu_sel, set_sel;
static uint32_t reset_armed_until; /* 0 = not armed */
#define RESET_CONFIRM_MS 3000
static int listen_streak, listen_ready;
/* challenge */
static int ch_running, ch_over, ch_score, ch_new_best;
static uint32_t ch_end;
static char ch_word[8]; static int ch_pos, ch_len;
/* tutorial */
static const char SOS[] = "SOS"; static int tut_pos; static int tut_done;

static int text_work, text_lines;

/* ---------- small helpers ---------- */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static int sound_on(void) { return !(settings & SET_MUTE); }
static int dit_ms(void) { return SPEED_DIT[settings & SET_SPEED_MASK]; }
static int element_ms(int dah) { return dah ? 3 * dit_ms() : dit_ms(); }
static void tone(int hz, int ms) { if (sound_on()) hachi_tone(hz, ms, VOLUME); }

static int char_w(unsigned cp, int px) { return (cp >= 32 && cp < 127) ? ADV[cp - 32] * px : 16 * px; }
static unsigned next_cp(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    unsigned c = *p++;
    if (c >= 0xe0 && p[0] && p[1]) { c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2; }
    else if (c >= 0xc0 && p[0]) { c = ((c & 31) << 6) | (p[0] & 63); p++; }
    *s = (const char *)p;
    return c;
}
static int text_w(const char *s, int px) { int w = 0; while (*s) w += char_w(next_cp(&s), px); return (w + 15) / 16; }
/* Firmware R326 stops the component when text starts off screen or a UTF-8
 * sequence is cut, so clamp the origin and trim to a character boundary. */
static void txt(int x, int y, int px, int rgb, const char *s) {
    int n = slen(s);
    if (n <= 0 || y < 0 || y >= 480 || x >= 640) return;
    if (x < 0) x = 0;
    if (n > 127) { n = 127; while (n > 0 && (s[n] & 0xc0) == 0x80) n--; }
    if (n <= 0) return;
    int chars = 0;
    for (int i = 0; i < n; i++) chars += (s[i] & 0xc0) != 0x80;
    int cost = chars * px * px;
    if (text_lines >= 40 || text_work + cost > TEXT_LIMIT) return;
    text_lines++; text_work += cost;
    hachi_text(x, y, px, rgb, s, (unsigned)n);
}
static void txt_r(int right, int y, int px, int rgb, const char *s) { txt(right - text_w(s, px), y, px, rgb, s); }
static void txt_c(int cx, int y, int px, int rgb, const char *s) { txt(cx - text_w(s, px) / 2, y, px, rgb, s); }

static char *fmt_int(char *p, int v) {
    char tmp[12]; int n = 0;
    if (v < 0) { *p++ = '-'; v = -v; }
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) *p++ = tmp[--n];
    *p = 0;
    return p;
}
static char *cat(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }

static void status(const char *msg, int rgb, int ms) { status_msg = msg; status_rgb = rgb; status_until = g_now + (uint32_t)ms; }

/* ---------- persistence ---------- */
static void save_progress(void) {
    if (prog.level != saved_level) { hachi_save(S_LEVEL, prog.level); saved_level = prog.level; }
    if (prog.mastered != saved_mastered) { hachi_save(S_MASTERED, (int)prog.mastered); saved_mastered = prog.mastered; }
}
static void save_settings(void) { hachi_save(S_SETTINGS, settings); }

/* Clears levels, mastery and best scores; keeps speed, sound and the tutorial flag. */
static void reset_progress(void) {
    memset(&prog, 0, sizeof prog);
    prog.level = 1;
    best_score = best_streak = best_rate = 0;
    hachi_save(S_LEVEL, 1); hachi_save(S_MASTERED, 0);
    hachi_save(S_BEST_SCORE, 0); hachi_save(S_BEST_STREAK, 0); hachi_save(S_BEST_RATE, 0);
    saved_level = 1; saved_mastered = 0;
    status("已重置，从第 1 关重新开始", C_GREEN, 2000);
}
static int reset_armed(void) { return reset_armed_until && (int32_t)(reset_armed_until - g_now) > 0; }

/* ---------- tree geometry ---------- */
static int node_x(int n) { int d = node_depth(n); int k = n - (1 << d); return (2 * k + 1) * 320 / (1 << d); }
static int node_y(int n) { return TREE_Y0 + node_depth(n) * TREE_ROW; }
static int on_path(int n, int end) {
    int dn = node_depth(n), de = node_depth(end);
    return end > 0 && dn <= de && (end >> (de - dn)) == n;
}

static const uint8_t *const EDGE_L[] = {0, edge1l, edge2l, edge3l, edge4l};
static const uint8_t *const EDGE_R[] = {0, edge1r, edge2r, edge3r, edge4r};
static const unsigned EDGE_LB[] = {0, sizeof edge1l, sizeof edge2l, sizeof edge3l, sizeof edge4l};
static const unsigned EDGE_RB[] = {0, sizeof edge1r, sizeof edge2r, sizeof edge3r, sizeof edge4r};
static const int EDGE_W[] = {0, edge1l_width, edge2l_width, edge3l_width, edge4l_width};
static const int EDGE_H[] = {0, edge1l_height, edge2l_height, edge3l_height, edge4l_height};

static void disc(int n, const uint8_t *s, int w, int h, unsigned bytes) {
    hachi_sprite(node_x(n) - w / 2, node_y(n) - h / 2, w, h, s, bytes);
}

/* path_end: highlighted path; mark: node with ok/bad disc; box: outlined target */
static void draw_tree(int path_end, int mark, int mark_kind, int box, int labels) {
    hachi_sprite(0, TREE_TOP, tree_bg_width, tree_bg_height, tree_bg, sizeof tree_bg);
    if (path_end >= 1) {
        disc(1, root_hi, root_hi_width, root_hi_height, sizeof root_hi);
        int d = node_depth(path_end);
        for (int i = d - 1; i >= 0; i--) {
            int c = path_end >> i, p = c >> 1, L = node_depth(c);
            if (c & 1) hachi_sprite(node_x(p) - 3, node_y(p) - 3, EDGE_W[L], EDGE_H[L], EDGE_R[L], EDGE_RB[L]);
            else hachi_sprite(node_x(c) - 3, node_y(p) - 3, EDGE_W[L], EDGE_H[L], EDGE_L[L], EDGE_LB[L]);
        }
        for (int i = d - 1; i >= 0; i--) disc(path_end >> i, node_hi, node_hi_width, node_hi_height, sizeof node_hi);
    }
    if (mark > 1 && mark < MORSE_NODES) {
        if (mark_kind == 2) disc(mark, node_bad, node_bad_width, node_bad_height, sizeof node_bad);
        else if (mark_kind == 1) disc(mark, node_ok, node_ok_width, node_ok_height, sizeof node_ok);
    }
    if (box > 1) disc(box, node_box, node_box_width, node_box_height, sizeof node_box);
    uint32_t unlocked = level_mask(prog.level);
    for (int n = 2; n < MORSE_NODES; n++) {
        char c = TREE[n];
        if (!c) continue;
        int rgb = C_CREAM;
        if ((n == mark && mark_kind) || on_path(n, path_end)) rgb = C_INK;
        else if (labels == LBL_PROGRESS) {
            uint32_t b = letter_bit(c);
            rgb = (prog.mastered & b) ? C_DIM : (unlocked & b) ? C_CREAM : C_LOCKED;
        }
        char s[2] = {c, 0};
        txt(node_x(n) - text_w(s, 20) / 2, node_y(n) - 12, 20, rgb, s);
    }
}

static void draw_lamp(void) {
    if (g_now < lamp_until) hachi_sprite(24, 318, lamp_on_width, lamp_on_height, lamp_on, sizeof lamp_on);
    else hachi_sprite(24, 318, lamp_off_width, lamp_off_height, lamp_off, sizeof lamp_off);
}

/* draws dits and dahs as bars; returns the x after the last element */
static int draw_code(int x, int y, const char *code, int rgb) {
    for (int i = 0; code[i]; i++) {
        int w = code[i] == '-' ? 40 : 14;
        hachi_rect(x, y, w, 14, rgb);
        x += w + 10;
    }
    return x;
}

static void draw_header(const char *title, const char *right) {
    hachi_rect(0, 0, 640, 44, C_BAR);
    txt(20, 10, 22, C_CREAM, title);
    if (right && right[0]) txt_r(620, 13, 18, C_MUTED, right);
}

typedef struct { const uint8_t *icon; unsigned bytes; const char *label; } hint_t;
static void draw_footer(const hint_t *h, int n) {
    hachi_rect(0, FOOT_Y, 640, 36, C_BAR);
    int x = 20;
    for (int i = 0; i < n; i++) {
        if (h[i].icon) { hachi_sprite(x, FOOT_Y + 9, 18, 18, h[i].icon, h[i].bytes); x += 24; }
        txt(x, FOOT_Y + 9, 17, C_MUTED, h[i].label);
        x += text_w(h[i].label, 17) + 22;
    }
}
#define HINT(i, l) {i, sizeof i, l}
static void footer_keying(const char *up_label, const char *a_label) {
    const char *down = (scene == SC_FREE && !key.len && key.space_pending) ? "空格" : "结束字母";
    hint_t h[6] = {HINT(arr_l, "点"), HINT(arr_r, "划"), HINT(arr_d, down), HINT(arr_u, up_label),
                   {0, 0, a_label}, {0, 0, "SW2 菜单"}};
    if (!a_label) h[4] = h[5];
    draw_footer(h, a_label ? 6 : 5);
}

static void draw_status(int x, int y) {
    if (status_msg && g_now < status_until) txt(x, y, 22, status_rgb, status_msg);
}

/* ---------- path demo ---------- */
static void demo_start(char letter, int sound, int then) {
    demo_len = morse_code_of(letter, demo_code);
    demo_step = 0; demo_active = demo_len > 0; demo_sound = sound; demo_then = then;
    demo_at = g_now + 250;
}
static int demo_node(void) {
    int n = 1;
    for (int i = 0; i < demo_step && i < demo_len; i++) n = n * 2 + (demo_code[i] == '-');
    return n;
}
static void demo_tick(void) {
    if (!demo_active || g_now < demo_at) return;
    if (demo_step >= demo_len) {
        demo_active = 0;
        if (demo_then) next_at = g_now + 300;
        return;
    }
    int ms = element_ms(demo_code[demo_step] == '-');
    tone(TONE_HZ, ms);
    lamp_until = g_now + (uint32_t)ms;
    demo_step++;
    demo_at = g_now + (uint32_t)(demo_sound ? ms + dit_ms() : (ms > DEMO_STEP_MS ? ms + dit_ms() : DEMO_STEP_MS));
}

/* ---------- questions ---------- */
static char pick_letter(void) {
    char set[27]; int n = level_letters(prog.level, set);
    char c;
    do c = set[rnd() % (uint32_t)n]; while (n > 1 && c == last_target);
    last_target = c;
    return c;
}

static void new_question(void) {
    target = pick_letter();
    keyer_reset(&key, 0);
    next_at = 0;
    if (scene == SC_LISTEN) { listen_ready = 0; demo_start(target, 1, 0); }
}

static void flash(int node, int kind) { flash_node = node; flash_kind = kind; flash_until = g_now + FLASH_MS; }

static void answer(int correct, int node) {
    int old_level = prog.level;
    progress_answer(&prog, target, correct);
    save_progress();
    if (correct) {
        flash(node, 1);
        tone(1046, 90);
        if (scene == SC_LISTEN) {
            listen_streak++;
            if (listen_streak > best_streak) { best_streak = listen_streak; hachi_save(S_BEST_STREAK, best_streak); }
        }
        if (prog.level > old_level) { status("解锁新的一层字母！", C_AMBER, 1800); tone(1318, 220); }
        else status("正确", C_GREEN, RESULT_MS);
        if (scene == SC_LISTEN) { keyer_reset(&key, 0); demo_start(target, 0, 1); demo_at = g_now + FLASH_MS; }
        else next_at = g_now + RESULT_MS;
    } else {
        flash(node, 2);
        tone(220, 160);
        if (scene == SC_LISTEN) listen_streak = 0;
        status("不对，看正确路径", C_RED, 1600);
        keyer_reset(&key, 0);
        demo_start(target, 0, 1);
        if (scene == SC_PRACTICE) demo_then = 0; /* practice retries the same letter */
    }
}

/* Called after each press in a question mode; judges divergence right away. */
static int prefix_ok(const char *code, char letter) {
    char t[5]; int n = morse_code_of(letter, t);
    int i = 0;
    for (; code[i]; i++) if (i >= n || code[i] != t[i]) return 0;
    return 1;
}

/* ---------- challenge ---------- */
static void ch_next_word(void) {
    if (prog.level >= MAX_LEVEL) {
        const char *w = WORDS[rnd() % (uint32_t)N_WORDS];
        ch_len = 0; while (w[ch_len] && ch_len < 7) { ch_word[ch_len] = w[ch_len]; ch_len++; }
    } else {
        char set[27]; int n = level_letters(prog.level, set);
        ch_len = 3 + (int)(rnd() % 3u);
        for (int i = 0; i < ch_len; i++) ch_word[i] = set[rnd() % (uint32_t)n];
    }
    ch_word[ch_len] = 0; ch_pos = 0;
    target = ch_word[0];
}
static void ch_start(void) {
    ch_running = 1; ch_over = 0; ch_score = 0; ch_new_best = 0;
    ch_end = g_now + CHALLENGE_MS;
    keyer_reset(&key, 0);
    ch_next_word();
}
static void ch_letter(int correct, int node) {
    keyer_reset(&key, 0);
    if (correct) { ch_score++; flash(node, 1); tone(1046, 60); }
    else { flash(node, 2); tone(220, 120); }
    ch_pos++;
    if (ch_pos >= ch_len) {
        if (correct) ch_score += 2;
        ch_next_word();
    } else target = ch_word[ch_pos];
}
static void ch_finish(void) {
    ch_running = 0; ch_over = 1;
    keyer_reset(&key, 0);
    if (ch_score > best_score) { best_score = ch_score; ch_new_best = 1; hachi_save(S_BEST_SCORE, best_score); }
    tone(880, 300);
}

/* ---------- scene control ---------- */
static void enter(int s) {
    scene = s;
    keyer_reset(&key, s == SC_FREE);
    demo_active = 0; next_at = 0; status_msg = 0; flash_until = 0; reset_armed_until = 0;
    ch_running = 0; ch_over = 0;
    if (s == SC_PRACTICE) new_question();
    if (s == SC_LISTEN) { listen_streak = 0; new_question(); }
    if (s == SC_TUTORIAL) { tut_pos = 0; tut_done = 0; target = SOS[0]; }
}

static void tutorial_finish(void) {
    settings |= SET_TUTORIAL_DONE;
    save_settings();
    enter(SC_MENU);
}

/* A letter was completed (by pause or by pressing down). */
static void on_letter(int result, char c, int node) {
    if (scene == SC_FREE) {
        if (result == K_INVALID) { flash(node, 2); tone(220, 160); status("无此字母", C_RED, 900); return; }
        if (result == K_LETTER) {
            flash(node, 0);
            int r = keyer_rate10(&key);
            if (r > best_rate) { best_rate = r; hachi_save(S_BEST_RATE, best_rate); }
        }
        return;
    }
    int ok = result == K_LETTER && c == target;
    if (scene == SC_TUTORIAL) {
        keyer_reset(&key, 0);
        if (ok) {
            flash(node, 1); tone(1046, 80);
            if (++tut_pos >= 3) { tut_done = 1; status("电报发出去了！", C_GREEN, 1600); next_at = g_now + 1600; }
            else target = SOS[tut_pos];
        } else { flash(node, 2); tone(220, 160); status("再试一次", C_RED, 1000); }
        return;
    }
    if (scene == SC_CHALLENGE) { if (ch_running) ch_letter(ok, node); return; }
    answer(ok, node);
}

static int keying_scene(void) {
    if (scene == SC_FREE || scene == SC_TUTORIAL) return 1;
    if (scene == SC_PRACTICE) return !next_at && !demo_active;
    if (scene == SC_LISTEN) return !next_at && !(demo_active && demo_then);
    if (scene == SC_CHALLENGE) return ch_running;
    return 0;
}

static void press(int dah) {
    if (scene == SC_TUTORIAL && tut_done) return;
    if (scene == SC_LISTEN && demo_active) demo_active = 0; /* typing stops the playback */
    if (scene == SC_LISTEN) listen_ready = 1;
    keyer_press_len(&key, dah, g_now, (uint32_t)element_ms(dah));
    tone(TONE_HZ, element_ms(dah));
    lamp_until = g_now + (uint32_t)element_ms(dah);
    if (scene == SC_FREE) {
        if (key.invalid) { char c; on_letter(keyer_commit(&key, &c), 0, 0); }
        return;
    }
    if (key.invalid || !prefix_ok(key.code, target)) {
        int node = key.invalid ? 0 : morse_node(key.code);
        on_letter(K_INVALID, 0, node);
    }
}

static void commit_now(void) {
    char c = 0;
    int node = morse_node(key.code);
    int r = keyer_commit(&key, &c);
    if (r != K_NONE) on_letter(r, c, node);
}

/* ---------- entry points ---------- */
void hachi_init(void) {
    hachi_canvas640();
    prog.level = hachi_load(S_LEVEL, 1);
    prog.mastered = (uint32_t)hachi_load(S_MASTERED, 0);
    progress_sanitize(&prog);
    saved_level = hachi_load(S_LEVEL, -1);
    saved_mastered = (uint32_t)hachi_load(S_MASTERED, 0);
    best_score = hachi_load(S_BEST_SCORE, 0);
    best_streak = hachi_load(S_BEST_STREAK, 0);
    best_rate = hachi_load(S_BEST_RATE, 0);
    settings = hachi_load(S_SETTINGS, 0) & 15;
    if ((settings & SET_SPEED_MASK) > 2) settings &= ~SET_SPEED_MASK;
    enter((settings & SET_TUTORIAL_DONE) ? SC_MENU : SC_TUTORIAL);
}

void hachi_event(int type, int a, int b) {
    (void)b;
    if (type != HACHI_KEY_DOWN) return;
    rng ^= g_now * 2654435761u + (uint32_t)a;
    if (a == HACHI_B) {
        if (scene == SC_TUTORIAL) tutorial_finish();
        else if (scene != SC_MENU) enter(SC_MENU);
        return;
    }
    if (scene == SC_MENU) {
        if (a == HACHI_UP || a == HACHI_LEFT) menu_sel = (menu_sel + 4) % 5;
        else if (a == HACHI_DOWN || a == HACHI_RIGHT) menu_sel = (menu_sel + 1) % 5;
        else if (a == HACHI_A) enter(SC_FREE + menu_sel);
        return;
    }
    if (scene == SC_SETTINGS) {
        int armed = reset_armed();
        reset_armed_until = 0; /* any key other than the confirming SW1 cancels */
        if (a == HACHI_UP) set_sel = (set_sel + 2) % 3;
        else if (a == HACHI_DOWN) set_sel = (set_sel + 1) % 3;
        else if (a == HACHI_A && set_sel == 2) {
            if (armed) { reset_progress(); if (sound_on()) hachi_tone(880, 160, VOLUME); }
            else { reset_armed_until = g_now + RESET_CONFIRM_MS; if (!reset_armed_until) reset_armed_until = 1; }
        }
        else if ((a == HACHI_LEFT || a == HACHI_RIGHT) && set_sel < 2) {
            if (set_sel == 0) {
                int sp = settings & SET_SPEED_MASK;
                sp = a == HACHI_RIGHT ? (sp + 1) % 3 : (sp + 2) % 3;
                settings = (settings & ~SET_SPEED_MASK) | sp;
            } else settings ^= SET_MUTE;
            save_settings();
            if (sound_on()) hachi_tone(TONE_HZ, 80, VOLUME);
        }
        return;
    }
    if (scene == SC_CHALLENGE && a == HACHI_A) { if (!ch_running) ch_start(); return; }
    if (scene == SC_FREE && a == HACHI_A) { keyer_reset(&key, 1); return; }
    if (scene == SC_LISTEN && a == HACHI_UP && !next_at && !(demo_active && demo_then)) {
        keyer_reset(&key, 0); demo_start(target, 1, 0); return;
    }
    if (!keying_scene()) return;
    if (a == HACHI_LEFT) press(0);
    else if (a == HACHI_RIGHT) press(1);
    else if (a == HACHI_DOWN) { if (scene == SC_FREE && !key.len && !key.invalid) keyer_space(&key); else commit_now(); }
    else if (a == HACHI_UP) keyer_backspace(&key);
}

/* ---------- drawing per scene ---------- */
static int current_path(void) {
    if (demo_active && !(scene == SC_LISTEN && demo_sound)) return demo_node();
    if (key.len) return morse_node(key.code);
    if (g_now < flash_until && flash_kind == 0) return flash_node;
    return 0;
}

static void draw_pause_bar(int x, int y) {
    int kind, p = keyer_pause(&key, g_now, &kind);
    if (kind == K_NONE) return;
    int w = 120;
    hachi_rect(x, y, w, 4, C_LINE);
    hachi_rect(x, y, w * p / 1000, 4, kind == K_LETTER ? C_AMBER : C_CYAN);
    txt(x + w + 12, y - 8, 16, C_MUTED, kind == K_LETTER ? "停一下＝结束字母" : "再停＝空格");
}

static void draw_keying_panel(int show_preview) {
    draw_lamp();
    int x = draw_code(84, 333, key.code, C_AMBER);
    draw_pause_bar(84, 362);
    if (show_preview && key.len) {
        char c = morse_letter(morse_node(key.code));
        char s[2] = {c ? c : '?', 0};
        txt(x + 8, 322, 34, c ? C_AMBER : C_RED, s);
    }
}

static void draw_free(void) {
    char right[40], *p = right;
    int r = keyer_rate10(&key);
    p = cat(p, "速度 "); p = fmt_int(p, r / 10); p = cat(p, " 字母/分");
    draw_header("自由发报", right);
    int mark = g_now < flash_until && flash_kind ? flash_node : 0;
    draw_tree(current_path(), mark, mark ? flash_kind : 0, 0, LBL_FULL);
    draw_keying_panel(1);
    char line[KEYER_OUT_MAX + 2]; p = cat(line, key.out); p = cat(p, "_");
    txt(24, 384, 28, C_CREAM, line);
    draw_status(400, 326);
    footer_keying("删除", "SW1 清空");
}

static void draw_question_tree(int show_box) {
    int mark = g_now < flash_until && flash_kind ? flash_node : 0;
    int box = 0;
    if (show_box && !(prog.mastered & letter_bit(target))) box = node_of_letter(target);
    draw_tree(current_path(), mark, mark ? flash_kind : 0, box, LBL_PROGRESS);
}

static int count_bits(uint32_t v) { int n = 0; while (v) { n += v & 1; v >>= 1; } return n; }

static void draw_practice(void) {
    char title[32], right[40], *p;
    p = cat(title, "发报练习  第 "); p = fmt_int(p, prog.level); cat(p, " 关");
    uint32_t m = level_mask(prog.level);
    p = cat(right, "已掌握 "); p = fmt_int(p, count_bits(prog.mastered & m)); p = cat(p, "/"); fmt_int(p, count_bits(m));
    draw_header(title, right);
    draw_question_tree(1);
    draw_keying_panel(0);
    char s[2] = {target, 0};
    txt(420, 314, 20, C_MUTED, "请发");
    txt(470, 300, 48, C_CREAM, s);
    char st[24]; p = cat(st, "连对 "); p = fmt_int(p, prog.streak[target - 'A'] > 3 ? 3 : prog.streak[target - 'A']); cat(p, "/3");
    if (prog.mastered & letter_bit(target)) cat(st, "  已掌握");
    txt(420, 360, 18, C_MUTED, st);
    draw_status(24, 390);
    footer_keying("删除", 0);
}

static void draw_listen(void) {
    char title[32], right[40], *p;
    p = cat(title, "听码  第 "); p = fmt_int(p, prog.level); cat(p, " 关");
    p = cat(right, "连对 "); p = fmt_int(p, listen_streak); p = cat(p, "  最高 "); fmt_int(p, best_streak);
    draw_header(title, right);
    draw_question_tree(0);
    draw_keying_panel(0);
    if (next_at || (demo_active && demo_then)) {
        char s[2] = {target, 0};
        txt(420, 314, 20, C_MUTED, "答案");
        txt(470, 300, 48, C_CREAM, s);
    } else if (demo_active) txt(420, 322, 24, C_AMBER, "听……");
    else txt(420, 322, 24, C_MUTED, "把听到的发回来");
    draw_status(24, 390);
    footer_keying("重听", 0);
}

static void draw_challenge(void) {
    char right[40], *p = right;
    if (ch_running) {
        int left = (int)(ch_end - g_now + 999) / 1000;
        p = cat(p, "剩余 "); p = fmt_int(p, left); p = cat(p, " 秒  得分 "); fmt_int(p, ch_score);
    } else { p = cat(p, "最高分 "); fmt_int(p, best_score); }
    draw_header("限时挑战", right);
    if (!ch_running) {
        draw_tree(0, 0, 0, 0, LBL_PROGRESS);
        hachi_rect(0, PANEL_Y, 640, FOOT_Y - PANEL_Y, C_BG);
        if (ch_over) {
            char s[40]; p = cat(s, "时间到  得分 "); fmt_int(p, ch_score);
            txt_c(320, 318, 30, C_CREAM, s);
            txt_c(320, 366, 20, ch_new_best ? C_AMBER : C_MUTED, ch_new_best ? "新纪录！" : "按 SW1 再来一局");
        } else {
            txt_c(320, 318, 26, C_CREAM, "60 秒内照着屏幕发");
            txt_c(320, 362, 20, C_MUTED, "按 SW1 开始");
        }
        hint_t h[2] = {{0, 0, "SW1 开始"}, {0, 0, "SW2 菜单"}};
        draw_footer(h, 2);
        return;
    }
    draw_question_tree(1);
    draw_keying_panel(0);
    /* word with done part, current letter and the rest */
    int x = 400, y = 312, px = 40;
    char done[8], cur[2] = {target, 0}, rest[8];
    int i;
    for (i = 0; i < ch_pos; i++) done[i] = ch_word[i];
    done[i] = 0;
    for (i = ch_pos + 1; i < ch_len; i++) rest[i - ch_pos - 1] = ch_word[i];
    rest[ch_len > ch_pos ? ch_len - ch_pos - 1 : 0] = 0;
    txt(x, y, px, C_DIM, done); x += text_w(done, px);
    txt(x, y, px, C_AMBER, cur);
    hachi_rect(x, y + px + 4, text_w(cur, px), 4, C_AMBER);
    x += text_w(cur, px);
    txt(x, y, px, C_CREAM, rest);
    footer_keying("删除", 0);
}

static void draw_menu(void) {
    char right[40], *p = right;
    p = cat(p, "第 "); p = fmt_int(p, prog.level); p = cat(p, " 关  已掌握 "); p = fmt_int(p, count_bits(prog.mastered)); cat(p, "/26");
    draw_header("莫斯电码树", right);
    for (int i = 0; i < 5; i++) {
        int y = 72 + i * 64;
        if (i == menu_sel) { hachi_rect(20, y - 8, 260, 52, 0x1d2d3b); hachi_rect(20, y - 8, 6, 52, C_AMBER); }
        txt(44, y + 4, 26, i == menu_sel ? C_CREAM : C_MUTED, MENU_NAMES[i]);
    }
    hachi_rect(300, 64, 2, 312, C_LINE);
    txt(330, 76, 28, C_AMBER, MENU_NAMES[menu_sel]);
    txt(330, 126, 20, C_CREAM, MENU_INFO[menu_sel][0]);
    txt(330, 160, 20, C_MUTED, MENU_INFO[menu_sel][1]);
    char s[40];
    p = cat(s, "挑战最高分 "); fmt_int(p, best_score); txt(330, 260, 18, C_MUTED, s);
    p = cat(s, "听码最高连对 "); fmt_int(p, best_streak); txt(330, 292, 18, C_MUTED, s);
    p = cat(s, "最快 "); p = fmt_int(p, best_rate / 10); cat(p, " 字母/分"); txt(330, 324, 18, C_MUTED, s);
    hint_t h[3] = {HINT(arr_u, "选择"), {0, 0, "SW1 进入"}, {0, 0, "全局键退出"}};
    draw_footer(h, 3);
}

static void draw_settings(void) {
    draw_header("设置", "");
    const char *names[2] = {"电码速度", "声音"};
    const char *vals[2] = {SPEED_NAMES[settings & SET_SPEED_MASK], sound_on() ? "开" : "关"};
    for (int i = 0; i < 2; i++) {
        int y = 110 + i * 80;
        if (i == set_sel) { hachi_rect(60, y - 14, 520, 60, 0x1d2d3b); hachi_rect(60, y - 14, 6, 60, C_AMBER); }
        txt(90, y, 26, C_CREAM, names[i]);
        hachi_sprite(400, y + 4, 18, 18, arr_l, sizeof arr_l);
        txt_c(470, y, 26, C_AMBER, vals[i]);
        hachi_sprite(522, y + 4, 18, 18, arr_r, sizeof arr_r);
    }
    int armed = reset_armed(), y = 270;
    if (set_sel == 2) { hachi_rect(60, y - 14, 520, 60, 0x1d2d3b); hachi_rect(60, y - 14, 6, 60, armed ? C_RED : C_AMBER); }
    txt(90, y, 26, armed ? C_RED : C_CREAM, "重置进度");
    if (armed) txt(300, y + 4, 22, C_RED, "再按一次 SW1 确认重置");
    txt(90, 350, 18, C_MUTED, set_sel == 2 ? "清除关卡、掌握记录和最高分，保留速度和声音"
                                           : "自己敲和听码都用这个速度，慢速适合刚开始学");
    draw_status(90, 390);
    if (set_sel == 2) {
        hint_t h[3] = {HINT(arr_u, "选择"), {0, 0, "SW1 重置"}, {0, 0, "SW2 菜单"}};
        draw_footer(h, 3);
    } else {
        hint_t h[3] = {HINT(arr_u, "选择"), HINT(arr_r, "修改"), {0, 0, "SW2 菜单"}};
        draw_footer(h, 3);
    }
}

static void draw_tutorial(void) {
    draw_header("第一封电报：SOS", "SW2 跳过");
    int mark = g_now < flash_until && flash_kind ? flash_node : 0;
    int box = tut_done ? 0 : node_of_letter(target);
    draw_tree(current_path(), mark, mark ? flash_kind : 0, box, LBL_FULL);
    draw_lamp();
    /* S O S with codes; done letters green, current amber */
    int x = 96;
    for (int i = 0; i < 3; i++) {
        int rgb = i < tut_pos ? C_GREEN : (i == tut_pos && !tut_done) ? C_AMBER : C_DIM;
        char s[2] = {SOS[i], 0}, code[5];
        txt(x, 312, 30, rgb, s);
        morse_code_of(SOS[i], code);
        x = draw_code(x + 30, 326, code, rgb) + 30;
    }
    draw_code(96, 372, key.code, C_CREAM);
    char want[5]; int wl = morse_code_of(target, want);
    if (status_msg && g_now < status_until) txt(320, 366, 22, status_rgb, status_msg);
    else if (!tut_done && key.len == wl) txt(300, 366, 18, C_AMBER, "好！停一下，或按下键结束这个字母");
    else txt(320, 366, 18, C_MUTED, "沿着框出的字母走：左是点，右是划");
    footer_keying("删除", 0);
}

void hachi_frame(int elapsed_ms) {
    if (elapsed_ms > 0) g_now += (uint32_t)elapsed_ms;
    text_work = 0; text_lines = 0;

    demo_tick();
    if (key.len || key.invalid || (scene == SC_FREE && key.out_len)) {
        char c = 0;
        int node = morse_node(key.code);
        int r = keyer_tick(&key, g_now, &c);
        if (r == K_LETTER || r == K_INVALID) on_letter(r, c, node);
    }
    if (next_at && g_now >= next_at) {
        next_at = 0;
        if (scene == SC_TUTORIAL && tut_done) tutorial_finish();
        else if (scene == SC_PRACTICE || scene == SC_LISTEN) new_question();
    }
    if (scene == SC_CHALLENGE && ch_running && g_now >= ch_end) ch_finish();

    hachi_rect(0, 0, 640, 480, C_BG);
    switch (scene) {
    case SC_TUTORIAL: draw_tutorial(); break;
    case SC_MENU: draw_menu(); break;
    case SC_FREE: draw_free(); break;
    case SC_PRACTICE: draw_practice(); break;
    case SC_LISTEN: draw_listen(); break;
    case SC_CHALLENGE: draw_challenge(); break;
    case SC_SETTINGS: draw_settings(); break;
    }
}
