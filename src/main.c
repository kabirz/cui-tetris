/*
 * 俄罗斯方块 —— 用 CUI 写的桌面版。
 * 从上往下读就是全部：棋盘与方块 → 配色 → 存档 → 游戏规则 → 按键 → 绘制 → 界面 → 主循环。
 */
#include <cui/cui.h>
#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* ------------------------------------------------------------------ 棋盘与方块 */

enum { COLS = 10, ROWS = 20, CELL = 28, QUEUE = 5, HISTORY_MAX = 100,
       COL_W = 200, HEAD_H = 28, ROW_H = 30,   /* COL_W：左右两栏的宽度；HEAD_H / ROW_H：历史列表的表头与行高 */
       BOARD_RADIUS = 10 };                    /* 棋盘圆角不能比方块的内缩深，否则四角的方块会漏到卡片外面 */
#define SAVE_FILE "tetris_save.txt"      /* 存在程序的当前目录里 */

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

static unsigned char board[ROWS][COLS];   /* 0 是空，1..7 是方块编号 + 1 */
static struct { int id, rot, x, y; } cur;
static int queue[QUEUE];                  /* 接下来要出现的方块，queue[0] 紧跟当前这块 */
static int hold = -1;                     /* 暂存槽里的方块，-1 是空 */
static bool hold_used;                    /* 这一块已经换过暂存，不能再换 */
static enum { START, PLAYING, PAUSED, OVER } state;
static bool show_history, confirm_clear, z_armed, new_record;
static int score, lines, level, best, theme, history_view, history_scroll;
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

/* ------------------------------------------------------------------ 配色 */

/* 两套调色板：界面颜色和七个方块的颜色（顺序同 SHAPES）。用的时候再转成 cui_color。 */
typedef struct {
    unsigned bg, card, border, board, grid, fg, muted, accent, accent_soft, danger, piece[7];
} palette;

static const palette PALETTES[2] = {
    {   /* 亮色 */
        0xEEF1F6, 0xFFFFFF, 0xE3E7EF, 0xFAFBFD, 0xE9EDF4, 0x161923, 0x8A91A3, 0x5B5BD6, 0xF3F3FF, 0xD33C49,
        { 0x29B6D8, 0xF2B705, 0x8B5CF6, 0x2EBD6B, 0xEF4E5E, 0x3D7BF5, 0xF5822B },
    },
    {   /* 深色 */
        0x11141B, 0x1A1E29, 0x2A3040, 0x0C0F15, 0x1F2430, 0xF1F3F8, 0x7B8398, 0x8B8FF5, 0x232640, 0xF07178,
        { 0x3CD6F0, 0xFFC53D, 0xA78BFA, 0x4ADE80, 0xFB6272, 0x5E9BFF, 0xFF9A3D },
    },
};

static const palette *pal(void) { return &PALETTES[theme == CUI_THEME_DARK]; }
static cui_color rgb(unsigned hex) { return CUI_RGB(hex); }

