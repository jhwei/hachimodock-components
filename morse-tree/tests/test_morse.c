#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "../src/morse.c"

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

int main(void) {
    test_tree(); test_levels(); test_mastery(); test_sanitize_save();
#ifdef KEYER_TESTS
    keyer_tests();
#endif
    if (fails) { printf("%d FAILED\n", fails); return 1; }
    printf("ALL PASS\n"); return 0;
}
