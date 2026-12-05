/*
 * 俄罗斯方块 —— 用 CUI 写的桌面版。
 * 从上往下读就是全部：棋盘与方块 → 存档 → 游戏规则 → 按键 → 绘制 → 界面 → 主循环。
 */
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ 棋盘与方块 */

enum { COLS = 10, ROWS = 20, CELL = 28, QUEUE = 5, HISTORY_MAX = 100 };
#define SAVE_FILE "tetris_save.txt"      /* 存在程序的当前目录里 */

/* 七个方块各画成 4x4 的图（'#' 是格子），四种朝向由代码转出来。 */
static const char *const SHAPES[7] = {
    "....####........", /* I */
    ".....##..##.....", /* O */
    ".#..###.........", /* T */
    ".##.##..........", /* S */
    "##...##.........", /* Z */
    "#...###.........", /* J */
    "..#.###.........", /* L */
};
static const unsigned COLORS[7] = {       /* 画的时候用 CUI_RGB 转成颜色 */
    0x22D3EE, 0xFBBF24, 0xA78BFA, 0x34D399, 0xFB7185, 0x60A5FA, 0xFB923C,
};

static unsigned char board[ROWS][COLS];   /* 0 是空，1..7 是方块编号 + 1 */
static struct { int id, rot, x, y; } cur;
static int queue[QUEUE];                  /* 接下来要出现的方块，queue[0] 紧跟当前这块 */
static int hold = -1;                     /* 暂存槽里的方块，-1 是空 */
static bool hold_used;                    /* 这一块已经换过暂存，不能再换 */
static enum { START, PLAYING, PAUSED, OVER } state;
static bool show_history, confirm_clear, z_armed, new_record;
static int score, lines, level, best, theme, history_view;
static float fall_timer, elapsed;         /* 距上次下落的秒数、本局已用秒数 */

/* 方块 id 转 rot 个 90° 之后，(x, y) 处有没有格子。 */
static bool filled(int id, int rot, int x, int y) {
    for (int r = 0; r < rot; r++) { int nx = y, ny = 3 - x; x = nx; y = ny; }
    return SHAPES[id][y * 4 + x] == '#';
}

/* 这样摆会不会出界，或者压到棋盘上已有的方块。 */
static bool collides(int id, int rot, int x, int y) {
    for (int cy = 0; cy < 4; cy++)
        for (int cx = 0; cx < 4; cx++)
            if (filled(id, rot, cx, cy)) {
                int bx = x + cx, by = y + cy;
                if (bx < 0 || bx >= COLS || by >= ROWS) return true;
                if (by >= 0 && board[by][bx]) return true;
            }
    return false;
}

/* ------------------------------------------------------------------ 存档 */

typedef struct { char date[11], time[6]; int score, lines, level, seconds; } record;
static record history[HISTORY_MAX];       /* 旧的在前，新的在后 */
static int history_count;

static void save_all(void) {
    FILE *f = fopen(SAVE_FILE, "w");
    if (!f) return;
    fprintf(f, "best %d\ntheme %d\n", best, theme);
    for (int i = 0; i < history_count; i++)
        fprintf(f, "%s %s %d %d %d %d\n", history[i].date, history[i].time,
                history[i].score, history[i].lines, history[i].level, history[i].seconds);
    fclose(f);
}

static void load_all(void) {
    FILE *f = fopen(SAVE_FILE, "r");
    if (!f) return;
    char word[16], date[16], clock[8];
    int a, b, c, d;
    while (fscanf(f, "%15s", word) == 1) {
        if (!strcmp(word, "best") && fscanf(f, "%d", &a) == 1) { best = a; continue; }
        if (!strcmp(word, "theme") && fscanf(f, "%d", &a) == 1) { theme = a; continue; }
        if (history_count == HISTORY_MAX || fscanf(f, "%15s %7s %d %d %d %d", date, clock, &a, &b, &c, &d) != 6)
            break;                        /* 认不出来的内容就不往下读了 */
        record *r = &history[history_count++];
        snprintf(r->date, sizeof r->date, "%s", date);
        snprintf(r->time, sizeof r->time, "%s", clock);
        r->score = a; r->lines = b; r->level = c; r->seconds = d;
    }
    fclose(f);
}

