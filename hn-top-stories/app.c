/* Hacker News Top Stories: device-direct HTTPS via component-network-v1. */
#define HACHI_NATIVE_CANVAS 1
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
#define AUTO_REFRESH_MS (10 * 60 * 1000)
#define MANUAL_GAP_MS 20000
#define LIST_RETRY_MS 30000
#define ITEM_RETRY_MS 10000

static const char ORIGIN[] = "https://hacker-news.firebaseio.com";

/* No libc in the guest: the compiler lowers struct copies to these. */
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

/* Firmware 16px font advances for ASCII 32..126, in pixels at 16px. */
static const unsigned char ADV[95] = {5,4,6,11,9,13,12,3,5,5,7,10,4,7,4,7,10,7,9,10,10,10,10,9,10,10,4,4,10,10,10,8,13,11,11,11,12,10,9,12,12,4,8,11,9,14,12,13,10,13,10,10,10,11,11,16,11,10,10,6,6,6,7,7,4,9,10,9,10,9,6,10,9,4,4,8,4,14,9,9,10,10,6,8,6,9,8,13,8,8,8,6,4,6,9};

enum { IT_EMPTY, IT_WAIT, IT_OK, IT_FAIL };
typedef struct {
    unsigned id;
    unsigned char state, fetch, fails;
    int score, comments;
    unsigned time;
    char title[TITLE_B], by[24], domain[56], url[URL_B], text[TEXT_B], kind[12];
    int retry_at;
} item_t;

static item_t items[N_ITEMS], spare[N_ITEMS];
static int count;            /* stories in the current list */
static int cursor, detail;
static int now_ms;           /* accumulated frame time */

/* network */
enum { NET_IDLE, NET_UNAVAILABLE };
static int net_mode = NET_IDLE;
static struct { int req, slot; } pending[MAX_PENDING];
static int list_pending, list_error, list_status, list_retry_at, list_loaded_at = -1;
static int next_auto, last_manual = -MANUAL_GAP_MS;
static int read_handle, read_bytes, read_off, read_slot, read_status, parse_ready;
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

