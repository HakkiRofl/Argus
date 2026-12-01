#include "render/gallery.hpp"

#include <algorithm>
#include <cmath>

#include "util/easing.hpp"

namespace argus {

namespace {
std::string personKey(const CameraId& cam, uint64_t trackId) {
    return cam + "#" + std::to_string(trackId);
}
} // namespace

Gallery::Gallery(TargetingConfig cfg) : cfg_(std::move(cfg)) {}

int Gallery::aliveCount() const {
    int n = 0;
    for (const Tile& t : tiles_) {
        if (!t.dying) ++n;
    }
    return n;
}

std::string Gallery::keyOf(const PersonEntry& p) {
    return personKey(p.cam, p.trackId);
}

std::string Gallery::pickKeyAt(Vec2f pos) const {
    for (const Tile& t : tiles_) {
        if (t.dying) continue;
        if (pos.x >= t.cur.x && pos.x <= t.cur.right() &&
            pos.y >= t.cur.y && pos.y <= t.cur.bottom()) {
            return keyOf(t.person);
        }
    }
    return {};
}

void Gallery::update(double now, double dt, const std::vector<PersonEntry>& people,
                     const Rect2f& content) {
    (void)now;
    spawnPoint_ = content.center();

    // --- 1. Сверка: кто жив, кто появился, кто пропал -----------------------
    std::map<std::string, size_t> aliveIdx;
    for (const PersonEntry& p : people) {
        const std::string key = keyOf(p);
        auto it = std::find_if(tiles_.begin(), tiles_.end(),
                               [&](const Tile& t) { return keyOf(t.person) == key; });
        if (it != tiles_.end()) {
            it->person = p;
            it->dying = false;
            it->deathT = 0.f;
            aliveIdx[key] = static_cast<size_t>(it - tiles_.begin());
        } else {
            if (aliveIdx.size() >= static_cast<size_t>(std::max(1, cfg_.wallMaxSlots))) {
                continue;  // слоты кончились: этого человека не показываем
            }
            Tile t;
            t.person = p;
            t.dying = false;
            // Спавн-анимация: из маленького прямоугольника в центре.
            t.cur = Rect2f{spawnPoint_.x - 20, spawnPoint_.y - 16, 40, 32};
            t.alpha = 0.f;
            t.highlighted = false;
            tiles_.push_back(std::move(t));
            aliveIdx[key] = tiles_.size() - 1;
        }
    }
    // Пропавшие -> dying (fade + сжатие), затем удаление (alpha -> 0).
    for (Tile& t : tiles_) {
        if (t.dying) continue;
        if (aliveIdx.find(keyOf(t.person)) == aliveIdx.end()) {
            t.dying = true;
            t.deathT = 0.f;
            t.highlighted = false;
        }
    }
    std::erase_if(tiles_, [](const Tile& t) -> bool {
        return t.dying && t.alpha <= 0.02f;
    });

    // --- 2. Раскладка сетки живых плиток ------------------------------------
    std::vector<Tile*> alive;
    alive.reserve(tiles_.size());
    for (Tile& t : tiles_) {
        if (!t.dying) alive.push_back(&t);
    }
    const int n = static_cast<int>(alive.size());
    const int cols = std::max(1, (int)std::ceil(std::sqrt((double)std::max(1, n))));
    const int rows = std::max(1, (int)std::ceil((double)std::max(1, n) / cols));
    const float gap = 10.f;
    const float cellW = (content.w - gap * (float)(cols + 1)) / (float)cols;
    const float cellH = (content.h - gap * (float)(rows + 1)) / (float)rows;

    // Стабильный порядок: по времени рождения (старшие — первыми).
    std::sort(alive.begin(), alive.end(), [](const Tile* a, const Tile* b) {
        return a->person.ageSec > b->person.ageSec;
    });
    for (int i = 0; i < n; ++i) {
        const int col = i % cols;
        const int row = i / cols;
        const float x = content.x + gap + (float)col * (cellW + gap);
        const float y = content.y + gap + (float)row * (cellH + gap);
        alive[static_cast<size_t>(i)]->slotTarget = Rect2f{x, y, cellW, cellH};
    }

    // --- 3. Анимация плиток -------------------------------------------------
    const float kTau = 0.16f;  // постоянная перекомпоновки
    for (Tile& t : tiles_) {
        if (t.dying) {
            t.deathT += (float)dt;
            t.alpha = std::max(0.f, t.alpha - (float)dt / 0.30f);
            // сжатие к центру тайла при исчезании
            const Rect2f c = t.cur;
            const Vec2f ctr = c.center();
            const float s = 1.f - clampf(t.deathT / 0.4f, 0.f, 0.9f);
            t.cur = Rect2f{ctr.x - c.w * s * 0.5f, ctr.y - c.h * s * 0.5f,
                           c.w * s, c.h * s};
            t.highlighted = false;
            continue;
        }
        t.alpha = std::min(1.f, t.alpha + (float)dt / 0.28f);
        // Экспоненциальное сближение cur -> slotTarget.
        const float k = 1.f - std::exp((float)(-dt / kTau));
        t.cur.x = lerpf(t.cur.x, t.slotTarget.x, k);
        t.cur.y = lerpf(t.cur.y, t.slotTarget.y, k);
        t.cur.w = lerpf(t.cur.w, t.slotTarget.w, k);
        t.cur.h = lerpf(t.cur.h, t.slotTarget.h, k);
    }

    // --- 4. Карусель подсветки ---------------------------------------------
    highlightTimer_ += dt;
    if (n > 0 && highlightTimer_ >= std::max(1.0, (double)cfg_.wallRotateSec)) {
        highlightTimer_ = 0.0;
        highlightedIdx_ = (highlightedIdx_ + 1) % n;
    }
    if (highlightedIdx_ >= n) highlightedIdx_ = 0;
    // Индекс карусели — по отсортированному массиву живых плиток.
    for (int i = 0; i < n; ++i) {
        alive[static_cast<size_t>(i)]->highlighted = (i == highlightedIdx_);
    }
}

} // namespace argus