/* 一局结束：记一条历史，刷新最高分。 */
static void finish_game(void) {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    record r = { .score = score, .lines = lines, .level = level, .seconds = (int)elapsed };
    strftime(r.date, sizeof r.date, "%Y-%m-%d", t);
    strftime(r.time, sizeof r.time, "%H:%M", t);

    if (history_count == HISTORY_MAX) {   /* 存满了就忘掉最旧的一局 */
        memmove(history, history + 1, sizeof *history * (HISTORY_MAX - 1));
        history_count--;
    }
    history[history_count++] = r;

    new_record = score > best;
    if (new_record) best = score;
    state = OVER;
    save_all();
}

/* ------------------------------------------------------------------ 游戏规则 */

static float fall_interval(void) {         /* 等级越高，下落越快 */
    float seconds = 0.8f - (level - 1) * 0.07f;
    return seconds < 0.1f ? 0.1f : seconds;
}

static void spawn(void) {                  /* 把队首的方块放到顶部，顶部被占就结束 */
    cur.id = queue[0];
    cur.rot = 0;
    cur.x = COLS / 2 - 2;
    cur.y = 0;
    memmove(queue, queue + 1, sizeof(int) * (QUEUE - 1));
    queue[QUEUE - 1] = rand() % 7;
    hold_used = false;
    if (collides(cur.id, cur.rot, cur.x, cur.y)) finish_game();
}

static void swap_hold(void) {              /* 暂存：当前这块和暂存槽交换，每块只能换一次 */
    if (hold_used) return;
    int id = cur.id;
    if (hold < 0) spawn();                 /* 槽是空的：当前这块存进去，队首补上 */
    else {
        cur.id = hold;
        cur.rot = 0;
        cur.x = COLS / 2 - 2;
        cur.y = 0;
    }
    hold = id;
    hold_used = true;
}

static bool try_move(int dx, int dy) {
    if (collides(cur.id, cur.rot, cur.x + dx, cur.y + dy)) return false;
    cur.x += dx;
    cur.y += dy;
    return true;
}

static void rotate(int dir) {              /* dir = +1 顺时针，-1 逆时针 */
    static const int KICK[3] = { 0, -1, 1 };   /* 贴墙转不动时，左右各挪一格再试 */
    int rot = (cur.rot + dir + 4) % 4;
    for (int i = 0; i < 3; i++) {
        if (collides(cur.id, rot, cur.x + KICK[i], cur.y)) continue;
        cur.rot = rot;
        cur.x += KICK[i];
        return;
    }
}

static void settle(void) {                 /* 落定：写进棋盘，消行，再换下一个 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(cur.id, cur.rot, x, y) && cur.y + y >= 0)
                board[cur.y + y][cur.x + x] = (unsigned char)(cur.id + 1);

    static const int LINE_SCORE[5] = { 0, 100, 300, 500, 800 };
    int cleared = 0;
    for (int y = 0; y < ROWS; ) {
        bool full = true;
        for (int x = 0; x < COLS; x++) full = full && board[y][x] != 0;
        if (!full) { y++; continue; }
        for (int i = y; i > 0; i--) memcpy(board[i], board[i - 1], COLS);   /* 整体下移一行 */
        memset(board[0], 0, COLS);
        cleared++;
    }
    score += LINE_SCORE[cleared] * level;
    lines += cleared;
    level = lines / 10 + 1;
    spawn();
}

static void fall(void) { if (!try_move(0, 1)) settle(); }   /* 落一格，落不动就落定 */

static void hard_drop(void) {
    while (try_move(0, 1)) { /* 一直落到底 */ }
    settle();
}

static void new_round(void) {              /* 摆好一副新局 */
    memset(board, 0, sizeof board);
    score = 0;
    lines = 0;
    level = 1;
    elapsed = 0;
    fall_timer = 0;
    hold = -1;
    new_record = false;
    for (int i = 0; i < QUEUE; i++) queue[i] = rand() % 7;
}

static void start_game(void) {
    new_round();
    state = PLAYING;
    spawn();
}

/* ------------------------------------------------------------------ 按键 */

