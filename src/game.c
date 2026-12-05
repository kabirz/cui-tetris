/*
 * 游戏本体：棋盘与方块 → 存档 → 规则 → 按键与计时。
 * 只管数据，不碰绘制；界面要画什么，读这里的状态就行。
 */
#include "tetris.h"

#include <cui/cui_app.h>   /* cui_app_quit */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ 棋盘与方块 */

/* 七个方块各画成 4x4 的图（'#' 是格子），四种朝向由代码转出来。 */
static const char *const SHAPES[7] = {
    "....####........", /* I */
    ".....##..##.....", /* O */
    ".#..###.........", /* T */
    ".##.##..........", /* S */
    "##...##..........", /* Z */
    "#...###.........", /* J */
    "..#.###.........", /* L */
};

game g = { .hold = -1 };               /* 全局只有这一份状态，其它模块通过 tetris.h 里的 extern 访问 */

bool filled(int id, int rot, int x, int y) {
    for (int r = 0; r < rot; r++) { int nx = y, ny = 3 - x; x = nx; y = ny; }
    return SHAPES[id][y * 4 + x] == '#';
}

bool collides(int id, int rot, int x, int y) {
    for (int cy = 0; cy < 4; cy++)
        for (int cx = 0; cx < 4; cx++)
            if (filled(id, rot, cx, cy)) {
                int bx = x + cx, by = y + cy;
                if (bx < 0 || bx >= COLS || by >= ROWS) return true;
                if (by >= 0 && g.board[by][bx]) return true;
            }
    return false;
}

/* ------------------------------------------------------------------ 存档 */

void save_all(void) {
    FILE *f = fopen(SAVE_FILE, "w");
    if (!f) return;
    fprintf(f, "best %d\ntheme %d\n", g.best, g.theme);
    for (int i = 0; i < g.history_count; i++)
        fprintf(f, "%s %s %d %d %d %d\n", g.history[i].date, g.history[i].time,
                g.history[i].score, g.history[i].lines, g.history[i].level, g.history[i].seconds);
    fclose(f);
}

void load_all(void) {
    FILE *f = fopen(SAVE_FILE, "r");
    if (!f) return;
    char line[128], word[16], date[11], clock[6];   /* 字段宽度和 record 一样，读进来不会被截断 */
    int a, b, c, d;
    while (fgets(line, sizeof line, f)) {  /* 一行一条，按行解析才不会把字段读串 */
        if (sscanf(line, "%15s %d", word, &a) == 2 && !strcmp(word, "best")) { g.best = a; continue; }
        if (sscanf(line, "%15s %d", word, &a) == 2 && !strcmp(word, "theme")) { g.theme = a; continue; }
        if (g.history_count == HISTORY_MAX || sscanf(line, "%10s %5s %d %d %d %d", date, clock, &a, &b, &c, &d) != 6)
            continue;                       /* 认不出来的行跳过 */
        record *r = &g.history[g.history_count++];
        memcpy(r->date, date, sizeof r->date);
        memcpy(r->time, clock, sizeof r->time);
        r->score = a; r->lines = b; r->level = c; r->seconds = d;
    }
    fclose(f);
}

/* 一局结束：记一条历史，刷新最高分。 */
static void finish_game(void) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    record r = { .score = g.score, .lines = g.lines, .level = g.level, .seconds = (int)g.elapsed };
    strftime(r.date, sizeof r.date, "%Y-%m-%d", t);
    strftime(r.time, sizeof r.time, "%H:%M", t);

    if (g.history_count == HISTORY_MAX) {   /* 存满了就忘掉最旧的一局 */
        memmove(g.history, g.history + 1, sizeof *g.history * (HISTORY_MAX - 1));
        g.history_count--;
    }
    g.history[g.history_count++] = r;

    g.new_record = g.score > g.best;
    if (g.new_record) g.best = g.score;
    g.state = OVER;
    save_all();
}

/* ------------------------------------------------------------------ 游戏规则 */

