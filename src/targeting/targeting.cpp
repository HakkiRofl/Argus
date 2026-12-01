#include "targeting/targeting.hpp"

#include <algorithm>
#include <cmath>

namespace argus {

namespace {
/// Приоритет цели: крупная и близкая к центру — приоритетнее.
float targetScore(const Rect2f& box, Vec2f frameSize) {
    if (frameSize.x <= 0 || frameSize.y <= 0) return 0.f;
    const Vec2f center{frameSize.x * 0.5f, frameSize.y * 0.5f};
    const Vec2f bc = box.center();
    const float distNorm = std::hypot((bc.x - center.x) / frameSize.x,
                                      (bc.y - center.y) / frameSize.y);
    const float areaNorm = (box.w * box.h) / (frameSize.x * frameSize.y);
    return areaNorm * (1.25f - 0.75f * std::min(1.f, distNorm));
}
} // namespace

Targeting::Targeting(TargetingConfig cfg) : cfg_(std::move(cfg)) {}

void Targeting::update(const CameraId& cam, double now, double dt,
                       const std::vector<Track>& tracks, Vec2f frameSize) {
    CamState& st = cams_[cam];

    // --- 1. Прожить один тик для каждой анимации -------------------------
    std::vector<uint64_t> liveIds;
    liveIds.reserve(tracks.size());
    for (const Track& t : tracks) {
        if (!t.confirmed) continue;
        liveIds.push_back(t.id);

        auto it = std::find_if(st.anims.begin(), st.anims.end(),
                               [&](const TargetAnim& a) { return a.trackId == t.id; });
        if (it == st.anims.end()) {
            TargetAnim a;
            a.trackId = t.id;
            a.box = t.box;
            a.springBox = t.box.inflate(1.9f);  // начинается «широко»
            a.phase = TargetPhase::Acquiring;
            a.phaseT = 0.0;
            a.conf = t.conf;
            a.bornTs = t.bornTs;
            a.trail.push_back(t.box.center());
            st.anims.push_back(std::move(a));
            it = st.anims.end() - 1;
        }

        TargetAnim& a = *it;
        a.box = t.box;
        a.conf = t.conf;

        // Пружинное следование рамки (критически задемпфировано).
        const float tau = std::max(0.02f, cfg_.followTau);
        a.springBox.x = anim::springStep(a.springBox.x, a.springVel.x, t.box.x, tau, dt);
        a.springBox.y = anim::springStep(a.springBox.y, a.springVel.y, t.box.y, tau, dt);
        a.springBox.w = anim::springStep(a.springBox.w, a.springVel.w, t.box.w, tau, dt);
        a.springBox.h = anim::springStep(a.springBox.h, a.springVel.h, t.box.h, tau, dt);

        // Фазы.
        if (a.phase != TargetPhase::Locked) {
            a.phaseT = 0.0;
            a.phase = TargetPhase::Locked;
        } else {
            a.phaseT += dt;
        }
        a.alpha = 1.f;

        // Хвост: точки не чаще ~3px шага.
        const Vec2f c = a.box.center();
        if (a.trail.empty() ||
            (std::hypot(c.x - a.trail.back().x, c.y - a.trail.back().y) > 3.f)) {
            a.trail.push_back(c);
            if (a.trail.size() > 28) a.trail.pop_front();
        }
    }

    // --- 2. Анимации без живого трека -> Lost -> удалить ------------------
    std::erase_if(st.anims, [&](TargetAnim& a) -> bool {
        const bool alive = std::find(liveIds.begin(), liveIds.end(), a.trackId) != liveIds.end();
        if (alive) return false;
        if (a.phase != TargetPhase::Lost) {
            a.phase = TargetPhase::Lost;
            a.phaseT = 0.0;
            a.alpha = 1.f;
        }
        a.phaseT += dt;
        a.alpha = 1.f - clampf(
            static_cast<float>(a.phaseT / std::max(0.05, (double)cfg_.lostTime)), 0.f, 1.f);
        return a.phaseT >= cfg_.lostTime;
    });

    // --- 3. Выбор primary ---------------------------------------------------
    uint64_t bestId = 0;
    float bestScore = -1.f;
    for (const TargetAnim& a : st.anims) {
        if (a.phase == TargetPhase::Lost) continue;
        const float s = targetScore(a.box, frameSize);
        if (s > bestScore) {
            bestScore = s;
            bestId = a.trackId;
        }
    }

    const bool manualActive = now < st.manualUntil;
    uint64_t chosen = manualActive ? st.manualTrack : bestId;
    // Ручная цель истекла или «умерла» — возвращаемся к автоматике.
    if (manualActive &&
        std::none_of(st.anims.begin(), st.anims.end(),
                     [&](const TargetAnim& a) {
                         return a.trackId == st.manualTrack && a.phase != TargetPhase::Lost;
                     })) {
        st.manualUntil = 0.0;
        chosen = bestId;
    }

    if (chosen != st.primary) {
        st.primary = chosen;
        st.primarySince = now;
    }
    for (TargetAnim& a : st.anims) {
        a.primary = (a.trackId == st.primary && a.phase != TargetPhase::Lost);
    }
}

void Targeting::manualPick(const CameraId& cam, uint64_t trackId, double now) {
    auto it = cams_.find(cam);
    if (it == cams_.end()) return;
    it->second.manualTrack = trackId;
    it->second.manualUntil = now + cfg_.manualHoldSec;
}

std::vector<TargetAnim> Targeting::anims(const CameraId& cam) const {
    auto it = cams_.find(cam);
    return it == cams_.end() ? std::vector<TargetAnim>{} : it->second.anims;
}

uint64_t Targeting::primaryTrack(const CameraId& cam) const {
    auto it = cams_.find(cam);
    return it == cams_.end() ? 0 : it->second.primary;
}

uint64_t Targeting::pickTrackAt(const CameraId& cam, Vec2f framePos) const {
    auto it = cams_.find(cam);
    if (it == cams_.end()) return 0;
    uint64_t best = 0;
    float bestArea = 1e30f;
    for (const TargetAnim& a : it->second.anims) {
        if (a.phase == TargetPhase::Lost) continue;
        if (a.box.x <= framePos.x && framePos.x <= a.box.right() &&
            a.box.y <= framePos.y && framePos.y <= a.box.bottom()) {
            if (a.box.area() < bestArea) {
                bestArea = a.box.area();
                best = a.trackId;
            }
        }
    }
    return best;
}

void Targeting::removeCamera(const CameraId& cam) { cams_.erase(cam); }

} // namespace argus