/* 小写字母和方向键；带 Shift 的另算，比如 H 是历史记录，h 是左移。 */
static bool pressed(cui_ctx *ui, cui_key key) {
    return cui_key_pressed(ui, key) && !(cui_key_mods(ui) & CUI_MOD_SHIFT);
}

static void set_theme(cui_ctx *ui, cui_theme_mode mode) {
    if (theme == (int)mode) return;
    theme = mode;
    cui_set_theme(ui, mode);
    save_all();
}

static void open_history(void) {
    show_history = true;
    confirm_clear = false;
    if (state == PLAYING) state = PAUSED;
}

static void handle_keys(cui_ctx *ui) {
    if (show_history) {                    /* 面板开着：只有 H 和 Esc 有用 */
        if (cui_shortcut(ui, CUI_MOD_SHIFT, CUI_KEY_H) || cui_key_pressed(ui, CUI_KEY_ESCAPE))
            show_history = false;
        return;
    }
    if (cui_shortcut(ui, CUI_MOD_SHIFT, CUI_KEY_H)) { open_history(); return; }
    if (cui_key_pressed(ui, CUI_KEY_Z)) {  /* 连按两次 Z 退出 */
        if (z_armed) { cui_app_quit(NULL); return; }
        z_armed = true;
        return;
    }
    z_armed = false;

    if (state != PLAYING) {                /* 开始 / 暂停 / 结束：i 或回车继续 */
        if (pressed(ui, CUI_KEY_I) || cui_key_pressed(ui, CUI_KEY_ENTER)) {
            if (state == PAUSED) state = PLAYING;
            else start_game();
            return;
        }
        if (cui_key_pressed(ui, CUI_KEY_ESCAPE) && state == PAUSED) { state = PLAYING; return; }
        if (cui_key_pressed(ui, CUI_KEY_R)) {
            if (state == PAUSED) start_game();
            else if (state == START)      /* 开始界面：R 换主题 */
                set_theme(ui, theme == CUI_THEME_LIGHT ? CUI_THEME_DARK : CUI_THEME_LIGHT);
        }
        return;
    }

    if (cui_key_pressed(ui, CUI_KEY_ESCAPE)) { state = PAUSED; return; }
    if (pressed(ui, CUI_KEY_LEFT)  || pressed(ui, CUI_KEY_H)) try_move(-1, 0);
    if (pressed(ui, CUI_KEY_RIGHT) || pressed(ui, CUI_KEY_L)) try_move(+1, 0);
    if (pressed(ui, CUI_KEY_K) || pressed(ui, CUI_KEY_UP)) rotate(+1);
    if (pressed(ui, CUI_KEY_U)) rotate(-1);
    if (pressed(ui, CUI_KEY_J) || pressed(ui, CUI_KEY_DOWN)) { fall(); fall_timer = 0; }
    if (cui_key_pressed(ui, CUI_KEY_SPACE)) hard_drop();
    if (pressed(ui, CUI_KEY_X)) swap_hold();
}

static void update(cui_ctx *ui) {          /* 到点下落；让 CUI 在空闲时按时叫醒我们 */
    if (state != PLAYING || show_history) return;
    float dt = cui_delta_time(ui);
    elapsed += dt;
    fall_timer += dt;
    if (fall_timer >= fall_interval()) { fall_timer = 0; fall(); }
    cui_request_wakeup(ui, fall_interval() - fall_timer);
}

/* ------------------------------------------------------------------ 绘制 */

/* 18650 → "18,650" */
static void format_number(char *out, int value) {
    char raw[16];
    snprintf(raw, sizeof raw, "%d", value);
    int len = (int)strlen(raw), n = 0;
    for (int i = 0; i < len; i++) {
        if (i && (len - i) % 3 == 0) out[n++] = ',';
        out[n++] = raw[i];
    }
    out[n] = '\0';
}

