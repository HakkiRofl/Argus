#pragma once
// Детерминированная синтетическая «сцена» с людьми.
// Одна и та же формула используется:
//   * SyntheticSource — рисует людей в кадр;
//   * StubDetectorBackend — возвращает их рамки как «детекции».
// Благодаря этому демо-режим работает БЕЗ камер и сервера: ретикли идеально
// ложатся на движущихся людей. Позиции — чистая функция времени и сида.

#include "sentinel/types.hpp"

#include <vector>

namespace argus::synth {

struct Person {
    Rect2f box;
    int hue = 0;   ///< индекс палитры для отрисовки
};

class Scene {
public:
    static constexpr int kWidth = 640;
    static constexpr int kHeight = 360;
    static constexpr int kMaxPersons = 5;

    explicit Scene(int seed);

    /// Положения людей в момент ts (сек).
    void query(double ts, std::vector<Person>& out) const;

private:
    int seed_ = 1;
};

/// Палитра одежды «людей» (YUV-цвета подставляются при отрисовке).
enum class Palette : int { Red, Blue, Green, Orange, Violet };
constexpr int kPaletteSize = 5;

} // namespace argus::synth