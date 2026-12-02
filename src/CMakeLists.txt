# argus_core — вся логика Argus, кроме main().
# Публичные заголовки: include/sentinel/, внутренние: src/ (пути вида
# "capture/...", "media/..." отсюда).

file(GLOB_RECURSE ARGUS_CORE_SOURCES CONFIGURE_DEPENDS
    ${CMAKE_CURRENT_SOURCE_DIR}/*.cpp)

add_library(argus_core STATIC ${ARGUS_CORE_SOURCES})
argus_set_target_warnings(argus_core)

target_include_directories(argus_core
    PUBLIC
        $<BUILD_INTERFACE:${ARGUS_ROOT}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${CMAKE_BINARY_DIR}/generated>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(argus_core
    PUBLIC
        argus::imgui          # Dear ImGui (+ бэкенды SDL2)
        ${ARGUS_SDL2_TARGET}  # SDL2 (static-приоритет)
        ${ARGUS_SDL2TTF_TARGET}
        argus::turbojpeg      # libjpeg-turbo (tj3* API)
        httplib::httplib      # cpp-httplib v0.18 (раньше target звался cpp-httplib)
        nlohmann_json::nlohmann_json
        tomlplusplus::tomlplusplus
)

if(WIN32)
    # cpp-httplib и BeaconListener — WinSock; Media Foundation (USB) —
    # mf* (clang-cl не кладёт #pragma comment(lib) в объектники, поэтому
    # библиотеки задаём явно).
    target_link_libraries(argus_core PUBLIC
        ws2_32 mf mfplat mfreadwrite mfuuid ole32 oleaut32)
    target_compile_definitions(argus_core PUBLIC WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

# Заголовок turbojpeg.h лежит в корне исходников libjpeg-turbo (плоская структура).
if(TARGET turbojpeg-static OR TARGET turbojpeg)
    target_include_directories(argus_core SYSTEM PRIVATE ${libjpeg-turbo_SOURCE_DIR})
endif()