static float fall_interval(void) {         /* 等级越高，下落越快 */
    float seconds = 0.8f - (g.level - 1) * 0.07f;
    return seconds < 0.1f ? 0.1f : seconds;
}

static void spawn(void) {                  /* 把队首的方块放到顶部，顶部被占就结束 */
    g.cur.id = g.queue[0];
    g.cur.rot = 0;
    g.cur.x = COLS / 2 - 2;
    g.cur.y = 0;
    memmove(g.queue, g.queue + 1, sizeof(int) * (QUEUE - 1));
    g.queue[QUEUE - 1] = rand() % 7;
    g.hold_used = false;
    if (collides(g.cur.id, g.cur.rot, g.cur.x, g.cur.y)) finish_game();
}

static void say(const char *msg) {             /* 状态栏提示，两秒后自己消失 */
    snprintf(g.toast, sizeof g.toast, "%s", msg);
    g.toast_timer = 2.0f;
}

static void swap_hold(void) {              /* 暂存：当前这块和暂存槽交换，每块只能换一次 */
    if (g.hold_used) { say("这一块已经暂存过了"); return; }
    int id = g.cur.id;
    if (g.hold < 0) {                      /* 槽是空的：当前这块存进去，队首补上 */
        spawn();
        if (g.state != PLAYING) return;    /* 补上来的那块没地方放，spawn 里已经判结束了 */
    } else {                               /* 槽里有：取回来，放回顶部 */
        g.cur.id = g.hold;
        g.cur.rot = 0;
        g.cur.x = COLS / 2 - 2;
        g.cur.y = 0;
        if (collides(g.cur.id, g.cur.rot, g.cur.x, g.cur.y)) {   /* 顶部被堆满：和普通出块一样算结束 */
            finish_game();
            return;
        }
    }
    g.hold = id;
    g.hold_used = true;
    say("已暂存");
}

static bool try_move(int dx, int dy) {
    if (collides(g.cur.id, g.cur.rot, g.cur.x + dx, g.cur.y + dy)) return false;
    g.cur.x += dx;
    g.cur.y += dy;
    return true;
}

static void rotate(int dir) {              /* dir = +1 顺时针，-1 逆时针 */
    static const int KICK[3] = { 0, -1, 1 };   /* 贴墙转不动时，左右各挪一格再试 */
    int rot = (g.cur.rot + dir + 4) % 4;
    for (int i = 0; i < 3; i++) {
        if (collides(g.cur.id, rot, g.cur.x + KICK[i], g.cur.y)) continue;
        g.cur.rot = rot;
        g.cur.x += KICK[i];
        return;
    }
}

static void settle(void) {                 /* 落定：写进棋盘，消行，再换下一个 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(g.cur.id, g.cur.rot, x, y) && g.cur.y + y >= 0)
                g.board[g.cur.y + y][g.cur.x + x] = (unsigned char)(g.cur.id + 1);

    static const int LINE_SCORE[5] = { 0, 100, 300, 500, 800 };
    int cleared = 0;
    for (int y = 0; y < ROWS; ) {
        bool full = true;
        for (int x = 0; x < COLS; x++) full = full && g.board[y][x] != 0;
        if (!full) { y++; continue; }
        for (int i = y; i > 0; i--) memcpy(g.board[i], g.board[i - 1], COLS);   /* 整体下移一行 */
        memset(g.board[0], 0, COLS);
        cleared++;
    }
    g.score += LINE_SCORE[cleared] * g.level;
    g.lines += cleared;
    g.level = g.lines / 10 + 1;
    spawn();
}

static void fall(void) { if (!try_move(0, 1)) settle(); }   /* 落一格，落不动就落定 */

static void hard_drop(void) {
    while (try_move(0, 1)) { /* 一直落到底 */ }
    settle();
}

void new_round(void) {                     /* 摆好一副新局 */
    memset(g.board, 0, sizeof g.board);
    g.score = 0;
    g.lines = 0;
    g.level = 1;
    g.elapsed = 0;
    g.fall_timer = 0;
    g.hold = -1;
    g.hold_used = false;
    g.toast[0] = '\0';
    g.toast_timer = 0;
    g.new_record = false;
    for (int i = 0; i < QUEUE; i++) g.queue[i] = rand() % 7;
}

