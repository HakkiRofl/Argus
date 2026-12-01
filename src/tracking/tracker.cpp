#include "tracking/tracker.hpp"

#include <algorithm>
#include <cmath>

namespace argus {

namespace {
float alphaFor(double dt, double tau) {
    if (tau <= 1e-6) return 1.f;
    return 1.f - static_cast<float>(std::exp(-dt / tau));
}
} // namespace

Tracker::Tracker(TrackerConfig cfg) : cfg_(std::move(cfg)) {}

void Tracker::update(double ts, const std::vector<Detection>& detections) {
    // 1) Свежесть: сбрасываем флаг прошлого тика.
    for (Track& t : tracks_) t.fresh = false;

    // 2) Жадное IoU-сопоставление (детекций мало, O(n*m) приемлемо и точнее
    //    по времени, чем венгерский).
    std::vector<char> detUsed(detections.size(), 0);
    std::vector<char> trkUsed(tracks_.size(), 0);
    struct Pair { int t, d; float score; };
    std::vector<Pair> pairs;
    pairs.reserve(tracks_.size() * detections.size());
    for (size_t ti = 0; ti < tracks_.size(); ++ti) {
        for (size_t di = 0; di < detections.size(); ++di) {
            const Rect2f pred = predictedBox(tracks_[ti], ts);
            const float s = iou(pred, detections[di].box);
            if (s >= cfg_.iouMatchThreshold) pairs.push_back({(int)ti, (int)di, s});
        }
    }
    std::sort(pairs.begin(), pairs.end(),
               [](const Pair& a, const Pair& b) { return a.score > b.score; });
    for (const Pair& p : pairs) {
        if (trkUsed[p.t] || detUsed[p.d]) continue;
        trkUsed[p.t] = detUsed[p.d] = 1;

        Track& t = tracks_[p.t];
        const double dt = std::max(1e-3, ts - t.lastSeenTs);
        const Detection& det = detections[p.d];

        // Смешивание: predicted (по скорости) -> новая детекция (EMA).
        const Rect2f pred = predictedBox(t, ts);
        const float ab = alphaFor(dt, cfg_.boxSmoothTau);
        t.box.x = lerpf(pred.x, det.box.x, ab);
        t.box.y = lerpf(pred.y, det.box.y, ab);
        t.box.w = lerpf(pred.w, det.box.w, ab);
        t.box.h = lerpf(pred.h, det.box.h, ab);

        // Скорость из смешанного центроидного шага (EMA).
        const Vec2f cNew = t.box.center();
        const Vec2f cPred = pred.center();
        const Vec2f inst{(cNew.x - cPred.x) / (float)dt, (cNew.y - cPred.y) / (float)dt};
        const float av = alphaFor(dt, cfg_.velSmoothTau);
        t.vel.x = lerpf(t.vel.x, inst.x, av);
        t.vel.y = lerpf(t.vel.y, inst.y, av);

        t.rawBox = det.box;
        t.conf = det.conf;
        t.hits = (int8_t)std::min<int>(t.hits + 1, 127);
        t.misses = 0;
        t.lastSeenTs = ts;
        t.fresh = true;
        if (!t.confirmed && t.hits >= cfg_.minHitsToConfirm) t.confirmed = true;
    }

    // 3) Несопоставленные треки: стареют и удаляются.
    for (size_t ti = 0; ti < tracks_.size(); ++ti) {
        if (trkUsed[ti]) continue;
        Track& t = tracks_[ti];
        t.misses++;
        if (t.misses > cfg_.maxMissesToDrop) {
            tracks_.erase(tracks_.begin() + (std::ptrdiff_t)ti);
            --ti;  // индексы сместились
        }
    }

    // 4) Несопоставленные детекции -> новые треки (tentative).
    for (size_t di = 0; di < detections.size(); ++di) {
        if (detUsed[di]) continue;
        Track t;
        t.id = nextId_++;
        t.box = detections[di].box;
        t.rawBox = detections[di].box;
        t.conf = detections[di].conf;
        t.hits = 1;
        t.misses = 0;
        t.bornTs = ts;
        t.lastSeenTs = ts;
        t.fresh = true;
        t.confirmed = cfg_.minHitsToConfirm <= 1;
        tracks_.push_back(std::move(t));
    }
}

Rect2f Tracker::predictedBox(const Track& t, double ts) const {
    const double dt = std::max(0.0, ts - t.lastSeenTs);
    return Rect2f{
        t.box.x + t.vel.x * (float)dt,
        t.box.y + t.vel.y * (float)dt,
        t.box.w, t.box.h};
}

} // namespace argus