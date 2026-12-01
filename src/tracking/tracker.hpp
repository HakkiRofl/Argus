#pragma once
// Трекер «SORT-lite»: IoU-сопоставление детекций с треками + EMA-сглаживание.
// Живёт на главном потоке (математика над ~десятком боксов — копейки),
// поэтому рендер читает состояние напрямую, без блокировок.

#include <cstdint>
#include <vector>

#include "sentinel/config.hpp"
#include "sentinel/detection.hpp"

namespace argus {

class Tracker {
public:
    explicit Tracker(TrackerConfig cfg);

    /// Один «тик» на кадр с детекциями (или без — предсказание движения).
    void update(double ts, const std::vector<Detection>& detections);

    void setConfig(TrackerConfig cfg) { cfg_ = std::move(cfg); }

    [[nodiscard]] const std::vector<Track>& tracks() const { return tracks_; }

    /// Рамка трека в момент ts (движение по последней скорости).
    [[nodiscard]] Rect2f predictedBox(const Track& t, double ts) const;

private:
    TrackerConfig cfg_;
    std::vector<Track> tracks_;
    uint64_t nextId_ = 1;
};

} // namespace argus