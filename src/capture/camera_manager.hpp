#pragma once
// CameraManager — владелец всех источников кадров.
// Роутинг: onFrame кладёт кадр в «дорожку» камеры:
//   * display — для декода и отрисовки (потребитель: DecodePool->Renderer);
//   * detect  — для отправки на распознавание (потребитель: DetectorService).
// Mailbox-политика latest-wins: видео всегда показывает «сейчас», очередь
// накопленных кадров осознанно не храним (ТЗ: видео не должно тормозить).

#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "sentinel/frame.hpp"
#include "sentinel/i_camera_source.hpp"
#include "util/mailbox.hpp"

namespace argus {

class CameraManager final : public IFrameSink {
public:
    struct Lane {
        SourceConfig cfg;
        std::unique_ptr<ICameraSource> source;
        Mailbox<Frame> display;  // -> DecodePool
        // shared_ptr, чтобы воркер DetectorService мог пережить удаление Lane.
        std::shared_ptr<Mailbox<Frame>> detect =
        std::make_shared<Mailbox<Frame>>();
    };

    CameraManager() = default;
    ~CameraManager();

    /// Создать и запустить источники; USB-автообнаружение делает вызывающий.
    void start(const std::vector<SourceConfig>& sources);
    void stop();

    /// Добавить источник на лету (панель/discovery).
    bool addSource(SourceConfig cfg);
    /// Убрать источник.
    void removeSource(const CameraId& id);

    [[nodiscard]] std::vector<CameraId> ids() const;
    [[nodiscard]] std::vector<SourceConfig> sourceConfigs() const;

    /// Дорожка камеры (может быть nullptr, если id неизвестен).
    [[nodiscard]] Lane* lane(const CameraId& id);

    /// Снимок shared_ptr на detect-mailbox: воркер детектора хранит его
    /// и продолжает работать даже после removeSource.
    [[nodiscard]] std::shared_ptr<Mailbox<Frame>> detectMailbox(const CameraId& id) const;

    /// Живой статус источников для HUD/панели.
    [[nodiscard]] std::vector<std::pair<SourceConfig, std::string>> statusLines() const;

    // IFrameSink
    void onFrame(Frame&& frame) override;

private:
    mutable std::mutex mutex_;  // защищает lanes_
    std::map<CameraId, std::unique_ptr<Lane>> lanes_;
};

} // namespace argus