static void draw_cell(cui_ctx *ui, cui_rect r, int x, int y, float size, cui_color color, bool ghost) {
    float gap = size * 0.06f;
    cui_rect cell = { r.x + x * size + gap, r.y + y * size + gap, size - 2 * gap, size - 2 * gap };
    cui_corners radius = CUI_CORNERS(size * 0.2f);
    if (ghost)                            /* 落点预览只描边 */
        cui_draw_rect_border(ui, cell, radius, CUI_TRANSPARENT, cui_alpha(color, 0.6f), 1.5f);
    else                                  /* 实体方块带一点上亮下暗的渐变 */
        cui_draw_rect_gradient(ui, cell, radius, cui_mix(color, CUI_RGB(0xFFFFFF), 0.3f), color);
}

static void draw_piece(cui_ctx *ui, cui_rect r, int id, int rot, int px, int py, float size, bool ghost) {
    cui_color color = CUI_RGB(COLORS[id]);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(id, rot, x, y) && py + y >= 0)
                draw_cell(ui, r, px + x, py + y, size, color, ghost);
}

static void paint_board(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    float size = r.w / COLS;
    for (int i = 1; i < COLS; i++) {       /* 网格线 */
        float x = r.x + i * size;
        cui_draw_line(ui, (cui_vec2){ x, r.y }, (cui_vec2){ x, r.y + r.h }, 1, CUI_COLOR_BORDER_SUBTLE);
    }
    for (int i = 1; i < ROWS; i++) {
        float y = r.y + i * size;
        cui_draw_line(ui, (cui_vec2){ r.x, y }, (cui_vec2){ r.x + r.w, y }, 1, CUI_COLOR_BORDER_SUBTLE);
    }
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++)
            if (board[y][x]) draw_cell(ui, r, x, y, size, CUI_RGB(COLORS[board[y][x] - 1]), false);

    if (state == PLAYING || state == PAUSED) {
        int landing = cur.y;
        while (!collides(cur.id, cur.rot, cur.x, landing + 1)) landing++;
        draw_piece(ui, r, cur.id, cur.rot, cur.x, landing, size, true);
        draw_piece(ui, r, cur.id, cur.rot, cur.x, cur.y, size, false);
    }
    if (state == PAUSED || state == OVER)  /* 暂停或结束：盖一层薄纱，让字看得清 */
        cui_draw_rect(ui, r, CUI_CORNERS(cui_theme_get(ui)->radius_surface),
                      cui_alpha(cui_color_of(ui, CUI_COLOR_SURFACE), 0.78f));
}

typedef struct { int id; bool dim; } slot;   /* 暂存槽和“下一个”里的一格 */

static void paint_slot(cui_ctx *ui, cui_rect r, void *user) {
    slot *s = user;
    if (s->id < 0) return;
    int x0 = 4, x1 = -1, y0 = 4, y1 = -1;  /* 方块在 4x4 里的包围盒 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(s->id, 0, x, y)) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    float size = r.h / 4;                 /* 按高度定格子大小，再把包围盒挪到正中 */
    cui_rect centered = { r.x + (r.w - (x1 - x0 + 1) * size) / 2 - x0 * size,
                          r.y + (r.h - (y1 - y0 + 1) * size) / 2 - y0 * size, r.w, r.h };
    draw_piece(ui, centered, s->id, 0, 0, 0, size, false);
    if (s->dim)                           /* 暂存已经用过：压暗 */
        cui_draw_rect(ui, r, CUI_CORNERS(0), cui_alpha(cui_color_of(ui, CUI_COLOR_SURFACE), 0.6f));
}

static void paint_logo(cui_ctx *ui, cui_rect r, void *user) {   /* 四个圆点排成的 L 形 */
    (void)user;
    float d = r.w / 3;
    static const float DOTS[4][2] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 0, 1 } };
    for (int i = 0; i < 4; i++)
        cui_draw_circle(ui, (cui_vec2){ r.x + d * (DOTS[i][0] + 0.5f), r.y + d * (DOTS[i][1] + 0.5f) },
                        d * 0.38f, CUI_COLOR_ACCENT);
}

/* ------------------------------------------------------------------ 界面 */

static void key_hint(cui_ctx *ui, const char *keys, const char *what) {
    cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
        cui_row(ui, .width = CUI_PX(50)) { cui_kbd(ui, keys); }   /* 键帽占固定宽度，说明文字才对得齐 */
        cui_secondary(ui, what);
    }
}