static void start_game(void) {
    new_round();
    g.state = PLAYING;
    spawn();
}

/* ------------------------------------------------------------------ 按键与计时 */

/* 小写字母和方向键；带 Shift 的另算，比如 H 是历史记录，h 是左移。 */
static bool pressed(cui_ctx *ui, cui_key key) {
    return cui_key_pressed(ui, key) && !(cui_key_mods(ui) & CUI_MOD_SHIFT);
}

void set_theme(cui_ctx *ui, cui_theme_mode mode) {
    if (g.theme == (int)mode) return;
    g.theme = mode;
    cui_set_theme(ui, mode);
    apply_theme(ui);
    save_all();
}

void open_history(void) {
    g.show_history = true;
    g.confirm_clear = false;
    g.history_scroll = 0;
    if (g.state == PLAYING) g.state = PAUSED;
}

void handle_keys(cui_ctx *ui) {
    if (g.show_history) {                  /* 面板开着：只有 H 和 Esc 有用 */
        if (cui_shortcut(ui, CUI_MOD_SHIFT, CUI_KEY_H) || cui_key_pressed(ui, CUI_KEY_ESCAPE))
            g.show_history = false;
        return;
    }
    if (cui_shortcut(ui, CUI_MOD_SHIFT, CUI_KEY_H)) { open_history(); return; }
    if (cui_key_pressed(ui, CUI_KEY_Q)) { cui_app_quit(NULL); return; }

    if (g.state != PLAYING) {              /* 开始 / 暂停 / 结束：i 或回车继续 */
        if (pressed(ui, CUI_KEY_I) || cui_key_pressed(ui, CUI_KEY_ENTER)) {
            if (g.state == PAUSED) g.state = PLAYING;
            else start_game();
            return;
        }
        if (cui_key_pressed(ui, CUI_KEY_ESCAPE) && g.state == PAUSED) { g.state = PLAYING; return; }
        if (cui_key_pressed(ui, CUI_KEY_R)) {
            if (g.state == PAUSED) start_game();
            else if (g.state == START)    /* 开始界面：R 换主题 */
                set_theme(ui, g.theme == CUI_THEME_LIGHT ? CUI_THEME_DARK : CUI_THEME_LIGHT);
        }
        return;
    }

    if (cui_key_pressed(ui, CUI_KEY_ESCAPE)) { g.state = PAUSED; return; }
    if (pressed(ui, CUI_KEY_LEFT)  || pressed(ui, CUI_KEY_H)) try_move(-1, 0);
    if (pressed(ui, CUI_KEY_RIGHT) || pressed(ui, CUI_KEY_L)) try_move(+1, 0);
    if (pressed(ui, CUI_KEY_K) || pressed(ui, CUI_KEY_UP)) rotate(+1);
    if (pressed(ui, CUI_KEY_U)) rotate(-1);
    if (pressed(ui, CUI_KEY_J) || pressed(ui, CUI_KEY_DOWN)) { fall(); g.fall_timer = 0; }
    if (cui_key_pressed(ui, CUI_KEY_SPACE)) hard_drop();
    if (pressed(ui, CUI_KEY_X)) swap_hold();
}

void update(cui_ctx *ui) {                 /* 到点下落；让 CUI 在空闲时按时叫醒我们 */
    if (g.toast_timer > 0) g.toast_timer -= cui_delta_time(ui);   /* 提示不归游戏状态管，暂停时也在走 */
    if (g.state != PLAYING || g.show_history) {
        if (g.toast_timer > 0) cui_request_wakeup(ui, 0.1f);   /* 不在下落时，也要让提示按时消失 */
        return;
    }
    float dt = cui_delta_time(ui);
    g.elapsed += dt;
    g.fall_timer += dt;
    if (g.fall_timer >= fall_interval()) { g.fall_timer = 0; fall(); }
    cui_request_wakeup(ui, fall_interval() - g.fall_timer);
}
