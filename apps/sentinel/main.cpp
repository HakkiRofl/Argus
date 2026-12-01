// Argus — входная точка приложения.
// Полное описание: Docs/ARCHITECTURE.md; сборка: Docs/BUILD.md.
//
// SDL_MAIN_HANDLED: мы — консольное приложение (хотим видеть логи в
// терминале). Без этого макроса SDL.h (через SDL_main.h) молча делает
// #define main SDL_main и линковка падает «undefined symbol: main»,
// т.к. SDL2main мы не используем. Требование: вызвать SDL_SetMainReady().
#define SDL_MAIN_HANDLED

#ifdef _WIN32
// Консольные логи/справка у нас кириллические (исходники в UTF-8):
// переводим вывод консоли в UTF-8, иначе — кракозябры (CP866 по умолчанию).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include <SDL.h>

#include "app/application.hpp"
#include "sentinel/version.hpp"

namespace {

void printHelp() {
    printf(
        "Argus v%s — система распознавания и наведения на людей\n"
        "(c) ГПО-2026. Подробности: README.md, Docs/\n\n"
        "Запуск:\n"
        "  argus [опции]\n\n"
        "Опции:\n"
        "  -c, --config PATH   конфиг TOML (по умолчанию config/default.toml)\n"
        "  -s, --server URL    адрес сервера распознавания (напр. http://26.x.y.z:8000)\n"
        "      --camera URL    добавить HTTP/MJPEG камеру (можно несколько раз)\n"
        "      --demo          демо-режим: синтетические люди, детектор-стаб\n"
        "      --list-cameras  показать USB-камеры и выйти\n"
        "  -h, --help          эта справка\n\n"
        "Горячие клавиши в приложении:\n"
        "  1 / 2 / 3  — фокус / стена людей / мозаика\n"
        "  Space      — кино-зум на цель (в режиме фокуса)\n"
        "  Tab        — следующая камера\n"
        "  F1         — панель управления, F11 — полный экран, Esc — выход\n",
        argus::kVersion);
}

} // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    SDL_SetMainReady();  // парная к SDL_MAIN_HANDLED (см. шапку файла)
    argus::Application::Args args;

    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string {
            return (i + 1 < argc) ? std::string(argv[++i]) : std::string();
        };
        if (a == "--help" || a == "-h") {
            printHelp();
            return 0;
        }
        if (a == "--list-cameras") {
            args.listCameras = true;
        } else if (a == "--demo") {
            args.demo = true;
        } else if (a == "--config" || a == "-c") {
            args.configPath = next();
            if (args.configPath.empty()) {
                std::fprintf(stderr, "--config требует путь\n");
                return 1;
            }
        } else if (a == "--server" || a == "-s") {
            args.serverUrl = next();
            if (args.serverUrl.empty()) {
                std::fprintf(stderr, "--server требует URL\n");
                return 1;
            }
        } else if (a == "--camera") {
            const std::string url = next();
            if (url.empty()) {
                std::fprintf(stderr, "--camera требует URL\n");
                return 1;
            }
            args.addUrls.push_back(url);
        } else {
            std::fprintf(stderr, "Неизвестный аргумент: %s (см. --help)\n", a.c_str());
            printHelp();
            return 1;
        }
    }

    argus::Application app;
    return app.run(args);
}