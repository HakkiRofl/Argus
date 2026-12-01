# ==============================================================================
#  Все сторонние зависимости подключаются через FetchContent (требование стека).
#  Первая конфигурация скачивает и собирает их (~5–15 минут), далее — кэш CMake.
# ==============================================================================
include(FetchContent)

set(FETCHCONTENT_QUIET OFF)

# --- SDL2 (окно, ввод, GPU-рендер) --------------------------------------------
FetchContent_Declare(SDL2
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG        release-2.30.10
    GIT_SHALLOW    TRUE
)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)

# --- SDL2_ttf (текст HUD; тянет freetype сабмодулем) ---------------------------
FetchContent_Declare(SDL2_ttf
    GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
    GIT_TAG        release-2.22.0
    GIT_SHALLOW    TRUE
)
set(SDL2TTF_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)

# --- libjpeg-turbo (быстрый JPEG-кодек) ---------------------------------------
# Upstream запрещает add_subdirectory() — обходим маленьким патчем
# (cmake/patches): STATIC-only сценарий им не затронут (см. комментарий там).
FetchContent_Declare(libjpeg-turbo
    GIT_REPOSITORY https://github.com/libjpeg-turbo/libjpeg-turbo.git
    GIT_TAG        3.0.4
    GIT_SHALLOW    TRUE
    PATCH_COMMAND  ${CMAKE_COMMAND}
                   -P ${CMAKE_CURRENT_LIST_DIR}/patches/libjpeg-turbo-allow-subdir.cmake
)
set(WITH_TURBOJPEG ON CACHE BOOL "" FORCE)  # tj3* API
# SIMD-ускорение требует NASM; без него тихо собираем чистый C-фолбэк.
find_program(ARGUS_NASM_EXECUTABLE nasm)
if(NOT ARGUS_NASM_EXECUTABLE)
    message(STATUS "NASM not found -> libjpeg-turbo built WITHOUT SIMD (slower)."
                   " Install NASM (winget install nasm) and re-configure for speed.")
    set(WITH_SIMD OFF CACHE BOOL "" FORCE)
endif()

# --- Dear ImGui (панель управления) -------------------------------------------
FetchContent_Declare(imgui
    GIT_REPOSITORY https://github.com/ocornut/imgui.git
    GIT_TAG        v1.91.8
    GIT_SHALLOW    TRUE
)
set(IMGUI_DISABLE_DEMO_WINDOWS ON CACHE BOOL "" FORCE)

# --- cpp-httplib (HTTP-клиент: MJPEG-потоки + запросы к серверу распознавания) --
FetchContent_Declare(httplib
    GIT_REPOSITORY https://github.com/yhirose/cpp-httplib.git
    GIT_TAG        v0.18.5
    GIT_SHALLOW    TRUE
)

# --- nlohmann/json (разбор ответов сервера распознавания) ----------------------
FetchContent_Declare(json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG        v3.11.3
    GIT_SHALLOW    TRUE
)

# --- toml++ (config.toml) ------------------------------------------------------
FetchContent_Declare(tomlplusplus
    GIT_REPOSITORY https://github.com/marzer/tomlplusplus.git
    GIT_TAG        v3.4.0
    GIT_SHALLOW    TRUE
)

# --- doctest (unit-тесты) -------------------------------------------------------
FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG        v2.4.11
    GIT_SHALLOW    TRUE
)

# ==============================================================================
#  Загрузка/сборка
# ==============================================================================

# libjpeg-turbo (subdir-режим): install()-правилам нужны стандартные
# CMAKE_INSTALL_* (в standalone-ветке turbo задаёт их сам — нам помогаем);
# shared-сборку выключаем: её rc-шаблоны используют CMAKE_SOURCE_DIR (наш
# корень) и в subdir-режиме ломаются. Нам нужен только turbojpeg-static.
include(GNUInstallDirs)
set(ENABLE_SHARED OFF CACHE BOOL "" FORCE)
set(ENABLE_STATIC ON  CACHE BOOL "" FORCE)
set(WITH_JAVA OFF CACHE BOOL "" FORCE)

# Статические SDL-библиотеки: распространение = один exe без DLL рядом.
# (SDL2 слушает свои опции, SDL_ttf — BUILD_SHARED_LIBS.)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON  CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)

FetchContent_MakeAvailable(SDL2 SDL2_ttf libjpeg-turbo imgui httplib json tomlplusplus)

# --- Резолв имён целей (static-приоритет) ---------------------------------------
# SDL2: при SDL_SHARED=OFF alias SDL2::SDL2 не создаётся, есть только
# SDL2::SDL2-static; SDL2_ttf аналогично. Выбираем существующий вариант.
if(TARGET SDL2::SDL2-static)
    set(ARGUS_SDL2_TARGET "SDL2::SDL2-static")
else()
    set(ARGUS_SDL2_TARGET "SDL2::SDL2")
endif()
if(TARGET SDL2_ttf::SDL2_ttf-static)
    set(ARGUS_SDL2TTF_TARGET "SDL2_ttf::SDL2_ttf-static")
else()
    set(ARGUS_SDL2TTF_TARGET "SDL2_ttf::SDL2_ttf")
endif()

# --- Совместимость имён целей ---------------------------------------------------
# cpp-httplib v0.18 переименовал target (cpp-httplib -> httplib). Мы пиним
# версию, поэтому линкуем актуальное имя и явно проверяем его наличие.
if(NOT TARGET httplib::httplib AND NOT TARGET cpp-httplib::cpp-httplib)
    message(FATAL_ERROR "cpp-httplib: не найден target httplib::httplib (или cpp-httplib::cpp-httplib в старых версиях)")
endif()

if(ARGUS_BUILD_TESTS)
    FetchContent_MakeAvailable(doctest)
endif()

# --- ImGui: собираем вручную (у проекта нет своего CMakeLists) ------------------
FetchContent_GetProperties(imgui SOURCE_DIR IMGUI_SRC)
if(NOT TARGET imgui)
    add_library(imgui STATIC
        ${IMGUI_SRC}/imgui.cpp
        ${IMGUI_SRC}/imgui_draw.cpp
        ${IMGUI_SRC}/imgui_tables.cpp
        ${IMGUI_SRC}/imgui_widgets.cpp
        ${IMGUI_SRC}/backends/imgui_impl_sdl2.cpp
        ${IMGUI_SRC}/backends/imgui_impl_sdlrenderer2.cpp
    )
    add_library(argus::imgui ALIAS imgui)
    target_include_directories(imgui SYSTEM PUBLIC ${IMGUI_SRC} ${IMGUI_SRC}/backends)
    target_link_libraries(imgui PUBLIC ${ARGUS_SDL2_TARGET})
    target_compile_definitions(imgui PUBLIC IMGUI_DEFINE_MATH_OPERATORS)
endif()

# --- Унифицированные алиасы -----------------------------------------------------
# Наш код использует TurboJPEG API (tj3*), а не классический JPEG API,
# поэтому линкуемся с turbojpeg, а не jpeg.
if(NOT TARGET argus::turbojpeg)
    if(TARGET turbojpeg-static)
        add_library(argus::turbojpeg ALIAS turbojpeg-static)
    elseif(TARGET turbojpeg)
        add_library(argus::turbojpeg ALIAS turbojpeg)
    else()
        message(FATAL_ERROR "libjpeg-turbo: цель turbojpeg не найдена (WITH_TURBOJPEG=ON?)")
    endif()
endif()
