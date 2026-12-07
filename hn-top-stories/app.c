/* Hacker News Top Stories: device-direct HTTPS via component-network-v1. */
#include "hachi.h"

#define N_ITEMS 30
#define PER_PAGE 5
#define PAGES (N_ITEMS / PER_PAGE)
#define MAX_PENDING 4
#define BUF_BYTES 12288
#define TITLE_B 256
#define URL_B 200
#define TEXT_B 720
#define TEXT_LIMIT 238000
#define LINE_B 132
#define AUTO_REFRESH_MS (10 * 60 * 1000)
#define MANUAL_GAP_MS 20000
#define LIST_RETRY_MS 30000
#define ITEM_RETRY_MS 10000
#define N_KIDS 5          /* top comments shown per story */
#define CSLOT 100         /* request slot base for comments */
#define C_LINES 14        /* comment body lines that fit under a 2-line title */

static const char ORIGIN[] = "https://hacker-news.firebaseio.com";

/* No libc in the guest: the compiler lowers struct copies to these. */
void *memcpy(void *d, const void *s, unsigned long n) {
    unsigned char *a = d; const unsigned char *b = s;
    /* Word copies when aligned: the device caps WASM instructions per frame. */
    if (!(((unsigned long)a | (unsigned long)b) & 3)) {
        unsigned *wa = (unsigned *)a; const unsigned *wb = (const unsigned *)b;
        for (; n >= 16; n -= 16) { wa[0] = wb[0]; wa[1] = wb[1]; wa[2] = wb[2]; wa[3] = wb[3]; wa += 4; wb += 4; }
        for (; n >= 4; n -= 4) *wa++ = *wb++;
        a = (unsigned char *)wa; b = (const unsigned char *)wb;
    }
    while (n--) *a++ = *b++;
    return d;
}
void *memset(void *d, int c, unsigned long n) {
    unsigned char *a = d;
    while (n--) *a++ = (unsigned char)c;
    return d;
}

/* Firmware 16px font advances for ASCII 32..126, in pixels at 16px. */
static const unsigned char ADV[95] = {5,4,6,11,9,13,12,3,5,5,7,10,4,7,4,7,10,7,9,10,10,10,10,9,10,10,4,4,10,10,10,8,13,11,11,11,12,10,9,12,12,4,8,11,9,14,12,13,10,13,10,10,10,11,11,16,11,10,10,6,6,6,7,7,4,9,10,9,10,9,6,10,9,4,4,8,4,14,9,9,10,10,6,8,6,9,8,13,8,8,8,6,4,6,9};

enum { IT_EMPTY, IT_WAIT, IT_OK, IT_FAIL };
typedef struct {
    unsigned id;
    unsigned char state, fetch, fails, lines;   /* lines/row: list-row title layout, set at parse */
    int score, comments;
    unsigned time;
    char title[TITLE_B], by[24], domain[56], url[URL_B], text[TEXT_B], kind[12];
    char row[2][LINE_B];
    int retry_at;
    unsigned kids[N_KIDS];   /* first comment ids, in HN's ranked order */
    unsigned char nkids, cut;   /* cut: text was longer than TEXT_B */
} item_t;

/* Top comments of the story open in the detail view. */
typedef struct {
    unsigned id, time;
    unsigned char state, fails;
    int retry_at;
    char by[24], text[TEXT_B];
    unsigned char nlines;          /* laid out once, when the comment arrives */
    char line[C_LINES][LINE_B];
} comment_t;
static comment_t comments[N_KIDS];
static unsigned comment_story;   /* story whose comments[] these are */
static int cpage;                /* detail page: 0 = story, 1..nkids = comment */

/* Stories live in fixed slots; ord[] maps list position to slot, so a refresh
 * reorders indices instead of copying ~1.3 KB structs. */
static item_t slots[N_ITEMS];
static unsigned char ord[N_ITEMS];
#define ITEM(i) (&slots[ord[i]])
static int count;            /* stories in the current list */
static int cursor, detail;
static int now_ms;           /* accumulated frame time */

/* network */
enum { NET_IDLE, NET_UNAVAILABLE };
static int net_mode = NET_IDLE;
static struct { int req, slot; unsigned id; } pending[MAX_PENDING];
static int list_pending, list_error, list_status, list_retry_at, list_loaded_at = -1;
static int next_auto, last_manual = -MANUAL_GAP_MS;
static int read_handle, read_bytes, read_off, read_slot, read_status, parse_ready;
static unsigned read_id;
static char buf[BUF_BYTES + 1];
static int calls;
static int64_t epoch_ms;     /* local wall clock, 0 when unsynchronised */

/* ---------- small string helpers ---------- */
static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static int seq(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }
static char *put(char *d, const char *s) { while (*s) *d++ = *s++; *d = 0; return d; }
static char *put_int(char *d, int v) {
    char t[12]; int n = 0; unsigned u = v < 0 ? -v : v;
    if (v < 0) *d++ = '-';
    do t[n++] = '0' + u % 10; while (u /= 10);
    while (n) *d++ = t[--n];
    *d = 0; return d;
}

/* ---------- UTF-8 output with transliteration to glyphs the device font has ---------- */
typedef struct { char *p, *end; int last_space; } out_t;
static void out_byte(out_t *o, char c) { if (o->p < o->end) *o->p++ = c; }
static void out_str(out_t *o, const char *s) { while (*s) out_byte(o, *s++); }
static int cjk(unsigned cp) {
    return (cp >= 0x3000 && cp <= 0x303f) || (cp >= 0x3400 && cp <= 0x9fff) ||
           (cp >= 0xff01 && cp <= 0xff5e);
}
static const char LATIN[] = /* U+00C0..U+00FF base letters, '?' when none */
    "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy";
