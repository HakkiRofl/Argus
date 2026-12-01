#pragma once
// Время (steady-часы, монотонные) — общие для всех модулей,
// чтобы ts кадров и тиков были в одной шкале.

#include <chrono>

namespace argus {

using Clock = std::chrono::steady_clock;

inline double nowSec() {
    return std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
}

} // namespace argus