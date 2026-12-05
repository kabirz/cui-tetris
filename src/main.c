/*
 * 入口：建窗口、借一份中文字体，然后每帧跑「按键 → 计时 → 界面」。
 */
#include "tetris.h"

#include <cui/cui_app.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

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

    while (cui_app_frame(app)) {
        handle_keys(ui);
        update(ui);
        build_ui(ui);
    }
    cui_app_destroy(app);
    return 0;
}