static void out_cp(out_t *o, unsigned cp) {
    if (cp < 0x20 || cp == 0x7f) cp = ' ';
    if (cp == ' ') { if (o->last_space) return; o->last_space = 1; out_byte(o, ' '); return; }
    o->last_space = 0;
    if (cp < 0x80) { out_byte(o, (char)cp); return; }
    if (cp >= 0xc0 && cp <= 0xff) { out_byte(o, LATIN[cp - 0xc0]); if (cp == 0xdf) out_byte(o, 's'); return; }
    switch (cp) {
    case 0xa0: out_byte(o, ' '); return;
    case 0x2018: case 0x2019: case 0x201a: case 0x2032: case 0xb4: out_byte(o, '\''); return;
    case 0x201c: case 0x201d: case 0x201e: case 0x2033: out_byte(o, '"'); return;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: out_byte(o, '-'); return;
    case 0x2026: out_str(o, "..."); return;
    case 0xb7: case 0x2022: case 0x22c5: out_byte(o, '*'); return;
    case 0xd7: out_byte(o, 'x'); return;
    case 0xb0: out_str(o, " deg"); return;
    case 0x2192: out_str(o, "->"); return;
    case 0x2190: out_str(o, "<-"); return;
    case 0x20ac: out_str(o, "EUR"); return;
    case 0xa3: out_str(o, "GBP"); return;
    case 0x221a: out_str(o, "sqrt"); return;
    }
    if (cjk(cp)) {
        if (o->end - o->p < 3) { o->p = o->end; return; }
        *o->p++ = (char)(0xe0 | (cp >> 12));
        *o->p++ = (char)(0x80 | ((cp >> 6) & 63));
        *o->p++ = (char)(0x80 | (cp & 63));
        return;
    }
    out_byte(o, '?');
}

static int layout(int px, int w, int max, const char *s, char (*out)[LINE_B]);

/* ---------- minimal JSON reader ---------- */
typedef struct { const char *p, *end; } js_t;
static void ws(js_t *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t')) j->p++; }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static unsigned hex4(js_t *j) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) { int h = j->p < j->end ? hexv(*j->p) : -1; if (h < 0) return 0xfffd; v = v * 16 + h; j->p++; }
    return v;
}
/* First byte equal to a or b in [p, end), or end. Scans aligned 32-bit words:
 * the device meters WASM instructions per frame and HN JSON has long runs. */
static int has_byte(unsigned w) { return ((w - 0x01010101u) & ~w & 0x80808080u) != 0; }
#define ZERO_BYTES(w) (((w) - 0x01010101u) & ~(w) & 0x80808080u)
typedef unsigned u32u __attribute__((aligned(1)));   /* unaligned 32-bit access */
/* First c in [p, end), or end; 8 bytes per step. */
static const char *find1(const char *p, const char *end, char c) {
    while (p < end && ((unsigned long)p & 3)) { if (*p == c) return p; p++; }
    unsigned pat = 0x01010101u * (unsigned char)c;
    while (end - p >= 8) {
        unsigned a = *(const unsigned *)p ^ pat, b = *(const unsigned *)(p + 4) ^ pat;
        if (ZERO_BYTES(a) | ZERO_BYTES(b)) break;
        p += 8;
    }
    while (p < end && *p != c) p++;
    return p;
}
static const char *find2(const char *p, const char *end, char a, char b) {
    while (p < end && ((unsigned long)p & 3)) { if (*p == a || *p == b) return p; p++; }
    unsigned pa = 0x01010101u * (unsigned char)a, pb = 0x01010101u * (unsigned char)b;
    while (end - p >= 4) {
        unsigned w = *(const unsigned *)p;
        if (has_byte(w ^ pa) || has_byte(w ^ pb)) break;
        p += 4;
    }
    while (p < end && *p != a && *p != b) p++;
    return p;
}
/* Decode the string at j->p (opening quote). With o == 0 the string is skipped. */
static int jstring(js_t *j, out_t *o) {
    if (j->p >= j->end || *j->p != '"') return 0;
    j->p++;
    while (j->p < j->end) {
        unsigned char c = (unsigned char)*j->p++;
        if (c == '"') return 1;
        if (o && o->p >= o->end) o = 0;   /* field full: skip the rest cheaply */
        if (!o) {
            if (c == '\\') { if (j->p < j->end) j->p++; continue; }
            j->p = find2(j->p, j->end, '"', '\\');
            continue;
        }
        if (c >= ' ' && c < 0x7f && c != '\\' && o->end - o->p >= 5) {
            /* Copy 4 plain bytes per step while there is no quote, backslash,
             * control or non-ASCII byte. Spaces are copied as is here; html_clean
             * and layout collapse them later. */
            *o->p++ = (char)c;
            while (j->end - j->p >= 4 && o->end - o->p >= 4) {
                unsigned w = *(const u32u *)j->p;
                if (ZERO_BYTES(w ^ 0x22222222u) | ZERO_BYTES(w ^ 0x5c5c5c5cu) |
                    (w & 0x80808080u) | ZERO_BYTES(w & 0x60606060u)) break;
                *(u32u *)o->p = w;
                o->p += 4; j->p += 4;
            }
            o->last_space = o->p[-1] == ' ';
            continue;
        }
        if (c >= ' ' && c < 0x7f && c != '\\') {   /* plain ASCII: the common case */
            if (c != ' ') { o->last_space = 0; *o->p++ = (char)c; }
            else if (!o->last_space) { o->last_space = 1; *o->p++ = ' '; }
            continue;
        }
        unsigned cp;
        if (c == '\\') {
            if (j->p >= j->end) return 0;
            char e = *j->p++;
            switch (e) {
            case 'n': case 'r': case 't': case 'b': case 'f': cp = ' '; break;
            case 'u':
                cp = hex4(j);
                if (cp >= 0xd800 && cp < 0xdc00 && j->end - j->p >= 6 && j->p[0] == '\\' && j->p[1] == 'u') {
                    j->p += 2; unsigned lo = hex4(j);
                    cp = (lo >= 0xdc00 && lo < 0xe000) ? 0x10000 + ((cp - 0xd800) << 10) + (lo - 0xdc00) : 0xfffd;
                }
                break;
            default: cp = (unsigned char)e;
            }
        } else if (c < 0x80) cp = c;
        else {
            int extra = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
            cp = c & (0x3f >> extra);
            for (int i = 0; i < extra && j->p < j->end; i++) cp = (cp << 6) | (*j->p++ & 63);
        }
        out_cp(o, cp);
    }
    return 0;
}
static long long jnumber(js_t *j) {
    long long v = 0; int neg = 0;
    if (j->p < j->end && *j->p == '-') neg = 1, j->p++;
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') v = v * 10 + (*j->p++ - '0');
    while (j->p < j->end && (*j->p == '.' || *j->p == 'e' || *j->p == 'E' || *j->p == '+' || *j->p == '-' || (*j->p >= '0' && *j->p <= '9'))) j->p++;
    return neg ? -v : v;
}
static int jskip(js_t *j) {
    ws(j);
    if (j->p >= j->end) return 0;
    char c = *j->p;
    if (c == '"') return jstring(j, 0);
    if (c == '{' || c == '[') {
        int depth = 0;
        while (j->p < j->end) {
            c = *j->p;
            if (c == '"') { if (!jstring(j, 0)) return 0; continue; }
            j->p++;
            if (c == '{' || c == '[') depth++;
            else if ((c == '}' || c == ']') && --depth == 0) return 1;
        }
        return 0;
    }
    while (j->p < j->end && *j->p != ',' && *j->p != '}' && *j->p != ']') j->p++;
    return 1;
}

