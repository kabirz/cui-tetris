/*
 * 三个 .c 共用的声明：
 *   game.c  棋盘与方块、存档、游戏规则、按键与计时（只管数据，不碰绘制）
 *   ui.c    配色、绘制、界面布局（只读 game.c 的状态，不改规则）
 *   main.c  建窗口、借中文字体、主循环
 */
#ifndef TETRIS_H
#define TETRIS_H

#include <cui/cui.h>
#include <stdbool.h>

enum { COLS = 10, ROWS = 20, QUEUE = 5, HISTORY_MAX = 100 };
#define SAVE_FILE "tetris_save.txt"      /* 存在程序的当前目录里 */

typedef struct { int id, rot, x, y; } piece;   /* 正在下落的那一块 */
typedef enum { START, PLAYING, PAUSED, OVER } game_state;
typedef struct { char date[11], time[6]; int score, lines, level, seconds; } record;   /* 一局的历史 */

/* 全部游戏状态收在一处：game.c 改它，ui.c 只读它来画。
 * 唯一的实例 g 定义在 game.c，其他文件通过这里访问。 */
typedef struct {
    unsigned char board[ROWS][COLS];     /* 0 是空，1..7 是方块编号 + 1 */
    piece cur;                           /* 正在下落的那一块 */
    int queue[QUEUE];                    /* 接下来要出现的方块，queue[0] 紧跟当前这块 */
    int hold;                            /* 暂存槽里的方块，-1 是空 */
    bool hold_used;                      /* 这一块已经换过暂存，不能再换 */
    char toast[32];                      /* 状态栏里一闪而过的提示，空串是没有 */
    float toast_timer;                   /* 提示还要显示多少秒 */
    game_state state;
    bool show_history, confirm_clear, new_record;
    int score, lines, level, best, theme, history_view, history_scroll;
    float fall_timer, elapsed;           /* 距上次下落的秒数、本局已用秒数 */
    record history[HISTORY_MAX];         /* 旧的在前，新的在后 */
    int history_count;
} game;

extern game g;

bool filled(int id, int rot, int x, int y);     /* 方块 id 转 rot 个 90° 之后，(x, y) 处有没有格子 */
bool collides(int id, int rot, int x, int y);   /* 这样摆会不会出界，或者压到棋盘上已有的方块 */

/* game.c */
void save_all(void);
void load_all(void);
void new_round(void);                    /* 摆好一副新局 */
void set_theme(cui_ctx *ui, cui_theme_mode mode);
void open_history(void);
void handle_keys(cui_ctx *ui);           /* 读键盘，改状态 */
void update(cui_ctx *ui);                /* 到点下落 */

/* ui.c */
void apply_theme(cui_ctx *ui);           /* 把调色板写进 CUI 的主题令牌 */
void build_ui(cui_ctx *ui);              /* 一帧的全部界面 */

#endif
