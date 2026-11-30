#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../src/morse.c"
#define KEYER_TESTS 1

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __func__, __LINE__, #c); fails++; } } while (0)

static void test_tree(void) {
    CHECK(morse_letter(morse_node(".-")) == 'A');
    CHECK(morse_letter(morse_node("-.--")) == 'Y');
    CHECK(morse_letter(morse_node("....")) == 'H');
    CHECK(morse_letter(morse_node("..--")) == 0);
    CHECK(morse_node(".....") == 0);
    CHECK(morse_node("") == 1);
    for (char c = 'A'; c <= 'Z'; c++) {
        char code[5]; int n = morse_code_of(c, code);
        CHECK(n >= 1 && n <= 4);
        CHECK(morse_letter(morse_node(code)) == c);
    }
}

static void test_levels(void) {
    char s[27];
    CHECK(level_letters(1, s) == 2 && strcmp(s, "ET") == 0);
    CHECK(level_letters(2, s) == 6);
    CHECK(level_letters(5, s) == 26);
}

static void test_mastery(void) {
    progress_t p; memset(&p, 0, sizeof p); p.level = 1;
    for (int i = 0; i < 3; i++) progress_answer(&p, 'E', 1);
    progress_answer(&p, 'T', 1); progress_answer(&p, 'T', 1); progress_answer(&p, 'T', 0);
    CHECK(!(p.mastered & (1u << ('T' - 'A'))));
    CHECK(p.level == 1);
    for (int i = 0; i < 3; i++) progress_answer(&p, 'T', 1);
    CHECK(p.mastered & (1u << ('E' - 'A')));
    CHECK(p.mastered & (1u << ('T' - 'A')));
    CHECK(p.level == 2);
    progress_answer(&p, 'E', 0);
    CHECK(p.mastered & (1u << ('E' - 'A')));
}

static void test_sanitize_save(void) {
    progress_t p; memset(&p, 0, sizeof p);
    p.level = 0; progress_sanitize(&p); CHECK(p.level == 1);
    p.level = 9; progress_sanitize(&p); CHECK(p.level == 5);
    p.mastered = 0xFFFFFFFFu; progress_sanitize(&p); CHECK(p.mastered == 0x3FFFFFFu);
}


static void key(keyer_t *k, const char *code, uint32_t t) {
    for (int i = 0; code[i]; i++) keyer_press(k, code[i] == '-', t);
}

static void test_letter_gap(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    key(&k, ".-", 0);
    CHECK(keyer_tick(&k, 799, &c) == K_NONE);
    CHECK(keyer_tick(&k, 800, &c) == K_LETTER && c == 'A');
    CHECK(k.out_len == 1 && k.out[0] == 'A' && k.len == 0);
}

static void test_overflow_resets(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    key(&k, ".....", 0);
    CHECK(keyer_tick(&k, 10, &c) == K_INVALID);
    CHECK(k.len == 0 && k.out_len == 0);
    CHECK(keyer_tick(&k, 2000, &c) == K_NONE);
}

static void test_empty_commit_and_delete(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    CHECK(keyer_commit(&k, &c) == K_NONE);
    keyer_backspace(&k);
    CHECK(k.out_len == 0 && k.len == 0);
    key(&k, "-", 0);
    CHECK(keyer_commit(&k, &c) == K_LETTER && c == 'T');
    key(&k, "..", 10);
    keyer_backspace(&k);
    CHECK(k.len == 0 && k.out_len == 1);
    keyer_backspace(&k);
    CHECK(k.out_len == 0);
}

static void test_word_gap(void) {
    keyer_t k; keyer_reset(&k, 1); char c = 0;
    key(&k, ".", 0);
    CHECK(keyer_tick(&k, 800, &c) == K_LETTER);
    CHECK(keyer_tick(&k, 1999, &c) == K_NONE);
    CHECK(keyer_tick(&k, 2000, &c) == K_SPACE);
    CHECK(keyer_tick(&k, 6000, &c) == K_NONE);
    CHECK(k.out_len == 2 && k.out[1] == ' ');
    keyer_t q; keyer_reset(&q, 0);
    key(&q, ".", 0); keyer_tick(&q, 800, &c);
    CHECK(keyer_tick(&q, 5000, &c) == K_NONE);
}

static void test_output_scrolls(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    for (int i = 0; i < 40; i++) { key(&k, i == 39 ? "-.--" : ".", i * 1000); keyer_commit(&k, &c); }
    CHECK(k.out_len <= KEYER_OUT_MAX);
    CHECK(k.out[k.out_len - 1] == 'Y');
    CHECK(k.out[k.out_len] == 0);
}

static void test_rate(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    CHECK(keyer_rate10(&k) == 0);
    for (int i = 0; i < 5; i++) { key(&k, ".", i * 3000); keyer_commit(&k, &c); }
    /* 4 intervals of 3 s = 20 letters per minute */
    CHECK(keyer_rate10(&k) == 200);
}


static void test_backspace_after_space(void) {
    keyer_t k; keyer_reset(&k, 1); char c = 0;
    key(&k, ".", 0); keyer_tick(&k, 800, &c);
    key(&k, "-", 900); keyer_tick(&k, 1700, &c);
    CHECK(keyer_tick(&k, 3000, &c) == K_SPACE);
    keyer_backspace(&k); keyer_tick(&k, 3100, &c);
    keyer_backspace(&k); keyer_tick(&k, 3200, &c);
    CHECK(k.out_len == 1 && k.out[0] == 'E');
    keyer_backspace(&k); keyer_tick(&k, 9000, &c);
    CHECK(k.out_len == 0);
}


static void test_space_key(void) {
    keyer_t k; keyer_reset(&k, 1); char c = 0;
    CHECK(keyer_space(&k) == K_NONE);
    key(&k, ".-", 0); keyer_commit(&k, &c);
    CHECK(keyer_space(&k) == K_SPACE);
    CHECK(k.out_len == 2 && k.out[1] == ' ');
    CHECK(keyer_space(&k) == K_NONE);
    CHECK(keyer_tick(&k, 9000, &c) == K_NONE && k.out_len == 2);
}


static void test_gap_after_tone(void) {
    keyer_t k; keyer_reset(&k, 0); char c = 0;
    keyer_press_len(&k, 1, 0, 480);
    CHECK(keyer_tick(&k, 600, &c) == K_NONE);
    CHECK(keyer_tick(&k, 1279, &c) == K_NONE);
    CHECK(keyer_tick(&k, 1280, &c) == K_LETTER && c == 'T');
    int kind; keyer_press_len(&k, 0, 2000, 160);
    CHECK(keyer_pause(&k, 2100, &kind) == 0 && kind == K_LETTER);
}

static void keyer_tests(void) {
    test_gap_after_tone();
    test_space_key();
    test_backspace_after_space();
    test_letter_gap(); test_overflow_resets(); test_empty_commit_and_delete();
    test_word_gap(); test_output_scrolls(); test_rate();
}

int main(void) {
    test_tree(); test_levels(); test_mastery(); test_sanitize_save();
#ifdef KEYER_TESTS
    keyer_tests();
#endif
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("ALL PASS\n"); return 0;
}
