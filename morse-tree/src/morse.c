/* Pure Morse logic: tree lookup, unlock levels, mastery, keyer.
 * No hachi imports, so it also compiles natively for unit tests. */
#include <stdint.h>

#define MORSE_DEPTH 4
#define MORSE_NODES 32
#define MASTER_STREAK 3
#define MAX_LEVEL 5
#define ALL_LETTERS 0x3FFFFFFu

/* Heap-ordered tree: root = 1, dit child = 2i, dah child = 2i + 1. */
static const char TREE[MORSE_NODES] = {
    0, 0, 'E', 'T', 'I', 'A', 'N', 'M',
    'S', 'U', 'R', 'W', 'D', 'K', 'G', 'O',
    'H', 'V', 'F', 0, 'L', 0, 'P', 'J',
    'B', 'X', 'C', 'Y', 'Z', 'Q', 0, 0,
};

/* Cumulative unlock order; LEVEL_END[l] is the letter count up to level l. */
static const char LEVEL_ORDER[] = "ETIANMSURWDKGOHVFLPBJXCYZQ";
static const int LEVEL_END[MAX_LEVEL + 1] = {0, 2, 6, 14, 20, 26};

static int morse_node(const char *code) {
    int node = 1;
    for (int i = 0; code[i]; i++) {
        if (i >= MORSE_DEPTH) return 0;
        node = node * 2 + (code[i] == '-');
    }
    return node;
}

static char morse_letter(int node) {
    return (node > 0 && node < MORSE_NODES) ? TREE[node] : 0;
}

static int node_of_letter(char letter) {
    for (int n = 2; n < MORSE_NODES; n++) if (TREE[n] == letter) return n;
    return 0;
}

static int node_depth(int node) {
    int d = 0;
    while (node > 1) { node >>= 1; d++; }
    return d;
}

static int morse_code_of(char letter, char out[5]) {
    int node = node_of_letter(letter);
    int len = node ? node_depth(node) : 0;
    for (int i = len - 1; i >= 0; i--) { out[i] = (node & 1) ? '-' : '.'; node >>= 1; }
    out[len] = 0;
    return len;
}

static int clamp_level(int level) {
    return level < 1 ? 1 : level > MAX_LEVEL ? MAX_LEVEL : level;
}

static int level_letters(int level, char out[27]) {
    int n = LEVEL_END[clamp_level(level)];
    for (int i = 0; i < n; i++) out[i] = LEVEL_ORDER[i];
    out[n] = 0;
    return n;
}

static uint32_t letter_bit(char letter) {
    return (letter >= 'A' && letter <= 'Z') ? 1u << (letter - 'A') : 0;
}

static uint32_t level_mask(int level) {
    uint32_t mask = 0;
    for (int i = 0; i < LEVEL_END[clamp_level(level)]; i++) mask |= letter_bit(LEVEL_ORDER[i]);
    return mask;
}

typedef struct {
    int level;
    uint32_t mastered;
    uint8_t streak[26];
} progress_t;

static void progress_advance(progress_t *p) {
    while (p->level < MAX_LEVEL && (p->mastered & level_mask(p->level)) == level_mask(p->level))
        p->level++;
}

static void progress_sanitize(progress_t *p) {
    p->level = clamp_level(p->level);
    p->mastered &= ALL_LETTERS;
    progress_advance(p);
}

static void progress_answer(progress_t *p, char letter, int correct) {
    uint32_t bit = letter_bit(letter);
    if (!bit) return;
    int i = letter - 'A';
    if (!correct) { p->streak[i] = 0; return; }
    if (p->streak[i] < 255) p->streak[i]++;
    if (p->streak[i] >= MASTER_STREAK) p->mastered |= bit;
    progress_advance(p);
}

/* ---- Keyer: dit/dah presses become letters after a pause. ---- */
#define LETTER_GAP_MS 800
#define WORD_GAP_MS 2000
#define KEYER_OUT_MAX 23
#define RATE_RING 8

enum { K_NONE, K_LETTER, K_INVALID, K_SPACE };

typedef struct {
    char code[MORSE_DEPTH + 1];
    int len;
    int invalid;
    uint32_t last_ms;
    char out[KEYER_OUT_MAX + 1];
    int out_len;
    int word_gap;
    int space_pending;
    uint32_t times[RATE_RING];
    int n_times;
} keyer_t;

