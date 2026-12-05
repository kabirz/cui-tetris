# 俄罗斯方块（CUI）

用 [CUI](https://github.com/yappologistic/CUI) 写的桌面俄罗斯方块。代码按职责分成三个 `.c`，CMake + presets 构建。

## 构建

一条命令配置 + 构建（workflow preset）：

```bash
cmake --workflow --preset vs           # Windows / Visual Studio
cmake --workflow --preset linux-ninja  # Linux / WSL2 / Ninja
```

也可以分两步：

```bash
cmake --preset vs && cmake --build --preset vs
cmake --preset linux-ninja && cmake --build --preset linux-ninja
```

产物：Windows 在 `build/vs/Release/tetris.exe`，Linux 在 `build/ninja/tetris`。需要 CMake ≥ 3.25（workflow presets 要求）、Ninja（Linux）和 Visual Studio 2026；预设里的生成器是 `Visual Studio 18 2026`（x64 / Release），用 VS 2022 的话把它改成 `Visual Studio 17 2022` 即可。

WSL2 / Ubuntu 22.04 自带的 CMake 3.22 不认识 workflow presets，需要先升到 3.25+（比如 `python3 -m pip install --user cmake`，或加 Kitware 的 APT 仓库），并装 Ninja：`sudo apt install ninja-build`。

依赖 CUI v1.5.0：仓库里不带它，配置时 CMake 会自动拉一份；也可以自己把源码放到 `vendor/CUI/`，存在就优先用本地的。

## 操作

| 按键 | 作用 |
|---|---|
| `i` 或回车 | 开始 / 继续 / 再来一局 |
| `h` `l` 或 `←` `→` | 左右移动 |
| `j` 或 `↓` | 软降 |
| `k` `u` 或 `↑` | 顺时针 / 逆时针旋转 |
| `空格` | 硬降 |
| `x` | 暂存（每块只能换一次） |
| `Esc` | 暂停 |
| `H` | 历史记录（排行榜 / 最近对局） |
| `R` | 暂停时重开；开始界面切换主题 |
| `Q` | 退出 |

大小写是区分的：`H` 是历史记录，`h` 是左移。

## 功能

- 三栏界面：暂存 / 分数 / 键位，棋盘，下一个队列 / 升级进度；顶部可切换浅色、深色主题。
- 落点预览、7 种方块随机队列、消行计分、每 10 行升一级并加速。
- 存档 `tetris_save.txt`（写在程序的当前目录）：最高分、主题、最近 100 局（日期、时间、分数、消行、等级、用时）。
- 中文界面：CUI 自带的字体里没有汉字，启动时从系统借一份中文字体来补字（见下）。

## 中文显示

| 系统 | 用的字体 |
|---|---|
| Windows | `%SystemRoot%/Fonts/msyh.ttc`（微软雅黑） |
| Linux / WSL2 | 依次试 Noto Sans CJK（`fonts-noto-cjk`）、文泉驿微米黑、Droid Sans Fallback 的常见安装路径 |

找不到时程序照常运行，只是汉字不显示，并在终端提示一行。两种办法解决：

```bash
sudo apt install fonts-noto-cjk          # WSL2 / Ubuntu
TETRIS_FONT=/path/to/字体.ttc ./tetris    # 或者直接指定一个字体文件
```

## 代码结构

界面和功能分开，各自一个文件，共用一个头文件：

| 文件 | 内容 |
|---|---|
| `src/game.c` | 功能：棋盘与方块 → 存档 → 游戏规则 → 按键与计时。只管数据，不碰绘制 |
| `src/ui.c` | 界面：配色 → 绘制 → 布局。只读 `game.c` 的状态来画，不改规则 |
| `src/main.c` | 入口：建窗口、借中文字体，每帧跑「按键 → 计时 → 界面」 |
| `src/tetris.h` | 三者共用的声明：`game` 结构体（全部游戏状态）、规则接口、界面入口 |

想改玩法看 `game.c`，想改外观看 `ui.c`；两边通过 `tetris.h` 里的状态和函数打交道。

`tetris.rc` + `tetris.ico` 是程序图标（CUI 会自动把资源 1 当成窗口图标）。想换图标直接替换 `tetris.ico`。

## 许可

CUI 采用 MIT 许可，版权归 CUI 作者所有。