/* Strip HTML tags and decode the entities HN uses in "text". In place. */
static const char *const ENTITY[][2] = {{"&quot;", "\""}, {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
                                        {"&#x27;", "'"}, {"&#39;", "'"}, {"&#x2F;", "/"}, {"&nbsp;", " "}};
static void html_clean(char *s) {
    char *r = s, *w = s; int space = 1;   /* last byte written was a space, or nothing written yet */
    for (;;) {
        char c = *r;
        if (!c) break;
        if (c == '<') {
            int para = (r[1] == 'p' || r[1] == 'P') && (r[2] == '>' || r[2] == ' ');
            while (*r && *r != '>') r++;
            if (*r) r++;
            if (para && !space) { *w++ = ' '; *w++ = ' '; space = 1; }
            continue;
        }
        if (c == '&') {
            for (unsigned k = 0; k < sizeof ENTITY / sizeof ENTITY[0]; k++) {
                const char *e = ENTITY[k][0]; int n = 1;
                while (e[n] && r[n] == e[n]) n++;
                if (!e[n]) { c = ENTITY[k][1][0]; r += n - 1; break; }
            }
        }
        r++;
        if (c == ' ') { if (!space) *w++ = ' '; space = 1; }
        else { *w++ = c; space = 0; }
    }
    while (w > s && w[-1] == ' ') w--;
    *w = 0;
}

static void set_domain(item_t *it) {
    const char *u = it->url;
    const char *p = u;
    while (*p && !(p[0] == ':' && p[1] == '/' && p[2] == '/')) p++;
    p = *p ? p + 3 : u;
    if (p[0] == 'w' && p[1] == 'w' && p[2] == 'w' && p[3] == '.') p += 4;
    int n = 0;
    while (p[n] && p[n] != '/' && p[n] != ':' && p[n] != '?' && n < (int)sizeof it->domain - 1) { it->domain[n] = p[n]; n++; }
    it->domain[n] = 0;
}

/* story: require a title (a story) rather than a text body (a comment). */
static int parse_item(const char *s, int len, item_t *it, int story) {
    js_t j = {s, s + len};
    ws(&j);
    if (j.p >= j.end || *j.p != '{') return 0;   /* "null" for a missing item */
    j.p++;
    it->title[0] = it->by[0] = it->url[0] = it->text[0] = it->domain[0] = 0;
    put(it->kind, "story");
    it->score = it->comments = 0; it->time = 0; it->nkids = 0; it->cut = 0;
    int deleted = 0;
    for (;;) {
        ws(&j);
        if (j.p >= j.end) return 0;
        if (*j.p == '}') break;
        if (*j.p == ',') { j.p++; continue; }
        char key[16]; out_t ko = {key, key + sizeof key - 1, 0};
        if (!jstring(&j, &ko)) return 0;
        *ko.p = 0;
        ws(&j);
        if (j.p >= j.end || *j.p != ':') return 0;
        j.p++; ws(&j);
        char *dst = 0; int cap = 0;
        if (seq(key, "title")) dst = it->title, cap = TITLE_B;
        else if (seq(key, "by")) dst = it->by, cap = sizeof it->by;
        else if (seq(key, "url")) dst = it->url, cap = URL_B;
        else if (seq(key, "text")) dst = it->text, cap = TEXT_B;
        else if (seq(key, "type")) dst = it->kind, cap = sizeof it->kind;
        if (dst && j.p < j.end && *j.p == '"') {
            out_t o = {dst, dst + cap - 1, 0};
            if (!jstring(&j, &o)) return 0;
            *o.p = 0;
            if (dst == it->text && o.p >= o.end) it->cut = 1;   /* body did not fit */
        } else if (seq(key, "score")) it->score = (int)jnumber(&j);
        else if (seq(key, "descendants")) it->comments = (int)jnumber(&j);
        else if (seq(key, "time")) it->time = (unsigned)jnumber(&j);
        else if (seq(key, "deleted") || seq(key, "dead")) { deleted = j.p < j.end && *j.p == 't'; jskip(&j); }
        else if (seq(key, "kids") && j.p < j.end && *j.p == '[') {
            /* Keep the first few comment ids; the rest is often several KB, so
             * find the closing bracket a word at a time. */
            j.p++;
            while (it->nkids < N_KIDS) {
                ws(&j);
                if (j.p < j.end && *j.p == ',') { j.p++; continue; }
                if (j.p >= j.end || *j.p < '0' || *j.p > '9') break;
                it->kids[it->nkids++] = (unsigned)jnumber(&j);
            }
            j.p = find1(j.p, j.end, ']');
            if (j.p >= j.end) return 0;
            j.p++;
        }
        else if (!jskip(&j)) return 0;
    }
    return !deleted && (story ? it->title[0] : it->text[0]);
}
/* Second half of an item parse, run on the next frame to split the per-frame
 * instruction cost: clean the body and lay out the list-row title. */
/* Clean the HTML body; when it was cut short, end it with "..." on a character boundary. */
static void clean_body(item_t *it) {
    html_clean(it->text);
    if (!it->cut) return;
    char *e = it->text + slen(it->text);
    if (e > it->text + TEXT_B - 5) {
        e = it->text + TEXT_B - 5;
        while (e > it->text && (*e & 0xc0) == 0x80) e--;
    }
    while (e > it->text && e[-1] == ' ') e--;
    put(e, " ...");
}
static void finish_item(item_t *it) {
    clean_body(it);
    it->lines = (unsigned char)layout(19, 566, 2, it->title, it->row);
    set_domain(it);
}

static int parse_list(const char *s, int len, unsigned *ids) {
    js_t j = {s, s + len};
    ws(&j);
    if (j.p >= j.end || *j.p != '[') return -1;
    j.p++;
    int n = 0;
    for (;;) {
        ws(&j);
        if (j.p >= j.end) return -1;
        if (*j.p == ']') return n;
        if (*j.p == ',') { j.p++; continue; }
        if (*j.p < '0' || *j.p > '9') return -1;
        long long v = jnumber(&j);
        if (n < N_ITEMS && v > 0) ids[n++] = (unsigned)v;
    }
}

static void apply_list(const unsigned *ids, int n) {
    unsigned char next[N_ITEMS], used[N_ITEMS] = {0};
    int old = count;
    /* Keep loaded stories that are still listed in their slots. */
    for (int i = 0; i < n; i++) {
        next[i] = 0xff;
        for (int k = 0; k < old; k++) {
            item_t *it = ITEM(k);
            if (!used[ord[k]] && it->id == ids[i] && it->state == IT_OK) { next[i] = ord[k]; used[ord[k]] = 1; break; }
        }
    }
    int free_slot = 0;
    for (int i = 0; i < n; i++) {
        if (next[i] == 0xff) {
            while (used[free_slot]) free_slot++;
            next[i] = (unsigned char)free_slot; used[free_slot] = 1;
            slots[free_slot].state = IT_WAIT; slots[free_slot].title[0] = 0;
        }
        item_t *it = &slots[next[i]];
        it->id = ids[i]; it->fetch = 1; it->fails = 0; it->retry_at = 0;
    }
    for (int k = 0; k < N_ITEMS; k++) if (!used[k]) slots[k].state = IT_EMPTY, slots[k].fetch = 0, slots[k].id = 0;
    for (int i = 0; i < n; i++) ord[i] = next[i];
    count = n;
    if (cursor >= count) cursor = count ? count - 1 : 0;
}

/* ---------- network ---------- */
static int submit_path(const char *path) {
    char req[256];
    char *p = put(req, "{\"op\":\"http\",\"origin\":\"");
    p = put(p, ORIGIN); p = put(p, "\",\"path\":\""); p = put(p, path);
    p = put(p, "\",\"method\":\"GET\",\"headers\":{\"Accept\":\"application/json\"}}");
    calls++;
    return hachi_service_submit(req, (unsigned)(p - req));
}
static int pending_count(void) { int n = 0; for (int i = 0; i < MAX_PENDING; i++) n += pending[i].req != 0; return n; }
static void track(int req, int slot, unsigned id) {
    for (int i = 0; i < MAX_PENDING; i++) if (!pending[i].req) { pending[i].req = req; pending[i].slot = slot; pending[i].id = id; return; }
}
static int in_flight(int slot) {
    if (read_handle && read_slot == slot) return 1;   /* response still being read or parsed */
    for (int i = 0; i < MAX_PENDING; i++) if (pending[i].req && pending[i].slot == slot) return 1;
    return 0;
}
static int take(int req, unsigned *id) {
    for (int i = 0; i < MAX_PENDING; i++) if (pending[i].req == req) { pending[i].req = 0; *id = pending[i].id; return pending[i].slot; }
    return -2;
}
static void start_list(void) {
    if (list_pending || pending_count() >= MAX_PENDING || calls >= 7) return;
    int r = submit_path("/v0/topstories.json?orderBy=%22%24key%22&limitToFirst=30");
    if (r == -1 || r == -2) { net_mode = NET_UNAVAILABLE; list_retry_at = now_ms + LIST_RETRY_MS; return; }
    if (r <= 0) { list_retry_at = now_ms + 3000; return; }
    net_mode = NET_IDLE;
    track(r, -1, 0); list_pending = 1; list_error = 0;
}
static int submit_item(unsigned id, int slot) {
    char path[40]; char *p = put(path, "/v0/item/"); p = put_int(p, (int)id); put(p, ".json");
    int r = submit_path(path);
    if (r <= 0) { if (r == -1 || r == -2) net_mode = NET_UNAVAILABLE; return 0; }
    track(r, slot, id);
    return 1;
}
static void start_items(void) {
    while (pending_count() < MAX_PENDING && calls < 7) {
        int best = -1;
        /* Visible page first, then the rest in order. */
        int first = (cursor / PER_PAGE) * PER_PAGE;
        for (int pass = 0; pass < 2 && best < 0; pass++)
            for (int i = pass ? 0 : first; i < (pass ? count : (first + PER_PAGE < count ? first + PER_PAGE : count)); i++)
                if (ITEM(i)->fetch && !in_flight(ord[i]) && now_ms >= ITEM(i)->retry_at) { best = i; break; }
        if (best < 0) return;
        if (!submit_item(ITEM(best)->id, ord[best])) return;
    }
}
/* Point comments[] at the open story's first comments; keeps them when the
 * detail view closes so reopening the same story does not refetch. */
static void sync_comments(void) {
    const item_t *it = detail && count ? ITEM(cursor) : 0;
    if (!it || it->state != IT_OK || it->id == comment_story) return;
    comment_story = it->id;
    for (int k = 0; k < N_KIDS; k++) {
        comment_t *c = &comments[k];
        c->id = k < it->nkids ? it->kids[k] : 0;
        c->state = c->id ? IT_WAIT : IT_EMPTY;
        c->fails = 0; c->retry_at = 0;
    }
}
/* Comments are fetched only while the detail view is open, before stories. */
static void start_comments(void) {
    if (!detail) return;
    for (int k = 0; k < N_KIDS && pending_count() < MAX_PENDING && calls < 7; k++) {
        comment_t *c = &comments[k];
        if (c->state != IT_WAIT || in_flight(CSLOT + k) || now_ms < c->retry_at) continue;
        if (!submit_item(c->id, CSLOT + k)) return;
    }
}
static item_t scratch;              /* item being parsed, copied into its slot once finished */
static int post_slot = -1, post_stage;
static unsigned post_id;
static void finish(int slot, unsigned id, int status, const char *data, int len) {
    if (slot == -1) {
        list_pending = 0;
        unsigned ids[N_ITEMS];
        int n = status == 200 ? parse_list(data, len, ids) : -1;
        if (n > 0) { apply_list(ids, n); list_loaded_at = now_ms; list_error = 0; next_auto = now_ms + AUTO_REFRESH_MS; }
        else { list_error = 1; list_status = status; list_retry_at = now_ms + LIST_RETRY_MS; }
        return;
    }
    if (slot >= CSLOT && slot < CSLOT + N_KIDS) {
        comment_t *c = &comments[slot - CSLOT];
        if (!id || c->id != id) return;   /* detail moved to another story */
        if (status == 200 && parse_item(data, len, &scratch, 0)) { post_slot = slot; post_id = id; }
        else if (status == 200 || ++c->fails >= 3) c->state = IT_FAIL;   /* 200: deleted or empty */
        else c->retry_at = now_ms + ITEM_RETRY_MS;
        return;
    }
    if (slot < 0 || slot >= N_ITEMS) return;
    item_t *it = &slots[slot];
    if (!id || it->id != id) return;   /* slot was reused by a refresh */
    if (status == 200 && parse_item(data, len, &scratch, 1)) {
        post_slot = slot; post_id = id;   /* finished by pump_network next frame */
    } else if (++it->fails >= 3) {
        it->fetch = 0;
        if (it->state != IT_OK) it->state = IT_FAIL;
    } else it->retry_at = now_ms + ITEM_RETRY_MS;
}
static int num_field(const char *s, const char *key) {
    const char *p = s; int kl = slen(key);
    for (; *p; p++) {
        int k = 0; while (k < kl && p[k] == key[k]) k++;
        if (k == kl) { js_t j = {p + kl, p + slen(p)}; ws(&j); return (int)jnumber(&j); }
    }
    return 0;
}
static int has_text(const char *s, const char *t) {
    int tl = slen(t);
    for (; *s; s++) { int k = 0; while (k < tl && s[k] == t[k]) k++; if (k == tl) return 1; }
    return 0;
}
static void pump_network(void) {
    if (post_slot >= CSLOT) {
        comment_t *c = &comments[post_slot - CSLOT];
        /* Two frames: HTML cleanup, then line layout. */
        if (c->id == post_id && !post_stage) { clean_body(&scratch); post_stage = 1; return; }
        if (c->id == post_id) {
            memcpy(c->by, scratch.by, sizeof c->by);
            c->nlines = (unsigned char)layout(16, 592, C_LINES, scratch.text, c->line);
            c->time = scratch.time; c->state = IT_OK;
        }
        post_slot = -1; post_stage = 0;
        return;
    }
    if (post_slot >= 0) {
        item_t *it = &slots[post_slot];
        if (it->id == post_id) {
            finish_item(&scratch);
            scratch.id = it->id; scratch.state = IT_OK; scratch.fetch = 0; scratch.fails = 0; scratch.retry_at = 0;
            *it = scratch;
        }
        post_slot = -1;
        return;   /* this frame's budget went to the item; network continues next frame */
    }
    if (parse_ready) {
        parse_ready = 0;
        finish(read_slot, read_id, read_status, buf, read_off);
        hachi_service_release((unsigned)read_handle); calls++;
        read_handle = 0;
    } else if (read_handle) {
        while (read_off < read_bytes && calls < 7) {
            int want = read_bytes - read_off;
            if (want > 4096) want = 4096;
            if (read_off + want > BUF_BYTES) want = BUF_BYTES - read_off;
            if (want <= 0) break;
            int got = hachi_service_read((unsigned)read_handle, (unsigned)read_off, buf + read_off, (unsigned)want); calls++;
            if (got <= 0) { read_status = -7; read_bytes = read_off; break; }
            read_off += got;
        }
        if (read_off >= read_bytes || read_off >= BUF_BYTES) { buf[read_off] = 0; parse_ready = 1; }
    } else {
        char ev[512];
        int n = hachi_service_poll(ev, sizeof ev - 1); calls++;
        if (n > 0) {
            ev[n] = 0;
            if (has_text(ev, "\"overflow\"")) {
                for (int i = 0; i < MAX_PENDING; i++) pending[i].req = 0;
                list_pending = 0;
            } else if (has_text(ev, "\"type\":\"http\"")) {
                int handle = num_field(ev, "\"handle\":"), req = num_field(ev, "\"request\":");
                int status = num_field(ev, "\"status\":"), bytes = num_field(ev, "\"bytes\":");
                unsigned id = 0; int slot = take(req, &id);
                if (slot == -2 || bytes <= 0) {
                    if (slot != -2) finish(slot, id, status, "", 0);
                    if (handle > 0) { hachi_service_release((unsigned)handle); calls++; }
                } else {
                    read_handle = handle; read_bytes = bytes; read_off = 0; read_slot = slot; read_id = id; read_status = status;
                }
            } else {
                int handle = num_field(ev, "\"handle\":");
                if (handle > 0) { hachi_service_release((unsigned)handle); calls++; }
            }
        } else if (n == -1) net_mode = NET_UNAVAILABLE;
    }
    if (!list_pending && (count == 0 || list_error ? now_ms >= list_retry_at : now_ms >= next_auto)) start_list();
    sync_comments();
    start_comments();
    start_items();
}

/* ---------- text layout ---------- */
static int text_work, text_lines;
static int char_w(unsigned cp, int px) { /* width in 1/16 px */
    if (cp >= 32 && cp < 127) return ADV[cp - 32] * px;
    return 16 * px;
}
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
static void txt(int x, int y, int px, int rgb, const char *s, int n) {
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
static void txtz(int x, int y, int px, int rgb, const char *s) { txt(x, y, px, rgb, s, slen(s)); }
/* Break s into at most max lines of width w; returns the line count. Adds "..." when cut. */
static int layout(int px, int w, int max, const char *s, char (*out)[LINE_B]) {
    int lines = 0;
    const char *p = s;
    while (*p && lines < max) {
        while (*p == ' ') p++;
        const char *start = p, *brk = 0, *q = p;
        int width = 0, limit = w * 16;
        while (*q) {
            unsigned char a = (unsigned char)*q;
            if (a >= 32 && a < 127) {   /* printable ASCII: skip the decoder */
                int cw = ADV[a - 32] * px;
                if (width + cw > limit || q - start > 120) break;
                width += cw;
                if (a == ' ') brk = q;
                q++;
                continue;
            }
            const char *before = q;
            unsigned cp = next_cp(&q);
            int cw = char_w(cp, px);
            if (width + cw > limit || q - start > 120) { q = before; break; }
            width += cw;
            if (cp == ' ' || cp >= 0x3000) brk = cp == ' ' ? before : q;
        }
        const char *end = q;
        if (*q && brk && brk > start) end = brk;
        char *line = out[lines]; int n = (int)(end - start);
        memcpy(line, start, (unsigned long)n);
        while (n && line[n - 1] == ' ') n--;
        line[n] = 0;
        p = end;
        lines++;
        while (*p == ' ') p++;
        if (lines == max && *p) {
            int dots = char_w('.', px) * 3;
            line[n] = 0;
            /* Measure once, then subtract each dropped character (keeps this linear). */
            int lw = 0; for (const char *c = line; *c;) lw += char_w(next_cp(&c), px);
            while (n && (lw + 15) / 16 * 16 + dots > limit) {
                int k = n - 1;
                while (k && (line[k] & 0xc0) == 0x80) k--;
                const char *c = line + k;
                lw -= char_w(next_cp(&c), px);
                n = k; line[n] = 0;
            }
            while (n && line[n - 1] == ' ') n--;
            line[n] = 0;
            put(line + n, "..."); n += 3;
        }
    }
    return lines;
}
static int wrap(int x, int y, int px, int lh, int rgb, int w, int max, const char *s) {
    char out[16][LINE_B];
    if (max > 16) max = 16;
    int lines = layout(px, w, max, s, out);
    for (int i = 0; i < lines; i++) txtz(x, y + i * lh, px, rgb, out[i]);
    return lines;
}

static void ago(char *d, unsigned t) {
    if (!epoch_ms || !t) { *d = 0; return; }
    long long s = epoch_ms / 1000 - (long long)t;
    if (s < 60) { put(d, "刚刚"); return; }
    if (s < 3600) { d = put_int(d, (int)(s / 60)); put(d, " 分钟前"); return; }
    if (s < 86400) { d = put_int(d, (int)(s / 3600)); put(d, " 小时前"); return; }
    d = put_int(d, (int)(s / 86400)); put(d, " 天前");
}

/* ---------- drawing ---------- */
#define C_BG 0xf6f6ef
#define C_ORANGE 0xff6600
#define C_INK 0x1f1f1f
#define C_MUTED 0x7a7a70
#define C_SEL 0xffe6d2
#define C_LINE 0xe2e2d6
#define C_FOOT 0xe9e9df

static void header(const char *right) {
    hachi_rect(0, 0, 640, 56, C_ORANGE);
    hachi_rect(16, 12, 32, 32, 0xffffff);
    hachi_rect(18, 14, 28, 28, C_ORANGE);
    txtz(24, 15, 24, 0xffffff, "Y");
    txtz(60, 14, 26, 0xffffff, "Hacker News");
    txtz(640 - 20 - text_w(right, 18), 19, 18, 0xffffff, right);
}
static void footer(const char *hint) {
    hachi_rect(0, 440, 640, 40, C_FOOT);
    char st[64];
    if (net_mode == NET_UNAVAILABLE) put(st, "设备联网不可用");
    else if (list_pending && count) put(st, "正在刷新...");
    else if (list_error && count) put(st, "刷新失败，稍后重试");
    else {
        int ok = 0; for (int i = 0; i < count; i++) ok += ITEM(i)->state == IT_OK;
        if (count && ok < count) { char *p = put(st, "加载中 "); p = put_int(p, ok); p = put(p, "/"); put_int(p, count); }
        else if (list_loaded_at >= 0) {
            int m = (now_ms - list_loaded_at) / 60000;
            if (m < 1) put(st, "刚刚更新"); else { char *p = put_int(st, m); put(p, " 分钟前更新"); }
        } else st[0] = 0;
    }
    txtz(16, 452, 15, C_MUTED, hint);
    txtz(624 - text_w(st, 15), 452, 15, C_MUTED, st);
}
static void center_message(const char *a, const char *b) {
    txtz((640 - text_w(a, 24)) / 2, 190, 24, C_INK, a);
    if (b) txtz((640 - text_w(b, 16)) / 2, 236, 16, C_MUTED, b);
}

static void meta_line(char *d, const item_t *it, int with_domain) {
    char *p = d; *p = 0;
    if (!seq(it->kind, "job")) { p = put_int(p, it->score); p = put(p, " 分   "); }
    p = put_int(p, it->comments); p = put(p, " 评论");
    if (with_domain && it->domain[0]) { p = put(p, "   "); p = put(p, it->domain); }
    char a[24]; ago(a, it->time);
    if (a[0]) { p = put(p, "   "); put(p, a); }
}

static void draw_list(void) {
    char right[24]; char *p = put(right, "Top  "); p = put_int(p, cursor / PER_PAGE + 1); p = put(p, " / ");
    put_int(p, count ? (count + PER_PAGE - 1) / PER_PAGE : 1);
    header(right);
    if (!count) {
        if (net_mode == NET_UNAVAILABLE) center_message("设备联网不可用", "请连接 Wi-Fi，或用 USB 连接电脑客户端");
        /* -1: neither Wi-Fi nor a USB relay. Other transport errors: a Wi-Fi association always
         * takes the Wi-Fi route, so USB only helps once the device leaves Wi-Fi. */
        else if (list_error && list_status == -1) center_message("没有可用的网络", "请连接 Wi-Fi，或用 USB 连接电脑客户端");
        else if (list_error && list_status < 0) center_message("连不上 Hacker News", "使用 USB 联网时，请确认设备没有连接 Wi-Fi");
        else if (list_error) {
            char b[64]; char *q = put(b, "请求失败（"); q = put_int(q, list_status); put(q, "），30 秒后重试");
            center_message("暂时取不到 Hacker News", b);
        } else center_message("正在获取 Top Stories...", "首次加载需要几秒钟");
        footer("SW2 刷新");
        return;
    }
    int first = (cursor / PER_PAGE) * PER_PAGE;
    for (int r = 0; r < PER_PAGE; r++) {
        int i = first + r, y = 60 + r * 76;
        if (i >= count) break;
        const item_t *it = ITEM(i);
        if (i == cursor) { hachi_rect(0, y, 640, 76, C_SEL); hachi_rect(0, y, 5, 76, C_ORANGE); }
        if (r) hachi_rect(16, y, 608, 1, C_LINE);
        char rank[8]; put_int(rank, i + 1);
        int ty = it->state == IT_OK && it->lines == 1 ? 14 : 7;
        txtz(46 - text_w(rank, 18), ty + y + 1, 18, C_MUTED, rank);
        if (it->state == IT_OK) {
            int n = it->lines;
            for (int l = 0; l < n; l++) txtz(58, y + ty + l * 24, 19, C_INK, it->row[l]);
            char m[128]; meta_line(m, it, 1);
            txtz(58, y + (n == 1 ? 44 : 55), 13, C_MUTED, m);
        } else txtz(58, y + 9, 18, C_MUTED, it->state == IT_FAIL ? "这条没取到" : "加载中...");
    }
    footer("上下 选择   左右 翻页   SW1 详情   SW2 刷新");
}

/* One comment per page under a compact story title (the cached list rows). */
static void draw_comment(const item_t *it) {
    int y = 68;
    for (int l = 0; l < it->lines; l++) txtz(24, y + l * 24, 19, C_INK, it->row[l]);
    y += it->lines * 24 + 8;
    hachi_rect(24, y, 592, 1, C_LINE); y += 12;
    const comment_t *c = &comments[cpage - 1];
    char m[96]; char *p = put(m, "评论 "); p = put_int(p, cpage); p = put(p, " / "); p = put_int(p, it->nkids);
    if (c->state == IT_OK) {
        p = put(p, "   "); p = put(p, c->by[0] ? c->by : "?");
        char a[24]; ago(a, c->time);
        if (a[0]) { p = put(p, "   "); put(p, a); }
    }
    txtz(24, y, 16, C_ORANGE, m); y += 30;
    if (c->state == IT_OK) {
        int room = (430 - y) / 22;
        for (int l = 0; l < c->nlines && l < room; l++) txtz(24, y + l * 22, 16, C_INK, c->line[l]);
    } else txtz(24, y, 17, C_MUTED, c->state == IT_FAIL ? "这条评论没取到或已删除" : "加载中...");
}

/* Top comment under the story, so the comment pages are discoverable. */
static void draw_preview(const item_t *it, int y) {
    const comment_t *c = &comments[0];
    char m[96]; char *p = put(m, "热门评论 1 / "); p = put_int(p, it->nkids); p = put(p, "   左右翻看更多");
    if (c->state == IT_OK && c->by[0]) { p = put(p, "   "); put(p, c->by); }
    txtz(24, y, 15, C_ORANGE, m); y += 26;
    if (c->state != IT_OK) {
        txtz(24, y, 16, C_MUTED, c->state == IT_FAIL ? "这条评论没取到或已删除" : "加载中...");
        return;
    }
    int room = (430 - y) / 22;
    int cut = c->nlines > room;   /* last row becomes a pointer to the full comment */
    int shown = cut ? room - 1 : c->nlines;
    for (int l = 0; l < shown; l++) txtz(24, y + l * 22, 16, C_INK, c->line[l]);
    if (cut && room > 0) txtz(24, y + shown * 22, 15, C_MUTED, "... 按右看全文");
}

static void draw_detail(void) {
    const item_t *it = ITEM(cursor);
    char right[24]; char *p = put(right, "第 "); p = put_int(p, cursor + 1); p = put(p, " / "); p = put_int(p, count); put(p, " 条");
    header(right);
    if (it->state != IT_OK) {
        center_message(it->state == IT_FAIL ? "这条没取到" : "加载中...", 0);
        footer("SW1 返回   上下 换条");
        return;
    }
    /* Footer first, so the body cannot starve it of the text budget. */
    footer(it->nkids ? "SW1 返回   上下 换条   左右 评论" : "SW1 返回   上下 换条   SW2 刷新");
    if (cpage > it->nkids) cpage = it->nkids;
    if (cpage) { draw_comment(it); return; }
    int y = 72;
    int lines = wrap(24, y, 26, 34, C_INK, 592, 4, it->title);
    y += lines * 34 + 10;
    char m[160];
    if (it->domain[0]) { txtz(24, y, 17, C_ORANGE, it->domain); y += 28; }
    p = put(m, "by "); p = put(p, it->by[0] ? it->by : "?"); p = put(p, "    ");
    meta_line(p, it, 0);
    txtz(24, y, 17, C_MUTED, m); y += 30;
    hachi_rect(24, y, 592, 1, C_LINE); y += 12;
    int reserve = it->nkids ? 4 : 0;   /* comment preview: heading plus at least 3 lines */
    int room = (430 - y) / 22 - reserve;
    if (it->text[0] && room > 0) {
        y += wrap(24, y, 16, 22, C_INK, 592, room, it->text) * 22 + 8;
    } else if (it->url[0]) {
        y += wrap(24, y, 14, 20, C_MUTED, 592, 1, it->url) * 20 + 10;
    }
    if (it->nkids) draw_preview(it, y);
}

/* ---------- entry points ---------- */
void hachi_init(void) {
    hachi_canvas640();
    list_retry_at = 0;
    next_auto = AUTO_REFRESH_MS;
}

void hachi_event(int type, int a, int b) {
    (void)b;
    if (type != HACHI_KEY_DOWN) return;
    int total = count ? count : 1;
    switch (a) {
    case HACHI_UP: cursor = (cursor + total - 1) % total; cpage = 0; break;
    case HACHI_DOWN: cursor = (cursor + 1) % total; cpage = 0; break;
    case HACHI_LEFT:
        if (!detail) { int pages = (total + PER_PAGE - 1) / PER_PAGE, pg = cursor / PER_PAGE, row = cursor % PER_PAGE;
            pg = (pg + pages - 1) % pages; cursor = pg * PER_PAGE + row; if (cursor >= total) cursor = total - 1; }
        else if (count) { int n = ITEM(cursor)->nkids + 1; cpage = (cpage + n - 1) % n; }   /* story, then comments */
        break;
    case HACHI_RIGHT:
        if (!detail) { int pages = (total + PER_PAGE - 1) / PER_PAGE, pg = cursor / PER_PAGE, row = cursor % PER_PAGE;
            pg = (pg + 1) % pages; cursor = pg * PER_PAGE + row; if (cursor >= total) cursor = total - 1; }
        else if (count) { int n = ITEM(cursor)->nkids + 1; cpage = (cpage + 1) % n; }
        break;
    case HACHI_A: if (count) { detail = !detail; cpage = 0; } break;
    case HACHI_B:
        if (now_ms - last_manual >= MANUAL_GAP_MS && !list_pending) {
            last_manual = now_ms; list_retry_at = now_ms; next_auto = now_ms; list_error = 0;
            if (net_mode == NET_UNAVAILABLE) net_mode = NET_IDLE;
        }
        break;
    }
}

void hachi_frame(int elapsed_ms) {
    if (elapsed_ms > 0 && elapsed_ms < 10000) now_ms += elapsed_ms;
    hachi_snapshot_t clock;
    epoch_ms = hachi_clock_read(HACHI_CLOCK_LOCAL, &clock) == HACHI_READY ? (int64_t)clock.time_ms : 0;
    calls = 0;
    pump_network();
    text_work = 0; text_lines = 0;
    hachi_rect(0, 0, 640, 480, C_BG);
    if (detail && count) draw_detail(); else draw_list();
}