static void keyer_reset(keyer_t *k, int word_gap) {
    uint8_t *b = (uint8_t *)k;
    for (unsigned i = 0; i < sizeof *k; i++) b[i] = 0;
    k->word_gap = word_gap;
}

static void keyer_clear_code(keyer_t *k) { k->len = 0; k->code[0] = 0; }

/* Pauses are timed from the end of the element's tone (now + tone_ms). */
static void keyer_press_len(keyer_t *k, int dah, uint32_t now, uint32_t tone_ms) {
    k->last_ms = now + tone_ms;
    if (k->invalid) return;
    if (k->len >= MORSE_DEPTH) { keyer_clear_code(k); k->invalid = 1; return; }
    k->code[k->len++] = dah ? '-' : '.';
    k->code[k->len] = 0;
}

/* Zero-length press; used by the native unit tests. */
__attribute__((unused)) static void keyer_press(keyer_t *k, int dah, uint32_t now) { keyer_press_len(k, dah, now, 0); }

/* Silence since the last element ended; 0 while it is still sounding. */
static uint32_t keyer_quiet(const keyer_t *k, uint32_t now) {
    int32_t d = (int32_t)(now - k->last_ms);
    return d > 0 ? (uint32_t)d : 0;
}

static void keyer_append(keyer_t *k, char c) {
    if (k->out_len >= KEYER_OUT_MAX) {
        for (int i = 1; i < k->out_len; i++) k->out[i - 1] = k->out[i];
        k->out_len--;
    }
    k->out[k->out_len++] = c;
    k->out[k->out_len] = 0;
}

static int keyer_commit(keyer_t *k, char *letter) {
    if (k->invalid) { k->invalid = 0; return K_INVALID; }
    if (!k->len) return K_NONE;
    char c = morse_letter(morse_node(k->code));
    keyer_clear_code(k);
    if (!c) return K_INVALID;
    keyer_append(k, c);
    k->space_pending = 1;
    if (k->n_times == RATE_RING) {
        for (int i = 1; i < RATE_RING; i++) k->times[i - 1] = k->times[i];
        k->n_times--;
    }
    k->times[k->n_times++] = k->last_ms;
    *letter = c;
    return K_LETTER;
}

static int keyer_tick(keyer_t *k, uint32_t now, char *letter) {
    if (k->invalid) return keyer_commit(k, letter);
    uint32_t quiet = keyer_quiet(k, now);
    if (k->len) return (quiet >= LETTER_GAP_MS) ? keyer_commit(k, letter) : K_NONE;
    if (k->word_gap && k->space_pending && quiet >= WORD_GAP_MS) {
        k->space_pending = 0;
        keyer_append(k, ' ');
        return K_SPACE;
    }
    return K_NONE;
}

static void keyer_backspace(keyer_t *k) {
    if (k->len || k->invalid) { keyer_clear_code(k); k->invalid = 0; return; }
    k->space_pending = 0;
    if (k->out_len) k->out[--k->out_len] = 0;
}

/* Letters per minute x10 over the recent letters; 0 until 3 letters. */
static int keyer_rate10(const keyer_t *k) {
    if (k->n_times < 3) return 0;
    uint32_t span = k->times[k->n_times - 1] - k->times[0];
    if (!span) return 0;
    return (int)((uint64_t)(k->n_times - 1) * 600000u / span);
}

/* Down key with no letter in progress: end the word now (free mode). */
static int keyer_space(keyer_t *k) {
    if (!k->word_gap || !k->space_pending || k->len || k->invalid) return K_NONE;
    k->space_pending = 0;
    keyer_append(k, ' ');
    return K_SPACE;
}

/* Pause progress in 0..1000 toward the next automatic step; *kind is K_LETTER or K_SPACE. */
static int keyer_pause(const keyer_t *k, uint32_t now, int *kind) {
    uint32_t gap, t = keyer_quiet(k, now);
    if (k->len) { *kind = K_LETTER; gap = LETTER_GAP_MS; }
    else if (k->word_gap && k->space_pending) { *kind = K_SPACE; gap = WORD_GAP_MS; t = t > LETTER_GAP_MS ? t - LETTER_GAP_MS : 0; gap -= LETTER_GAP_MS; }
    else { *kind = K_NONE; return 0; }
    return t >= gap ? 1000 : (int)(t * 1000u / gap);
}
