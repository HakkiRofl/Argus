# Патч для интеграции libjpeg-turbo через FetchContent.
#
# Upstream сознательно запрещает add_subdirectory() (CMakeLists.txt:53),
# но их возражения (CMAKE_SOURCE_DIR/BINARY_DIR в rc-файле SHARED-сборки,
# тесты tjbench) не затрагивают наш сценарий: STATIC-only + никаких install.
# Мы меняли только FATAL_ERROR на STATUS — код вокруг guard не трогаем.
#
# ВНИМАНИЕ: при смене тега libjpeg-turbo сверьте тексты ниже с их CMakeLists.

# Скрипт выполняется из корня распакованного libjpeg-turbo (CWD = source dir),
# поэтому пути относительные.
file(READ "CMakeLists.txt" _content)

# 1) Guard от add_subdirectory (CMakeLists.txt:53): FATAL -> STATUS.
string(REPLACE
  "message(FATAL_ERROR \"The libjpeg-turbo build system cannot be integrated into another build system using add_subdirectory().  Use ExternalProject_Add() instead.\")"
  "message(STATUS \"libjpeg-turbo: add_subdirectory allowed (Argus patch, see cmake/patches)\")"
  _content "${_content}")

# 2) «uninstall» коллизует с SDL2 (обе создают цель с этим именем) — гвардим.
#    ВАЖНО: \${...} — экранированный CMake-синтаксис, иначе ${CMAKE_COMMAND}
#    развернётся в путь и замена ничего не найдёт; перевод строки — через
#    string(ASCII 10), т.к. «\n» в CMake не работает.
string(ASCII 10 _nl)
set(_guarded
  "if(NOT TARGET uninstall)${_nl}add_custom_target(uninstall COMMAND \${CMAKE_COMMAND} -P cmake_uninstall.cmake)${_nl}endif()")
string(REPLACE
  "add_custom_target(uninstall COMMAND \${CMAKE_COMMAND} -P cmake_uninstall.cmake)"
  "${_guarded}"
  _content "${_content}")

file(WRITE "CMakeLists.txt" "${_content}")
message(STATUS "libjpeg-turbo: patched (allow-subdir + uninstall guard)")