static void stat(cui_ctx *ui, const char *label, int value) {
    cui_column(ui, .width = CUI_FILL, .gap = 2) {
        cui_muted(ui, label);
        cui_textf(ui, "%d", value);
    }
}

static void header(cui_ctx *ui) {
    char best_text[16];
    format_number(best_text, best);
    cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
        cui_canvas(ui, "logo", CUI_PX(30), CUI_PX(20), paint_logo, NULL, 0);
        cui_heading(ui, "俄罗斯方块", 3);
        cui_spacer(ui);
        cui_card(ui, .pad_x = 12, .pad_y = 6) {
            cui_row(ui, .gap = 6) { cui_muted(ui, "最高"); cui_text(ui, best_text, .font = CUI_FONT_MEDIUM, .tabular = true); }
        }
        if (cui_icon_button(ui, CUI_ICON_HISTORY, .tooltip = "历史记录 (H)", .selected = show_history)) open_history();
        if (cui_icon_button(ui, CUI_ICON_SUN, .tooltip = "浅色", .selected = theme == CUI_THEME_LIGHT)) set_theme(ui, CUI_THEME_LIGHT);
        if (cui_icon_button(ui, CUI_ICON_MOON, .tooltip = "深色", .selected = theme == CUI_THEME_DARK)) set_theme(ui, CUI_THEME_DARK);
    }
}

static void left_column(cui_ctx *ui) {
    char score_text[16], best_text[16];
    format_number(score_text, score);
    format_number(best_text, best);
    slot held = { hold, hold_used };

    cui_column(ui, .width = CUI_PX(196), .gap = 12) {
        cui_card(ui, .pad = 14, .gap = 8) {                    /* 暂存 */
            cui_row(ui, .align = CUI_ALIGN_CENTER) { cui_muted(ui, "暂存"); cui_spacer(ui); cui_kbd(ui, "x"); }
            cui_canvas(ui, "hold", CUI_FILL, CUI_PX(72), paint_slot, &held, sizeof held);
        }
        cui_card(ui, .pad = 14, .gap = 4) {                    /* 分数 */
            cui_muted(ui, "分数");
            cui_text(ui, score_text, .font = CUI_FONT_DISPLAY, .size = 30, .tabular = true);
            cui_row(ui, .gap = 6) { cui_muted(ui, "最高"); cui_text(ui, best_text, .size = 12, .color = CUI_COLOR_TEXT_SECONDARY, .tabular = true); }
            cui_separator(ui);
            cui_row(ui, .gap = 12) { stat(ui, "等级", level); stat(ui, "行数", lines); }
        }
        cui_card(ui, .pad = 14, .gap = 4) {                    /* 键位 */
            cui_muted(ui, "键位");
            key_hint(ui, "h l", "左右移动");
            key_hint(ui, "j", "软降");
            key_hint(ui, "k u", "顺/逆时针旋转");
            key_hint(ui, "x", "暂存方块");
            key_hint(ui, "空格", "硬降");
            key_hint(ui, "Esc", "暂停");
            key_hint(ui, "H", "历史记录");
            key_hint(ui, "ZZ", "退出");
            cui_muted(ui, "方向键同样可用");
        }
    }
}

