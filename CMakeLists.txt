cmake_minimum_required(VERSION 3.24)

# ==============================================================================
#  Argus — система распознавания и «наведения» на людей с камер
#  PC-приложение: C++20 / SDL2 / ImGui / libjpeg-turbo / cpp-httplib
# ==============================================================================
project(Argus
    VERSION 0.0.10
    DESCRIPTION "Multi-camera person targeting system"
    LANGUAGES C CXX)

# CMake 4.x: некоторые зависимости (напр., freetype из SDL_ttf) объявляют
# cmake_minimum_required < 3.5 — разрешаем строить их со старыми политиками.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.27)
    set(CMAKE_POLICY_VERSION_MINIMUM 3.5)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_C_STANDARD 11)

# Корень проекта (используется в подпроектах для include/ и config/).
set(ARGUS_ROOT ${CMAKE_CURRENT_SOURCE_DIR})

# Версия приложения для ВСЕЙ программы — из project(... VERSION ...) выше.
# Генерируем include/sentinel/version.hpp (шаблон: cmake/version.hpp.in).
configure_file(cmake/version.hpp.in
               ${CMAKE_BINARY_DIR}/generated/sentinel/version.hpp @ONLY)

# --- Опции --------------------------------------------------------------------
option(ARGUS_BUILD_APP           "Build Argus GUI application"   ON)
option(ARGUS_BUILD_TESTS         "Build unit tests"              ON)
option(ARGUS_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# Зависимости (все через FetchContent, как требует стек проекта)
include(cmake/Dependencies.cmake)
include(cmake/CompilerWarnings.cmake)

# --- Цели ---------------------------------------------------------------------
add_subdirectory(src)               # argus_core  (статическая библиотека)

if(ARGUS_BUILD_APP)
    add_subdirectory(apps/sentinel) # argus       (исполняемое приложение)
endif()

if(ARGUS_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)          # argus_tests
endif()

# --- Сводка -------------------------------------------------------------------
message(STATUS "")
message(STATUS "=== Argus ${PROJECT_VERSION} ===")
message(STATUS "  C++ compiler : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Build type   : ${CMAKE_BUILD_TYPE}")
message(STATUS "  App          : ${ARGUS_BUILD_APP}")
message(STATUS "  Tests        : ${ARGUS_BUILD_TESTS}")
message(STATUS "================")
