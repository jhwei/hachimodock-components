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
