#pragma once
// Версия Argus. Держим отдельно, чтобы не тянулась ни одна зависимость.
#define ARGUS_VERSION_MAJOR 0
#define ARGUS_VERSION_MINOR 1
#define ARGUS_VERSION_PATCH 0
#define ARGUS_VERSION_STRING "0.1.0"

namespace argus {
inline constexpr const char* kVersion = ARGUS_VERSION_STRING;
}