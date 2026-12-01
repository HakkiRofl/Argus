#include "util/log.hpp"

#include <array>
#include <chrono>
#include <mutex>

namespace argus::log {

namespace {
std::mutex g_mutex;
Level      g_level = Level::Info;

const char* tag(Level lvl) {
    static constexpr std::array<const char*, 4> kTags = {"[D]", "[I]", "[W]", "[E]"};
    return kTags[static_cast<int>(lvl)];
}

long long timestampMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}

const char* trimPath(const char* file) {
    const char* p = file;
    while (*p) ++p;
    while (p > file && *(p - 1) != '\\' && *(p - 1) != '/') --p;
    return p;
}
} // namespace

void setLevel(Level lvl) { g_level = lvl; }
Level level() { return g_level; }

void write(Level lvl, const char* fmt, ...) {
    if (static_cast<int>(lvl) < static_cast<int>(g_level)) return;

    char msg[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    std::lock_guard<std::mutex> lock(g_mutex);
    std::fprintf(stdout, "%lld %s %s\n", timestampMs(), tag(lvl), msg);
    std::fflush(stdout);
}

} // namespace argus::log