/* ---------- minimal JSON reader ---------- */
typedef struct { const char *p, *end; } js_t;
static void ws(js_t *j) { while (j->p < j->end && (*j->p == ' ' || *j->p == '\n' || *j->p == '\r' || *j->p == '\t')) j->p++; }
static int hexv(char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static unsigned hex4(js_t *j) {
    unsigned v = 0;
    for (int i = 0; i < 4; i++) { int h = j->p < j->end ? hexv(*j->p) : -1; if (h < 0) return 0xfffd; v = v * 16 + h; j->p++; }
    return v;
}
/* Decode the string at j->p (opening quote). With o == 0 the string is skipped. */
static int jstring(js_t *j, out_t *o) {
    if (j->p >= j->end || *j->p != '"') return 0;
    j->p++;
    while (j->p < j->end) {
        unsigned char c = (unsigned char)*j->p++;
        if (c == '"') return 1;
        if (o && o->p >= o->end) o = 0;   /* field full: skip the rest cheaply */
        if (!o) { if (c == '\\' && j->p < j->end) j->p++; continue; }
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
static void html_clean(char *s) {
    char *r = s, *w = s; int space = 1;
    while (*r) {
        if (*r == '<') {
            int para = (r[1] == 'p' || r[1] == 'P') && (r[2] == '>' || r[2] == ' ');
            while (*r && *r != '>') r++;
            if (*r) r++;
            if (para && !space && w > s) { *w++ = ' '; *w++ = ' '; space = 1; }
            continue;
        }
        if (*r == '&') {
            const char *map[][2] = {{"&quot;", "\""}, {"&amp;", "&"}, {"&lt;", "<"}, {"&gt;", ">"},
                                    {"&#x27;", "'"}, {"&#39;", "'"}, {"&#x2F;", "/"}, {"&nbsp;", " "}};
            int hit = 0;
            for (unsigned k = 0; k < sizeof map / sizeof map[0] && !hit; k++) {
                const char *e = map[k][0]; int n = 0;
                while (e[n] && r[n] == e[n]) n++;
                if (!e[n]) { *w++ = map[k][1][0]; r += n; hit = 1; space = 0; }
            }
            if (hit) continue;
        }
        space = *r == ' ';
        if (space && w > s && w[-1] == ' ') { r++; continue; }
        *w++ = *r++;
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

static int parse_item(const char *s, int len, item_t *it) {
    js_t j = {s, s + len};
    ws(&j);
    if (j.p >= j.end || *j.p != '{') return 0;   /* "null" for a missing item */
    j.p++;
    it->title[0] = it->by[0] = it->url[0] = it->text[0] = it->domain[0] = 0;
    put(it->kind, "story");
    it->score = it->comments = 0; it->time = 0;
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
        } else if (seq(key, "score")) it->score = (int)jnumber(&j);
        else if (seq(key, "descendants")) it->comments = (int)jnumber(&j);
        else if (seq(key, "time")) it->time = (unsigned)jnumber(&j);
        else if (seq(key, "deleted") || seq(key, "dead")) { deleted = j.p < j.end && *j.p == 't'; jskip(&j); }
        else if (!jskip(&j)) return 0;
    }
    if (deleted || !it->title[0]) return 0;
    html_clean(it->text);
    set_domain(it);
    return 1;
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
    for (int i = 0; i < N_ITEMS; i++) spare[i] = items[i];
    int old = count;
    for (int i = 0; i < n; i++) {
        int found = -1;
        for (int k = 0; k < old; k++) if (spare[k].id == ids[i] && spare[k].state == IT_OK) { found = k; break; }
        if (found >= 0) items[i] = spare[found];
        else { items[i].state = IT_WAIT; items[i].title[0] = 0; }
        items[i].id = ids[i];
        items[i].fetch = 1; items[i].fails = 0; items[i].retry_at = 0;
    }
    for (int i = n; i < N_ITEMS; i++) items[i].state = IT_EMPTY, items[i].fetch = 0, items[i].id = 0;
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
static void track(int req, int slot) {
    for (int i = 0; i < MAX_PENDING; i++) if (!pending[i].req) { pending[i].req = req; pending[i].slot = slot; return; }
}
static int in_flight(int slot) { for (int i = 0; i < MAX_PENDING; i++) if (pending[i].req && pending[i].slot == slot) return 1; return 0; }
static int take(int req) {
    for (int i = 0; i < MAX_PENDING; i++) if (pending[i].req == req) { pending[i].req = 0; return pending[i].slot; }
    return -2;
}
static void start_list(void) {
    if (list_pending || pending_count() >= MAX_PENDING || calls >= 7) return;
    int r = submit_path("/v0/topstories.json?orderBy=%22%24key%22&limitToFirst=30");
    if (r == -1 || r == -2) { net_mode = NET_UNAVAILABLE; list_retry_at = now_ms + LIST_RETRY_MS; return; }
    if (r <= 0) { list_retry_at = now_ms + 3000; return; }
    net_mode = NET_IDLE;
    track(r, -1); list_pending = 1; list_error = 0;
}
static void start_items(void) {
    while (pending_count() < MAX_PENDING && calls < 7) {
        int best = -1;
        /* Visible page first, then the rest in order. */
        int first = (cursor / PER_PAGE) * PER_PAGE;
        for (int pass = 0; pass < 2 && best < 0; pass++)
            for (int i = pass ? 0 : first; i < (pass ? count : (first + PER_PAGE < count ? first + PER_PAGE : count)); i++)
                if (items[i].fetch && !in_flight(i) && now_ms >= items[i].retry_at) { best = i; break; }
        if (best < 0) return;
        char path[40]; char *p = put(path, "/v0/item/"); p = put_int(p, (int)items[best].id); put(p, ".json");
        int r = submit_path(path);
        if (r <= 0) { if (r == -1 || r == -2) net_mode = NET_UNAVAILABLE; return; }
        track(r, best);
    }
}
static void finish(int slot, int status, const char *data, int len) {
    if (slot == -1) {
        list_pending = 0;
        unsigned ids[N_ITEMS];
        int n = status == 200 ? parse_list(data, len, ids) : -1;
        if (n > 0) { apply_list(ids, n); list_loaded_at = now_ms; list_error = 0; next_auto = now_ms + AUTO_REFRESH_MS; }
        else { list_error = 1; list_status = status; list_retry_at = now_ms + LIST_RETRY_MS; }
        return;
    }
    if (slot < 0 || slot >= count) return;
    item_t *it = &items[slot];
    static item_t scratch;
    if (status == 200 && parse_item(data, len, &scratch)) {
        scratch.id = it->id; scratch.state = IT_OK; scratch.fetch = 0; scratch.fails = 0; scratch.retry_at = 0;
        *it = scratch;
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
    if (parse_ready) {
        parse_ready = 0;
        finish(read_slot, read_status, buf, read_off);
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
                int slot = take(req);
                if (slot == -2 || bytes <= 0) {
                    if (slot != -2) finish(slot, status, "", 0);
                    if (handle > 0) { hachi_service_release((unsigned)handle); calls++; }
                } else {
                    read_handle = handle; read_bytes = bytes; read_off = 0; read_slot = slot; read_status = status;
                }
            } else {
                int handle = num_field(ev, "\"handle\":");
                if (handle > 0) { hachi_service_release((unsigned)handle); calls++; }
            }
        } else if (n == -1) net_mode = NET_UNAVAILABLE;
    }
    if (!list_pending && (count == 0 || list_error ? now_ms >= list_retry_at : now_ms >= next_auto)) start_list();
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
static int n_lines_hint(const item_t *it) { return text_w(it->title, 19) > 566 ? 2 : 1; }
static void txt(int x, int y, int px, int rgb, const char *s, int n) {
    if (n <= 0) return;
    if (n > 127) n = 127;
    int chars = 0;
    for (int i = 0; i < n; i++) chars += (s[i] & 0xc0) != 0x80;
    int cost = chars * px * px;
    if (text_lines >= 40 || text_work + cost > TEXT_LIMIT) return;
    text_lines++; text_work += cost;
    hachi_text(x, y, px, rgb, s, (unsigned)n);
}
static void txtz(int x, int y, int px, int rgb, const char *s) { txt(x, y, px, rgb, s, slen(s)); }
/* Wrap s into at most max lines of width w; returns lines drawn. Adds "..." when cut. */
static int wrap(int x, int y, int px, int lh, int rgb, int w, int max, const char *s) {
    int lines = 0;
    const char *p = s;
    while (*p && lines < max) {
        while (*p == ' ') p++;
        const char *start = p, *brk = 0, *q = p;
        int width = 0, limit = w * 16;
        while (*q) {
            const char *before = q;
            unsigned cp = next_cp(&q);
            int cw = char_w(cp, px);
            if (width + cw > limit || q - start > 120) { q = before; break; }
            width += cw;
            if (cp == ' ' || cp >= 0x3000) brk = cp == ' ' ? before : q;
        }
        const char *end = q;
        if (*q && brk && brk > start) end = brk;
        char line[132]; int n = (int)(end - start);
        for (int i = 0; i < n; i++) line[i] = start[i];
        while (n && line[n - 1] == ' ') n--;
        line[n] = 0;
        p = end;
        lines++;
        while (*p == ' ') p++;
        if (lines == max && *p) {
            int dots = char_w('.', px) * 3;
            while (n) {
                line[n] = 0;
                if (text_w(line, px) * 16 + dots <= limit) break;
                n--;
                while (n && (line[n] & 0xc0) == 0x80) n--;
            }
            while (n && line[n - 1] == ' ') n--;
            line[n] = 0;
            put(line + n, "..."); n += 3;
        }
        txt(x, y + (lines - 1) * lh, px, rgb, line, n);
    }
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
        int ok = 0; for (int i = 0; i < count; i++) ok += items[i].state == IT_OK;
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
        if (net_mode == NET_UNAVAILABLE) center_message("设备联网不可用", "需要支持组件联网的 WiFi6 设备，并已连上网络");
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
        const item_t *it = &items[i];
        if (i == cursor) { hachi_rect(0, y, 640, 76, C_SEL); hachi_rect(0, y, 5, 76, C_ORANGE); }
        if (r) hachi_rect(16, y, 608, 1, C_LINE);
        char rank[8]; put_int(rank, i + 1);
        int ty = it->state == IT_OK && n_lines_hint(it) == 1 ? 14 : 7;
        txtz(46 - text_w(rank, 18), ty + y + 1, 18, C_MUTED, rank);
        if (it->state == IT_OK) {
            int n = wrap(58, y + ty, 19, 24, C_INK, 566, 2, it->title);
            char m[128]; meta_line(m, it, 1);
            txtz(58, y + (n == 1 ? 44 : 55), 13, C_MUTED, m);
        } else txtz(58, y + 9, 18, C_MUTED, it->state == IT_FAIL ? "这条没取到" : "加载中...");
    }
    footer("上下 选择   左右 翻页   SW1 详情   SW2 刷新");
}

static void draw_detail(void) {
    const item_t *it = &items[cursor];
    char right[24]; char *p = put(right, "第 "); p = put_int(p, cursor + 1); p = put(p, " / "); p = put_int(p, count); put(p, " 条");
    header(right);
    if (it->state != IT_OK) {
        center_message(it->state == IT_FAIL ? "这条没取到" : "加载中...", 0);
        footer("SW1 返回   上下 换条");
        return;
    }
    footer("SW1 返回   上下 换条   SW2 刷新");   /* first, so the body cannot starve it */
    int y = 72;
    int lines = wrap(24, y, 26, 34, C_INK, 592, 4, it->title);
    y += lines * 34 + 10;
    char m[160];
    if (it->domain[0]) { txtz(24, y, 17, C_ORANGE, it->domain); y += 28; }
    p = put(m, "by "); p = put(p, it->by[0] ? it->by : "?"); p = put(p, "    ");
    meta_line(p, it, 0);
    txtz(24, y, 17, C_MUTED, m); y += 30;
    hachi_rect(24, y, 592, 1, C_LINE); y += 12;
    int room = (430 - y) / 22;
    if (it->text[0] && room > 0) {
        wrap(24, y, 16, 22, C_INK, 592, room, it->text);
    } else if (it->url[0] && room > 0) {
        y += wrap(24, y, 14, 20, C_MUTED, 592, room < 4 ? room : 4, it->url) * 20 + 8;
    }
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
    case HACHI_UP: cursor = (cursor + total - 1) % total; break;
    case HACHI_DOWN: cursor = (cursor + 1) % total; break;
    case HACHI_LEFT:
        if (!detail) { int pages = (total + PER_PAGE - 1) / PER_PAGE, pg = cursor / PER_PAGE, row = cursor % PER_PAGE;
            pg = (pg + pages - 1) % pages; cursor = pg * PER_PAGE + row; if (cursor >= total) cursor = total - 1; }
        else cursor = (cursor + total - 1) % total;
        break;
    case HACHI_RIGHT:
        if (!detail) { int pages = (total + PER_PAGE - 1) / PER_PAGE, pg = cursor / PER_PAGE, row = cursor % PER_PAGE;
            pg = (pg + 1) % pages; cursor = pg * PER_PAGE + row; if (cursor >= total) cursor = total - 1; }
        else cursor = (cursor + 1) % total;
        break;
    case HACHI_A: if (count) detail = !detail; break;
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
