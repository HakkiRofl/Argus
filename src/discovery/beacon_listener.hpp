#pragma once
// BeaconListener — UDP-маячки камер (esp32_cam шлёт broadcast каждые ~2 c).
// Позволяет «определять любые камеры» автоматически: панель показывает
// найденные ESP32-CAM, добавление — в один клик.

#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "sentinel/config.hpp"

namespace argus {

struct DiscoveredCamera {
    std::string key;      ///< ip:port
    std::string name;     ///< имя камеры
    std::string ip;
    int port = 81;
    std::string fw;       ///< версия прошивки
    double lastSeen = 0;  ///< сек
};

class BeaconListener {
public:
    explicit BeaconListener(DiscoveryConfig cfg);
    ~BeaconListener();

    void start();
    void stop();

    /// Живой список найденных (удаляет пропавшие >30 c).
    [[nodiscard]] std::vector<DiscoveredCamera> snapshot() const;

private:
    void runLoop();

    DiscoveryConfig cfg_;
    std::thread worker_;
    std::atomic<bool> stop_{false};
    mutable std::mutex mutex_;
    mutable std::map<std::string, DiscoveredCamera> found_;  // чистка из const-snapshot
};

} // namespace argus