/* 把调色板写进 CUI 的主题令牌，之后所有组件都跟着变色。 */
static void apply_theme(cui_ctx *ui) {
    const palette *p = pal();
    cui_theme *t = cui_theme_get(ui);
    t->colors[CUI_TOKEN_BACKGROUND] = rgb(p->bg);
    t->colors[CUI_TOKEN_SURFACE] = rgb(p->card);
    t->colors[CUI_TOKEN_SURFACE_RAISED] = rgb(p->card);
    t->colors[CUI_TOKEN_BORDER] = rgb(p->border);
    t->colors[CUI_TOKEN_BORDER_SUBTLE] = rgb(p->grid);
    t->colors[CUI_TOKEN_FOREGROUND] = rgb(p->fg);
    t->colors[CUI_TOKEN_TEXT_SECONDARY] = rgb(p->muted);
    t->colors[CUI_TOKEN_TEXT_MUTED] = rgb(p->muted);
    t->colors[CUI_TOKEN_ACCENT] = rgb(p->accent);
    t->colors[CUI_TOKEN_ACCENT_SUBTLE] = rgb(p->accent_soft);
    t->colors[CUI_TOKEN_ACCENT_FOREGROUND] = rgb(0xFFFFFF);
    t->colors[CUI_TOKEN_DANGER] = rgb(p->danger);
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
    char line[128], word[16], date[11], clock[6];   /* 字段宽度和 record 一样，读进来不会被截断 */
    int a, b, c, d;
    while (fgets(line, sizeof line, f)) {  /* 一行一条，按行解析才不会把字段读串 */
        if (sscanf(line, "%15s %d", word, &a) == 2 && !strcmp(word, "best")) { best = a; continue; }
        if (sscanf(line, "%15s %d", word, &a) == 2 && !strcmp(word, "theme")) { theme = a; continue; }
        if (history_count == HISTORY_MAX || sscanf(line, "%10s %5s %d %d %d %d", date, clock, &a, &b, &c, &d) != 6)
            continue;                       /* 认不出来的行跳过 */
        record *r = &history[history_count++];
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
    apply_theme(ui);
    save_all();
}

static void open_history(void) {
    show_history = true;
    confirm_clear = false;
    history_scroll = 0;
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

/* 一格方块：落点预览只描边，实体方块带阴影、上亮下暗的渐变和一条高光。 */
static void draw_cell(cui_ctx *ui, cui_rect r, int x, int y, float size, cui_color color, bool ghost) {
    float gap = size * 0.06f;
    cui_rect cell = { r.x + x * size + gap, r.y + y * size + gap, size - 2 * gap, size - 2 * gap };
    cui_corners radius = CUI_CORNERS(size * 0.25f);
    if (ghost) {
        cui_draw_rect_border(ui, cell, radius, cui_alpha(color, 0.11f), cui_alpha(color, 0.62f), 2);
        return;
    }
    cui_draw_rect(ui, (cui_rect){ cell.x, cell.y + 1.5f, cell.w, cell.h }, radius, cui_alpha(rgb(0x000000), 0.10f));
    cui_draw_rect_gradient(ui, cell, radius, cui_mix(color, rgb(0xFFFFFF), 0.24f), cui_mix(color, rgb(0x000000), 0.14f));
    float shine = cell.w * 0.72f;
    cui_draw_rect(ui, (cui_rect){ cell.x + (cell.w - shine) / 2, cell.y + cell.h * 0.16f, shine, 1.2f },
                  CUI_CORNERS(0.6f), cui_alpha(rgb(0xFFFFFF), 0.38f));
}

static void draw_piece(cui_ctx *ui, cui_rect r, int id, int rot, int px, int py, float size, bool ghost) {
    cui_color color = rgb(pal()->piece[id]);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(id, rot, x, y) && py + y >= 0)
                draw_cell(ui, r, px + x, py + y, size, color, ghost);
}

static void paint_board(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    const palette *p = pal();
    float size = r.w / COLS;
    cui_draw_rect(ui, r, CUI_CORNERS(BOARD_RADIUS), rgb(p->board));
    for (int i = 1; i < COLS; i++) {       /* 网格线，最外圈不画 */
        float x = r.x + i * size;
        cui_draw_line(ui, (cui_vec2){ x, r.y }, (cui_vec2){ x, r.y + r.h }, 1, rgb(p->grid));
    }
    for (int i = 1; i < ROWS; i++) {
        float y = r.y + i * size;
        cui_draw_line(ui, (cui_vec2){ r.x, y }, (cui_vec2){ r.x + r.w, y }, 1, rgb(p->grid));
    }
    for (int y = 0; y < ROWS; y++)
        for (int x = 0; x < COLS; x++)
            if (board[y][x]) draw_cell(ui, r, x, y, size, rgb(p->piece[board[y][x] - 1]), false);

    if (state == PLAYING || state == PAUSED) {
        int landing = cur.y;
        while (!collides(cur.id, cur.rot, cur.x, landing + 1)) landing++;
        draw_piece(ui, r, cur.id, cur.rot, cur.x, landing, size, true);
        draw_piece(ui, r, cur.id, cur.rot, cur.x, cur.y, size, false);
    }
    if (state == PAUSED)                   /* 暂停：盖一层薄纱，让字看得清 */
        cui_draw_rect(ui, r, CUI_CORNERS(BOARD_RADIUS), cui_alpha(rgb(p->board), 0.87f));
}

typedef struct { int id; bool dim; float cell; } slot;   /* 暂存槽和“下一个”里的一格 */

static void paint_slot(cui_ctx *ui, cui_rect r, void *user) {
    slot *s = user;
    const palette *p = pal();
    float size = s->cell;
    if (s->id < 0) {                       /* 空槽：画一个虚线占位方框 */
        cui_rect box = { r.x + (r.w - size) / 2, r.y + (r.h - size) / 2, size, size };
        static const float SEG[3][2] = { { 0.18f, 0.36f }, { 0.41f, 0.59f }, { 0.64f, 0.82f } };   /* 每条边三小段 */
        for (int i = 0; i < 3; i++) {
            float a = box.x + box.w * SEG[i][0], b = box.x + box.w * SEG[i][1];
            float c = box.y + box.h * SEG[i][0], d = box.y + box.h * SEG[i][1];
            cui_draw_line(ui, (cui_vec2){ a, box.y }, (cui_vec2){ b, box.y }, 1.5f, rgb(p->border));
            cui_draw_line(ui, (cui_vec2){ a, box.y + box.h }, (cui_vec2){ b, box.y + box.h }, 1.5f, rgb(p->border));
            cui_draw_line(ui, (cui_vec2){ box.x, c }, (cui_vec2){ box.x, d }, 1.5f, rgb(p->border));
            cui_draw_line(ui, (cui_vec2){ box.x + box.w, c }, (cui_vec2){ box.x + box.w, d }, 1.5f, rgb(p->border));
        }
        return;
    }
    int x0 = 4, x1 = -1, y0 = 4, y1 = -1;  /* 方块在 4x4 里的包围盒 */
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            if (filled(s->id, 0, x, y)) {
                if (x < x0) x0 = x;
                if (x > x1) x1 = x;
                if (y < y0) y0 = y;
                if (y > y1) y1 = y;
            }
    cui_rect centered = { r.x + (r.w - (x1 - x0 + 1) * size) / 2 - x0 * size,   /* 把包围盒挪到正中 */
                          r.y + (r.h - (y1 - y0 + 1) * size) / 2 - y0 * size, r.w, r.h };
    draw_piece(ui, centered, s->id, 0, 0, 0, size, false);
    if (s->dim)                           /* 暂存已经用过：压暗 */
        cui_draw_rect(ui, r, CUI_CORNERS(0), cui_alpha(rgb(p->card), 0.6f));
}

static void paint_logo(cui_ctx *ui, cui_rect r, void *user) {   /* T 形：上面一块，下面三块 */
    (void)user;
    float cell = r.w / 3 < r.h / 2 ? r.w / 3 : r.h / 2, gap = cell * 0.12f;
    float x0 = r.x + (r.w - 3 * cell) / 2, y0 = r.y + (r.h - 2 * cell) / 2;
    static const int CELLS[4][2] = { { 1, 0 }, { 0, 1 }, { 1, 1 }, { 2, 1 } };   /* {列, 行} */
    for (int i = 0; i < 4; i++)
        cui_draw_rect(ui, (cui_rect){ x0 + CELLS[i][0] * cell + gap / 2, y0 + CELLS[i][1] * cell + gap / 2,
                                      cell - gap, cell - gap },
                      CUI_CORNERS((cell - gap) * 0.32f), rgb(pal()->accent));
}

static void paint_progress(cui_ctx *ui, cui_rect r, void *user) {   /* 升级进度条 */
    int n = *(const int *)user;
    const palette *p = pal();
    cui_draw_rect(ui, r, CUI_CORNERS(r.h / 2), rgb(p->grid));
    cui_draw_rect(ui, (cui_rect){ r.x, r.y, r.w * (n % 10) / 10.0f, r.h }, CUI_CORNERS(r.h / 2), rgb(p->accent));
}

static void paint_theme_switch(cui_ctx *ui, cui_rect r, void *user) {   /* 太阳 / 月亮开关 */
    (void)user;
    const palette *p = pal();
    bool dark = theme == CUI_THEME_DARK;
    cui_draw_rect_border(ui, r, CUI_CORNERS(r.h / 2), rgb(p->card), rgb(p->border), 1);
    float knob = r.h - 8, kx = dark ? r.x + r.w - 4 - knob : r.x + 4;      /* 圆钮停在当前主题那一侧 */
    cui_draw_circle(ui, (cui_vec2){ kx + knob / 2, r.y + r.h / 2 }, knob / 2, rgb(p->fg));
    cui_rect sun = { r.x + 7, r.y + 7, r.w / 2 - 14, r.h - 14 }, moon = { r.x + r.w / 2 + 7, r.y + 7, r.w / 2 - 14, r.h - 14 };
    cui_draw_icon(ui, CUI_ICON_SUN, sun, 14, rgb(dark ? p->muted : p->card));
    cui_draw_icon(ui, CUI_ICON_MOON, moon, 14, rgb(dark ? p->card : p->muted));
}

static void paint_big_key(cui_ctx *ui, cui_rect r, void *user) {   /* 开始界面那个大号键帽 */
    const char *label = user;
    const palette *p = pal();
    cui_draw_rect_border(ui, r, CUI_CORNERS(8), rgb(p->card), rgb(p->border), 1);
    cui_draw_rect(ui, (cui_rect){ r.x + 4, r.y + r.h - 2, r.w - 8, 2 }, CUI_CORNERS(1), rgb(p->border));   /* 下沿粗一点 */
    cui_text_metrics m = cui_measure_text(ui, CUI_FONT_MEDIUM, 20, label, -1);
    cui_draw_text(ui, CUI_FONT_MEDIUM, 20, (cui_vec2){ r.x + (r.w - m.width) / 2, r.y + (r.h - 20) / 2 },
                  rgb(p->fg), label, -1);
}

static int by_score(const void *a, const void *b) {   /* 分数高的排前面 */
    return history[*(const int *)b].score - history[*(const int *)a].score;
}

/* 历史列表：自己画，才能给第一名铺底色、给分数加粗。 */
static void paint_history(cui_ctx *ui, cui_rect r, void *user) {
    (void)user;
    static const char *const HEADS[6] = { "排名", "分数", "消行", "等级", "用时", "日期与时间" };
    static const float COL_X[6] = { 0, 64, 200, 280, 360, 464 };   /* 六列的横坐标，相对列表左缘 */
    const palette *p = pal();
    cui_wheel_region(ui, cui_make_id(ui, "history-wheel"), r);
    for (int c = 0; c < 6; c++)
        cui_draw_text(ui, CUI_FONT_BODY, 12, (cui_vec2){ r.x + COL_X[c], r.y + 5 }, rgb(p->muted), HEADS[c], -1);

    int order[HISTORY_MAX];
    for (int i = 0; i < history_count; i++) order[i] = history_view == 0 ? i : history_count - 1 - i;
    if (history_view == 0) qsort(order, history_count, sizeof *order, by_score);

    int rows = (int)((r.h - HEAD_H) / ROW_H);   /* 一屏能放几行 */
    if (history_scroll > history_count - rows) history_scroll = history_count - rows;
    if (history_scroll < 0) history_scroll = 0;

    if (!history_count) {
        const char *empty = "还没有记录";
        cui_text_metrics m = cui_measure_text(ui, CUI_FONT_MEDIUM, 14, empty, -1);
        cui_draw_text(ui, CUI_FONT_MEDIUM, 14,
                      (cui_vec2){ r.x + (r.w - m.width) / 2, r.y + (r.h - HEAD_H) / 2 }, rgb(p->muted), empty, -1);
        return;
    }

    cui_push_clip(ui, (cui_rect){ r.x, r.y + HEAD_H, r.w, r.h - HEAD_H });
    for (int i = 0; i < rows && history_scroll + i < history_count; i++) {
        int index = history_scroll + i;
        const record *rec = &history[order[index]];
        bool top = history_view == 0 && index == 0;          /* 排行榜第一名 */
        float y = r.y + HEAD_H + i * ROW_H;
        if (top) cui_draw_rect(ui, (cui_rect){ r.x - 8, y, r.w + 16, ROW_H }, CUI_CORNERS(8), rgb(p->accent_soft));

        char rank[16], score_text[16], lines_text[8], level_text[8], clock[16], date[32];
        snprintf(rank, sizeof rank, "%d", index + 1);
        format_number(score_text, rec->score);
        snprintf(lines_text, sizeof lines_text, "%d", rec->lines);
        snprintf(level_text, sizeof level_text, "%d", rec->level);
        snprintf(clock, sizeof clock, "%02d:%02d", rec->seconds / 60, rec->seconds % 60);
        snprintf(date, sizeof date, "%s %s", rec->date, rec->time);

        float y13 = y + (ROW_H - 13) / 2, y15 = y + (ROW_H - 15) / 2, y12 = y + (ROW_H - 12.5f) / 2;
        cui_draw_text(ui, CUI_FONT_BODY, 13, (cui_vec2){ r.x + COL_X[0], y13 }, rgb(top ? p->accent : p->muted), rank, -1);
        cui_draw_text(ui, CUI_FONT_MEDIUM, 15, (cui_vec2){ r.x + COL_X[1], y15 }, rgb(p->fg), score_text, -1);
        cui_draw_text(ui, CUI_FONT_BODY, 13, (cui_vec2){ r.x + COL_X[2], y13 }, rgb(p->fg), lines_text, -1);
        cui_draw_text(ui, CUI_FONT_BODY, 13, (cui_vec2){ r.x + COL_X[3], y13 }, rgb(p->fg), level_text, -1);
        cui_draw_text(ui, CUI_FONT_BODY, 13, (cui_vec2){ r.x + COL_X[4], y13 }, rgb(p->fg), clock, -1);
        cui_draw_text(ui, CUI_FONT_BODY, 12.5f, (cui_vec2){ r.x + COL_X[5], y12 }, rgb(p->muted), date, -1);
    }
    cui_pop_clip(ui);
}

/* ------------------------------------------------------------------ 界面 */

static void key_hint(cui_ctx *ui, const char *keys, const char *what) {
    cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
        cui_row(ui, .width = CUI_PX(46)) { cui_kbd(ui, keys); }   /* 键帽占固定宽度，说明文字才对得齐 */
        cui_text(ui, what, .size = 12.5f);
    }
}

