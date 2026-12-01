#pragma once
// Минимальный потокобезопасный логгер с уровнями.
// Отдельная зависимость (spdlog) не оправдана: логи простые, а сборка легче.

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <string>

namespace argus::log {

enum class Level : int { Debug = 0, Info = 1, Warn = 2, Error = 3 };

void setLevel(Level lvl);
Level level();

/// Используйте макросы ARGUS_LOG_* — они добавляют уровень и перевод строки.
void write(Level lvl, const char* fmt, ...);

} // namespace argus::log

#define ARGUS_LOG_DEBUG(...) ::argus::log::write(::argus::log::Level::Debug, __VA_ARGS__)
#define ARGUS_LOG_INFO(...)  ::argus::log::write(::argus::log::Level::Info,  __VA_ARGS__)
#define ARGUS_LOG_WARN(...)  ::argus::log::write(::argus::log::Level::Warn,  __VA_ARGS__)
#define ARGUS_LOG_ERROR(...) ::argus::log::write(::argus::log::Level::Error, __VA_ARGS__)