static void board_area(cui_ctx *ui) {
    char score_text[16], summary[64];
    int seconds = (int)elapsed;
    format_number(score_text, score);
    snprintf(summary, sizeof summary, "%d 行 · %d 级 · 用时 %02d:%02d", lines, level, seconds / 60, seconds % 60);

    cui_box(ui, .dir = CUI_STACK, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
        /* 棋盘顶到卡片边框，不留白。cui_card 的 pad=0 会被当成“没写”而回退到 24，所以这里用 cui_box 自己画卡片 */
        cui_box(ui, .bg = CUI_COLOR_SURFACE, .border = 1, .radius = cui_theme_get(ui)->radius_surface) {
            cui_canvas(ui, "board", CUI_PX(COLS * CELL), CUI_PX(ROWS * CELL), paint_board, NULL, 0);
        }
        if (state == START) {
            cui_column(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                cui_canvas(ui, "logo", CUI_PX(36), CUI_PX(24), paint_logo, NULL, 0);
                cui_heading(ui, "准备开始", 2);
                cui_kbd(ui, "i");
                cui_secondary(ui, "按 i 或回车开始");
                cui_muted(ui, "H 查看历史记录 · R 切换主题");
            }
        } else if (state == PAUSED) {
            cui_column(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_heading(ui, "已暂停", 2);
                cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) {
                    cui_secondary(ui, "按"); cui_kbd(ui, "i"); cui_secondary(ui, "继续");
                }
                cui_muted(ui, "R 重新开始 · H 历史记录");
            }
        } else if (state == OVER) {
            cui_card(ui, .pad = 24, .gap = 8, .align = CUI_ALIGN_CENTER, .width = CUI_PX(264)) {
                cui_muted(ui, "游戏结束");
                cui_text(ui, score_text, .font = CUI_FONT_DISPLAY, .size = 40, .tabular = true);
                if (new_record) cui_badge(ui, "新纪录", .tone = CUI_TONE_ACCENT, .solid = true);
                cui_muted(ui, summary);
                cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) { cui_kbd(ui, "i"); cui_secondary(ui, "按 i 再来一局"); }
                cui_muted(ui, "H 查看历史记录");
            }
        }
    }
}

static void right_column(cui_ctx *ui) {
    char left[48];
    snprintf(left, sizeof left, "距下一级还差 %d 行", 10 - lines % 10);

    cui_column(ui, .width = CUI_PX(172), .gap = 12) {
        cui_card(ui, .pad = 14, .gap = 10, .align = CUI_ALIGN_CENTER) {   /* 下一个 */
            cui_muted(ui, "下一个");
            slot first = { queue[0], false };
            cui_box(ui, .bg = CUI_COLOR_SURFACE_MUTED, .radius = 10, .pad = 10) {
                cui_canvas(ui, "next", CUI_PX(72), CUI_PX(72), paint_slot, &first, sizeof first);
            }
            for (int i = 1; i < QUEUE; i++) {
                slot queued = { queue[i], false };
                cui_push_id_int(ui, i);
                cui_canvas(ui, "next", CUI_PX(44), CUI_PX(44), paint_slot, &queued, sizeof queued);
                cui_pop_id(ui);
            }
        }
        cui_card(ui, .pad = 14, .gap = 8) {                    /* 升级进度 */
            cui_muted(ui, "升级进度");
            cui_progress(ui, (lines % 10) / 10.0f);
            cui_muted(ui, left);
        }
    }
}

static void status_bar(cui_ctx *ui) {
    static const char *const STATUS[] = { "-- 开始 --", "-- 进行中 --", "-- 暂停 --", "-- 结束 --" };   /* 与 state 的顺序一致 */
    char clock[16];
    int seconds = (int)elapsed;
    snprintf(clock, sizeof clock, "%02d:%02d", seconds / 60, seconds % 60);
    cui_card(ui, .pad_x = 16, .pad_y = 8) {
        cui_row(ui, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, STATUS[state], .font = CUI_FONT_MONO, .size = 12,
                     .color = state == PLAYING ? CUI_COLOR_ACCENT : CUI_COLOR_TEXT_MUTED);
            cui_spacer(ui);
            cui_text(ui, clock, .font = CUI_FONT_MONO, .size = 12, .color = CUI_COLOR_TEXT_MUTED, .tabular = true);
        }
    }
}

static int by_score(const void *a, const void *b) {   /* 分数高的排前面 */
    return history[*(const int *)b].score - history[*(const int *)a].score;
}