static void stat(cui_ctx *ui, const char *label, int value) {
    char text[16];
    snprintf(text, sizeof text, "%d", value);
    cui_column(ui, .width = CUI_FILL, .gap = 0) {
        cui_text(ui, label, .size = 12, .color = CUI_COLOR_TEXT_MUTED);
        cui_text(ui, text, .font = CUI_FONT_MEDIUM, .size = 22, .line_height = 1.2f);
    }
}

static void header(cui_ctx *ui) {
    const palette *p = pal();
    char best_text[16];
    format_number(best_text, best);
    cui_row(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
        cui_canvas(ui, "logo", CUI_PX(28), CUI_PX(20), paint_logo, NULL, 0);
        cui_text(ui, "俄罗斯方块", .font = CUI_FONT_MEDIUM, .size = 17);
        cui_spacer(ui);
        cui_row(ui, .pad_x = 10, .pad_y = 5, .gap = 6, .align = CUI_ALIGN_CENTER, .bg = rgb(p->card),
                    .border = 1, .border_color = rgb(p->border), .radius = 12) {
            cui_text(ui, "最高", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            cui_text(ui, best_text, .font = CUI_FONT_MEDIUM, .size = 12, .tabular = true);
        }
        if (cui_icon_button(ui, CUI_ICON_HISTORY, .tooltip = "历史记录 (H)", .selected = show_history)) open_history();
        cui_canvas_result sw = cui_canvas(ui, "theme", CUI_PX(56), CUI_PX(28), paint_theme_switch, NULL, 0);
        if (sw.hovered) cui_set_cursor(ui, CUI_CURSOR_HAND);
        if (sw.clicked) set_theme(ui, sw.mouse.x >= sw.rect.w / 2 ? CUI_THEME_DARK : CUI_THEME_LIGHT);   /* 点右半边是深色 */
    }
}

static void left_column(cui_ctx *ui) {
    char score_text[16], best_text[16];
    format_number(score_text, score);
    format_number(best_text, best);
    slot held = { hold, hold_used, 16 };

    cui_column(ui, .width = CUI_PX(COL_W), .gap = 12) {
        cui_card(ui, .pad = 14, .gap = 4, .height = CUI_PX(96)) {   /* 暂存 */
            cui_row(ui, .align = CUI_ALIGN_CENTER) {
                cui_text(ui, "暂存", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
                cui_spacer(ui);
                cui_kbd(ui, "x");
            }
            cui_row(ui, .justify = CUI_JUSTIFY_CENTER) {
                cui_canvas(ui, "hold", CUI_PX(72), CUI_PX(36), paint_slot, &held, sizeof held);
            }
        }
        cui_card(ui, .pad = 14, .gap = 2, .height = CUI_PX(176)) {  /* 分数 */
            cui_text(ui, "分数", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            cui_text(ui, score_text, .font = CUI_FONT_DISPLAY, .size = 32, .tabular = true, .line_height = 1.15f);
            cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
                cui_text(ui, "最高", .size = 13, .color = CUI_COLOR_TEXT_MUTED);
                cui_text(ui, best_text, .font = CUI_FONT_MEDIUM, .size = 14);
            }
            cui_separator(ui);
            cui_row(ui) { stat(ui, "等级", level); stat(ui, "行数", lines); }
        }
        cui_card(ui, .pad = 14, .gap = 2) {                          /* 键位 */
            cui_text(ui, "键位", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            key_hint(ui, "h l", "左右移动");
            key_hint(ui, "j", "软降");
            key_hint(ui, "k u", "顺 / 逆时针旋转");
            key_hint(ui, "x", "暂存方块");
            key_hint(ui, "空格", "硬降");
            key_hint(ui, "Esc", "暂停");
            key_hint(ui, "H", "历史记录");
            key_hint(ui, "ZZ", "退出");
        }
    }
}

static void board_area(cui_ctx *ui) {
    const palette *p = pal();
    char score_text[16], summary[64];
    int seconds = (int)elapsed;
    format_number(score_text, score);
    snprintf(summary, sizeof summary, "%d 行 · %d 级 · 用时 %02d:%02d", lines, level, seconds / 60, seconds % 60);

    cui_box(ui, .dir = CUI_STACK, .align = CUI_ALIGN_CENTER, .justify = CUI_JUSTIFY_CENTER) {
        /* 棋盘顶到卡片边框，不留白。cui_card 的 pad=0 会被当成“没写”而回退到 24，所以这里用 cui_box 自己画卡片 */
        cui_box(ui, .bg = rgb(p->card), .border = 1, .border_color = rgb(p->border), .radius = BOARD_RADIUS) {
            cui_canvas(ui, "board", CUI_PX(COLS * CELL), CUI_PX(ROWS * CELL), paint_board, NULL, 0);
        }
        if (state == START) {
            cui_column(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                cui_canvas(ui, "logo", CUI_PX(42), CUI_PX(28), paint_logo, NULL, 0);
                cui_text(ui, "准备开始", .font = CUI_FONT_MEDIUM, .size = 20);
                cui_canvas(ui, "key", CUI_PX(34), CUI_PX(34), paint_big_key, "i", 2);
                cui_text(ui, "按 i 或回车开始", .size = 13.5f);
                cui_text(ui, "H 查看历史记录 · R 切换主题", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            }
        } else if (state == PAUSED) {
            cui_column(ui, .gap = 10, .align = CUI_ALIGN_CENTER) {
                cui_text(ui, "已暂停", .font = CUI_FONT_MEDIUM, .size = 22);
                cui_text(ui, "按 i 继续", .size = 14);
                cui_text(ui, "R 重新开始 · H 历史记录", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            }
        } else if (state == OVER) {      /* 不盖遮罩：成绩卡浮在堆满的棋盘上 */
            cui_box(ui, .width = CUI_PX(COLS * CELL - 32), .pad = 14, .gap = 6, .bg = rgb(p->card), .border = 1,
                        .border_color = rgb(p->border), .radius = 14, .elevation = CUI_ELEVATION_FLOATING,
                        .align = CUI_ALIGN_CENTER) {
                cui_text(ui, "游戏结束", .size = 14, .color = CUI_COLOR_TEXT_MUTED);
                cui_text(ui, score_text, .font = CUI_FONT_DISPLAY, .size = 38, .tabular = true, .line_height = 1.15f);
                if (new_record) cui_badge(ui, "新纪录", .tone = CUI_TONE_ACCENT, .solid = true);
                cui_text(ui, summary, .size = 12.5f, .color = CUI_COLOR_TEXT_MUTED);
                cui_row(ui, .gap = 6, .align = CUI_ALIGN_CENTER) { cui_kbd(ui, "i"); cui_text(ui, "按 i 再来一局", .size = 13.5f); }
                cui_text(ui, "H 查看历史记录", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            }
        }
    }
}

static void right_column(cui_ctx *ui) {
    const palette *p = pal();
    char note[48];
    int to_go = 10 - lines % 10;
    if (to_go == 10) snprintf(note, sizeof note, "再消 10 行升到 %d 级", level + 1);
    else snprintf(note, sizeof note, "距下一级还差 %d 行", to_go);

    cui_column(ui, .width = CUI_PX(COL_W), .gap = 12) {
        cui_card(ui, .pad = 14, .gap = 8, .height = CUI_PX(440)) {   /* 下一个 */
            cui_text(ui, "下一个", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            slot first = { queue[0], false, 18 };
            cui_row(ui, .height = CUI_PX(58), .bg = rgb(p->card), .border = 1, .border_color = rgb(p->grid),
                        .radius = 10, .justify = CUI_JUSTIFY_CENTER, .align = CUI_ALIGN_CENTER) {
                cui_canvas(ui, "next", CUI_PX(120), CUI_PX(46), paint_slot, &first, sizeof first);
            }
            for (int i = 1; i < QUEUE; i++) {
                slot queued = { queue[i], false, 13 };
                cui_row(ui, .height = CUI_PX(52), .justify = CUI_JUSTIFY_CENTER, .align = CUI_ALIGN_CENTER) {
                    cui_push_id_int(ui, i);
                    cui_canvas(ui, "next", CUI_PX(120), CUI_PX(40), paint_slot, &queued, sizeof queued);
                    cui_pop_id(ui);
                }
            }
        }
        cui_card(ui, .pad = 14, .gap = 10) {                         /* 升级进度 */
            cui_text(ui, "升级进度", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            cui_canvas(ui, "progress", CUI_FILL, CUI_PX(8), paint_progress, &lines, sizeof lines);
            cui_text(ui, note, .size = 12.5f);
        }
    }
}

static void status_bar(cui_ctx *ui) {
    static const char *const STATUS[] = { "-- 开始 --", "-- 进行中 --", "-- 暂停 --", "-- 结束 --" };   /* 与 state 的顺序一致 */
    char clock[16];
    int seconds = (int)elapsed;
    snprintf(clock, sizeof clock, "%02d:%02d", seconds / 60, seconds % 60);
    cui_card(ui, .pad_x = 12, .pad_y = 8) {
        cui_row(ui, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, STATUS[state], .font = CUI_FONT_MONO, .size = 13,
                     .color = state == PLAYING ? CUI_COLOR_ACCENT : CUI_COLOR_TEXT_MUTED);
            cui_spacer(ui);
            if (show_history) cui_text(ui, "H 或 Esc 返回", .font = CUI_FONT_MONO, .size = 12, .color = CUI_COLOR_TEXT_MUTED);
            else cui_text(ui, clock, .font = CUI_FONT_MONO, .size = 13, .color = CUI_COLOR_TEXT_MUTED, .tabular = true);
        }
    }
}

static void history_panel(cui_ctx *ui) {
    static const char *const VIEWS[] = { "排行榜", "最近对局" };
    char text[32];
    cui_card(ui, .pad = 24, .gap = 12, .height = CUI_PX(ROWS * CELL)) {
        cui_row(ui, .align = CUI_ALIGN_CENTER) {
            cui_text(ui, "历史记录", .font = CUI_FONT_MEDIUM, .size = 18);
            cui_spacer(ui);
            snprintf(text, sizeof text, "共 %d 局", history_count);
            cui_text(ui, text, .size = 12, .color = CUI_COLOR_TEXT_MUTED);
        }
        cui_row(ui, .gap = 8, .align = CUI_ALIGN_CENTER) {
            cui_segmented(ui, "view", VIEWS, 2, &history_view);
            cui_spacer(ui);
            if (cui_button(ui, confirm_clear ? "再点一次确认" : "清空历史",
                           .variant = CUI_BUTTON_OUTLINE, .size = CUI_SIZE_SM, .color = CUI_COLOR_DANGER)) {
                if (confirm_clear) { history_count = 0; save_all(); }   /* 第二次点击才真清 */
                confirm_clear = !confirm_clear;
            }
        }
        cui_canvas(ui, "history", CUI_FILL, CUI_FILL, paint_history, NULL, 0);
        cui_text(ui, "最多保留最近 100 局，按分数和按时间都能查", .size = 12, .color = CUI_COLOR_TEXT_MUTED);
        cui_vec2 delta = { 0, 0 };         /* 滚轮要在画布所在的同一个作用域里取 */
        if (cui_wheel_take(ui, cui_make_id(ui, "history-wheel"), &delta))
            history_scroll += delta.y < 0 ? (int)(-delta.y + 0.999f) : -(int)(delta.y + 0.999f);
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

/* 界面是中文，CUI 自带的字体里没有汉字：从系统借一份中文字体来补字。
 * 先看 TETRIS_FONT 环境变量；Windows 用微软雅黑，Linux / WSL 试几个常见的安装位置。 */
static void use_system_font(cui_ctx *ui) {
    static const char *const LINUX_FONTS[] = {
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",   /* Debian / Ubuntu：fonts-noto-cjk */
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",        /* Arch / Fedora */
        "/usr/share/fonts/google-noto-cjk/NotoSansCJK-Regular.ttc",
        "/usr/share/fonts/truetype/wqy/wqy-microhei.ttc",           /* 文泉驿微米黑 */
        "/usr/share/fonts/wqy-microhei/wqy-microhei.ttc",
        "/usr/share/fonts/truetype/droid/DroidSansFallbackFull.ttf",
    };
    const char *env = getenv("TETRIS_FONT"), *root = getenv("SystemRoot");
    char path[512];
    cui_font cjk = -1;
    if (env) cjk = cui_font_load_file(ui, env);
    else if (root) {                      /* Windows：微软雅黑 */
        snprintf(path, sizeof path, "%s/Fonts/msyh.ttc", root);
        cjk = cui_font_load_file(ui, path);
    } else {                               /* Linux：挨个试，试到能加载的为止 */
        for (size_t i = 0; i < sizeof LINUX_FONTS / sizeof *LINUX_FONTS && cjk < 0; i++)
            cjk = cui_font_load_file(ui, LINUX_FONTS[i]);
    }
    if (cjk < 0) {
        fprintf(stderr, "找不到中文字体，汉字不会显示：装一份（Ubuntu: sudo apt install fonts-noto-cjk），"
                        "或用 TETRIS_FONT 指定字体文件路径。\n");
        return;
    }
    cui_font_add_fallback(ui, CUI_FONT_BODY, cjk);
    cui_font_add_fallback(ui, CUI_FONT_MEDIUM, cjk);
    cui_font_add_fallback(ui, CUI_FONT_DISPLAY, cjk);
    cui_font_add_fallback(ui, CUI_FONT_MONO, cjk);
}

int main(void) {
    cui_app *app = cui_app_create(&(cui_app_desc){
        .title = "俄罗斯方块",
        .width = 748, .height = 692,
        .fixed_size = true,
        .theme = CUI_THEME_LIGHT,
        .accent = CUI_ACCENT_VIOLET,
    });
    if (!app) return 1;

    cui_ctx *ui = cui_app_ui(app);
    use_system_font(ui);
    srand((unsigned)time(NULL));
    load_all();
    new_round();
    cui_set_theme(ui, (cui_theme_mode)theme);
    apply_theme(ui);

    while (cui_app_frame(app)) frame(ui);
    cui_app_destroy(app);
    return 0;
}
