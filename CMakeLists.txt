cmake_minimum_required(VERSION 3.21)
project(tetris C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# CUI：vendor/ 里有就直接用，没有就在配置时拉一份 v1.5.0
if(EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/CMakeLists.txt)
    add_subdirectory(vendor/CUI)
else()
    include(FetchContent)
    FetchContent_Declare(cui
        GIT_REPOSITORY https://github.com/yappologistic/CUI.git
        GIT_TAG v1.5.0)
    FetchContent_MakeAvailable(cui)
endif()

add_executable(tetris src/main.c src/game.c src/ui.c)   # 入口 / 规则与存档 / 界面
target_link_libraries(tetris PRIVATE cui::cui)
cui_app_target(tetris)          # Windows 上不弹控制台窗口

if(WIN32)
    target_sources(tetris PRIVATE tetris.rc)   # 程序图标；CUI 会自动拿资源 1 当窗口图标
endif()

if(MSVC)
    target_compile_options(tetris PRIVATE /utf-8 /W4)
    target_compile_definitions(tetris PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(tetris PRIVATE -Wall -Wextra)   # 和 MSVC 的 /W4 对齐
endif()