static void history_panel(cui_ctx *ui) {
    static const char *const VIEWS[] = { "排行榜", "最近对局" };
    const cui_table_column columns[] = {          /* 列宽用 CUI_PX 只能在这里现算 */
        { "排名", CUI_PX(56), CUI_TEXT_LEFT, false },
        { "分数", CUI_FILL, CUI_TEXT_LEFT, false },
        { "消行", CUI_PX(64), CUI_TEXT_LEFT, false },
        { "等级", CUI_PX(64), CUI_TEXT_LEFT, false },
        { "用时", CUI_PX(72), CUI_TEXT_LEFT, false },
        { "日期", CUI_PX(150), CUI_TEXT_LEFT, false },
    };
    char text[32];
    cui_card(ui, .pad = 18, .gap = 12, .width = CUI_FILL) {
        cui_row(ui, .gap = 12, .align = CUI_ALIGN_CENTER) {
            cui_heading(ui, "历史记录", 3);
            cui_segmented(ui, "view", VIEWS, 2, &history_view);
            cui_spacer(ui);
            snprintf(text, sizeof text, "共 %d 局", history_count);
            cui_muted(ui, text);
            if (cui_button(ui, confirm_clear ? "再点一次确认" : "清空历史",
                           .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .color = CUI_COLOR_DANGER)) {
                if (confirm_clear) { history_count = 0; save_all(); }   /* 第二次点击才真清 */
                confirm_clear = !confirm_clear;
            }
        }
        if (!history_count) {
            cui_muted(ui, "还没有记录，先玩一局吧");
        } else {
            int order[HISTORY_MAX];
            for (int i = 0; i < history_count; i++) order[i] = history_view == 0 ? i : history_count - 1 - i;
            if (history_view == 0) qsort(order, history_count, sizeof *order, by_score);
            cui_table(ui, "history", columns, 6, .height = CUI_PX(400), .compact = true) {
                for (int i = 0; i < history_count; i++) {
                    const record *r = &history[order[i]];
                    char score_text[16], clock[16];
                    format_number(score_text, r->score);
                    snprintf(clock, sizeof clock, "%02d:%02d", r->seconds / 60, r->seconds % 60);
                    snprintf(text, sizeof text, "%s %s", r->date, r->time);
                    cui_table_row(ui, false);
                    cui_table_cell(ui);
                    if (i == 0 && history_view == 0) cui_badge(ui, "1", .tone = CUI_TONE_ACCENT, .solid = true);
                    else cui_textf(ui, "%d", i + 1);
                    cui_table_cell_text(ui, score_text);
                    cui_table_cell_textf(ui, "%d", r->lines);
                    cui_table_cell_textf(ui, "%d", r->level);
                    cui_table_cell_text(ui, clock);
                    cui_table_cell_text(ui, text);
                }
            }
        }
        cui_muted(ui, "最多保留最近 100 局；历史和设置同时保存在本地");
    }
}

static void build_ui(cui_ctx *ui) {
    cui_column(ui, .pad = 20, .gap = 14) {
        header(ui);
        if (show_history) {
            history_panel(ui);
        } else {
            cui_row(ui, .gap = 14, .align = CUI_ALIGN_START) {
                left_column(ui);
                board_area(ui);
                right_column(ui);
            }
        }
        status_bar(ui);
    }
}

static void frame(cui_ctx *ui) {
    handle_keys(ui);
    update(ui);
    build_ui(ui);
}

/* 界面是中文，CUI 自带的字体里没有汉字：从系统借一份微软雅黑来补字。 */
static void use_system_font(cui_ctx *ui) {
    const char *root = getenv("SystemRoot");
    if (!root) return;
    char path[512];
    snprintf(path, sizeof path, "%s/Fonts/msyh.ttc", root);
    cui_font cjk = cui_font_load_file(ui, path);
    if (cjk < 0) return;
    cui_font_add_fallback(ui, CUI_FONT_BODY, cjk);
    cui_font_add_fallback(ui, CUI_FONT_MEDIUM, cjk);
    cui_font_add_fallback(ui, CUI_FONT_DISPLAY, cjk);
}

int main(void) {
    cui_app *app = cui_app_create(&(cui_app_desc){
        .title = "俄罗斯方块",
        .width = 744, .height = 740,
        .fixed_size = true,
        .theme = CUI_THEME_LIGHT,
        .accent = CUI_ACCENT_VIOLET,
    });
    if (!app) return 1;

    use_system_font(cui_app_ui(app));
    srand((unsigned)time(NULL));
    load_all();
    new_round();
    cui_set_theme(cui_app_ui(app), (cui_theme_mode)theme);

    while (cui_app_frame(app)) frame(cui_app_ui(app));
    cui_app_destroy(app);
    return 0;
}
