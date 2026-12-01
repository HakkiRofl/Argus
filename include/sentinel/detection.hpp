#pragma once
// Результаты детекции (в координатах исходного кадра камеры).

#include <string>
#include <vector>

#include "sentinel/types.hpp"

namespace argus {

/// Одна обнаруженная персона в кадре.
struct Detection {
    Rect2f box;          ///< рамка в пикселях исходного кадра
    float  conf = 0.f;   ///< уверенность модели [0..1]
    int    cls  = 0;     ///< класс (0 = person для COCO)
    std::string label;   ///< "person" и т.п.
};

/// Ответ детектора на один кадр (уже пересчитан в исходное разрешение).
struct DetectResult {
    std::vector<Detection> detections;
    double inferenceMs = 0.0;   ///< время модели на сервере
    std::string backendName;   ///< для HUD/логов
    bool ok = false;            ///< успешен ли запрос/вызов
    std::string error;          ///< человекочитаемая причина сбоя
};

/// Трек = детекция, получившая устойчивый идентификатор во времени.
struct Track {
    uint64_t id = 0;             ///< номер трека в рамках камеры
    Rect2f  box;                 ///< сглаженная рамка
    Rect2f  rawBox;              ///< последняя несглаженная детекция
    Vec2f  vel;                  ///< скорость центра, px/сек
    float  conf = 0.f;
    int8_t hits = 0;             ///< сколько подряд кадров детектирован
    int32_t misses = 0;          ///< подряд кадров без детекции
    double lastSeenTs = 0.0;
    double bornTs = 0.0;
    bool  confirmed = false;     ///< подтверждён (>= minHits подряд)
    bool  fresh = false;         ///< обновлён на последнем тике
};

} // namespace argus