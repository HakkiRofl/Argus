#pragma once
// Gallery («стена людей»): все обнаруженные люди — плитками с живым кропом.
// Анимации: появление (scale 0.7->1 + alpha), исчезание (fade + сжатие),
// плавная переукладка (плитки «плывут» на новые места), карусель подсветки
// каждые wallRotateSec секунд (ТЗ: «4 человека меняются через несколько
// секунд... или сразу все 20»).

#include <map>
#include <string>
#include <vector>

#include "sentinel/config.hpp"
#include "sentinel/types.hpp"

namespace argus {

/// Человек, собранный из треков всех камер.
struct PersonEntry {
    CameraId cam;
    std::string camName;
    uint64_t trackId = 0;
    Rect2f box;           ///< в пикселях исходного кадра камеры
    float conf = 0.f;
    double ageSec = 0;
};

class Gallery {
public:
    struct Tile {
        PersonEntry person;
        Rect2f srcCrop{};      ///< кроп в координатах камеры (с полями)
        Rect2f slotTarget{};   ///< целевая ячейка на экране
        Rect2f cur{};           ///< текущая (анимируемая) ячейка
        float alpha = 0.f;      ///< 0..1 появление/исчезание
        bool dying = false;
        float deathT = 0.f;
        bool highlighted = false;
    };

    explicit Gallery(TargetingConfig cfg);

    void setConfig(const TargetingConfig& cfg) { cfg_ = cfg; }

    /// Пересчитать плитки: сверка с людьми, раскладка по content, анимация.
    void update(double now, double dt, const std::vector<PersonEntry>& people,
                const Rect2f& content);

    [[nodiscard]] const std::vector<Tile>& tiles() const { return tiles_; }
    [[nodiscard]] int highlightedIndex() const { return highlightedIdx_; }
    [[nodiscard]] int aliveCount() const;
    [[nodiscard]] const TargetingConfig& config() const { return cfg_; }

    /// Клик по плитке (экранные координаты) -> ключ человека ("" = мимо).
    [[nodiscard]] std::string pickKeyAt(Vec2f pos) const;

private:
    [[nodiscard]] static std::string keyOf(const PersonEntry& p);

    TargetingConfig cfg_;
    std::vector<Tile> tiles_;
    double highlightTimer_ = 0.0;
    int highlightedIdx_ = 0;
    Vec2f spawnPoint_{0, 0};
};

} // namespace argus