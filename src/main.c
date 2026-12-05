/*
 * 入口：建窗口、借一份中文字体，然后每帧跑「按键 → 计时 → 界面」。
 */
#include "tetris.h"

#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

/* 按所在显示器的工作区（避开任务栏）居中，然后才显示窗口。
 * CUI 默认在创建时就 ShowWindow；这里用 .hidden 创建，先摆好位置再显示，
 * 否则窗口会先在系统默认位置露一面，再跳到中间。 */
static void center_and_show(cui_app *app) {
    HWND hwnd = cui_app_native_window(app);
    if (!hwnd) return;
    MONITORINFO mi;
    mi.cbSize = sizeof mi;
    if (GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
        RECT w;
        GetWindowRect(hwnd, &w);
        int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - (w.right - w.left)) / 2;
        int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - (w.bottom - w.top)) / 2;
        SetWindowPos(hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    ShowWindow(hwnd, SW_SHOWDEFAULT);   /* 与 CUI 自己的 cui__plat_show 一致 */
    UpdateWindow(hwnd);
}
#endif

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
    cui_app_desc desc = {
        .title = "俄罗斯方块",
        .width = 748, .height = 656,
        .fixed_size = true,
        .theme = CUI_THEME_LIGHT,
        .accent = CUI_ACCENT_VIOLET,
#ifdef _WIN32
        .hidden = true,                /* 先居中再显示，避免窗口跳动 */
#endif
    };
    cui_app *app = cui_app_create(&desc);
    if (!app) return 1;
#ifdef _WIN32
    center_and_show(app);
#endif

    cui_ctx *ui = cui_app_ui(app);
    use_system_font(ui);
    srand((unsigned)time(NULL));
    load_all();
    new_round();
    cui_set_theme(ui, (cui_theme_mode)g.theme);
    apply_theme(ui);

    while (cui_app_frame(app)) {
        handle_keys(ui);
        update(ui);
        build_ui(ui);
    }
    cui_app_destroy(app);
    return 0;
}
