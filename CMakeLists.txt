cmake_minimum_required(VERSION 3.21)
project(tetris C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

# ---- CUI ----
set(TETRIS_CUI_VERSION 1.5.0)   # 系统包的最低版本，也是回退时从 GitHub 拉的标签

# CUI 从哪来。auto：系统里装好的 cui → vendor/CUI → GitHub；也可以强制三者之一
set(TETRIS_CUI auto CACHE STRING "Where CUI comes from: auto, system, vendor or fetch")
set_property(CACHE TETRIS_CUI PROPERTY STRINGS auto system vendor fetch)
# 怎么链接 CUI。auto：系统包用它的动态库，从源码构建时用静态库（tetris 自带 CUI，拷走就能跑）；
# shared / static 是强制，做不到时配置报错
set(TETRIS_CUI_LINK auto CACHE STRING "How to link CUI: auto, shared or static")
set_property(CACHE TETRIS_CUI_LINK PROPERTY STRINGS auto shared static)

if(NOT TETRIS_CUI MATCHES "^(auto|system|vendor|fetch)$")
    message(FATAL_ERROR "TETRIS_CUI is '${TETRIS_CUI}'; expected auto, system, vendor or fetch")
endif()
if(NOT TETRIS_CUI_LINK MATCHES "^(auto|shared|static)$")
    message(FATAL_ERROR "TETRIS_CUI_LINK is '${TETRIS_CUI_LINK}'; expected auto, shared or static")
endif()

# 从哪来
set(cui_from "")
if(TETRIS_CUI STREQUAL "auto")
    # 交叉编译时不用系统包：那是给宿主机的
    if(NOT CMAKE_CROSSCOMPILING)
        find_package(cui ${TETRIS_CUI_VERSION} QUIET)
        if(cui_FOUND)
            set(cui_from system)
        endif()
    endif()
    if(NOT cui_from AND EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/CMakeLists.txt)
        set(cui_from vendor)
    endif()
    if(NOT cui_from)
        set(cui_from fetch)
    endif()
else()
    set(cui_from ${TETRIS_CUI})
endif()

# 怎么链接
set(cui_link ${TETRIS_CUI_LINK})
if(cui_link STREQUAL "auto")
    if(cui_from STREQUAL "system")
        set(cui_link shared)
    else()
        set(cui_link static)
    endif()
endif()

set(cui_target cui::cui)
set(cui_version ${TETRIS_CUI_VERSION})
if(cui_from STREQUAL "system")
    find_package(cui ${TETRIS_CUI_VERSION} QUIET)
    if(NOT cui_FOUND)
        message(FATAL_ERROR "TETRIS_CUI=${TETRIS_CUI}, but no CUI ${TETRIS_CUI_VERSION} or newer is installed"
            " (looked for its CMake package, cuiConfig.cmake)")
    endif()
    get_target_property(cui_type cui::cui TYPE)   # 只有静态库的包里它是 STATIC_LIBRARY
    if(TETRIS_CUI_LINK STREQUAL "shared" AND NOT cui_type STREQUAL "SHARED_LIBRARY")
        message(FATAL_ERROR "TETRIS_CUI_LINK=shared, but the installed CUI (${cui_DIR}) has no shared library")
    endif()
    if(cui_type STREQUAL "STATIC_LIBRARY")   # 只有静态库的包：auto 照样能用
        set(cui_link static)
    endif()
    if(cui_link STREQUAL "static" AND NOT cui_type STREQUAL "STATIC_LIBRARY")
        # CUI 的包只有一个 cui::cui 目标（动态库）；静态库 libcui.a 在包目录的上上级
        get_filename_component(cui_libdir "${cui_DIR}/../.." ABSOLUTE)
        if(NOT EXISTS "${cui_libdir}/libcui.a")
            message(FATAL_ERROR "TETRIS_CUI_LINK=static, but the installed CUI (${cui_DIR}) has no libcui.a"
                " in ${cui_libdir}")
        endif()
        add_library(cui_static STATIC IMPORTED)
        set_target_properties(cui_static PROPERTIES
            IMPORTED_LOCATION "${cui_libdir}/libcui.a"
            INTERFACE_INCLUDE_DIRECTORIES "$<TARGET_PROPERTY:cui::cui,INTERFACE_INCLUDE_DIRECTORIES>"
            INTERFACE_LINK_LIBRARIES "$<TARGET_PROPERTY:cui::cui,INTERFACE_LINK_LIBRARIES>")
        set(cui_target cui_static)
    endif()
    set(cui_version ${cui_VERSION})
    set(cui_where "system package (${cui_DIR})")
else()
    # 源码构建：链接方式由上游的 CUI_BUILD_SHARED 决定
    if(cui_link STREQUAL "shared")
        set(CUI_BUILD_SHARED ON CACHE BOOL "" FORCE)
    else()
        set(CUI_BUILD_SHARED OFF CACHE BOOL "" FORCE)
    endif()
    if(cui_from STREQUAL "vendor")
        if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/CMakeLists.txt)
            message(FATAL_ERROR "TETRIS_CUI=vendor, but ${CMAKE_CURRENT_SOURCE_DIR}/vendor/CUI/CMakeLists.txt is not there")
        endif()
        add_subdirectory(vendor/CUI)
        set(cui_where "vendor/CUI")
    else()
        include(FetchContent)
        FetchContent_Declare(cui
            GIT_REPOSITORY https://github.com/yappologistic/CUI.git
            GIT_TAG v${TETRIS_CUI_VERSION})
        FetchContent_MakeAvailable(cui)
        set(cui_where "GitHub v${TETRIS_CUI_VERSION}")
    endif()
endif()
message(STATUS "CUI ${cui_version}: ${cui_where}, ${cui_link}")

add_executable(tetris src/main.c src/game.c src/ui.c)   # 入口 / 规则与存档 / 界面
target_link_libraries(tetris PRIVATE ${cui_target})
cui_app_target(tetris)          # Windows 上不弹控制台窗口

if(WIN32)
    target_sources(tetris PRIVATE tetris.rc)   # 程序图标；CUI 会自动拿资源 1 当窗口图标
    # 可执行文件只在自身旁边和 PATH 里找 DLL：和 tetris 一起构建的 CUI DLL 放到它旁边
    if(NOT cui_from STREQUAL "system" AND cui_link STREQUAL "shared")
        add_custom_command(TARGET tetris POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:cui> $<TARGET_FILE_DIR:tetris>)
    endif()
endif()

if(MSVC)
    target_compile_options(tetris PRIVATE /utf-8 /W4)
    target_compile_definitions(tetris PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
    target_compile_options(tetris PRIVATE -Wall -Wextra)   # 和 MSVC 的 /W4 对齐
endif()
