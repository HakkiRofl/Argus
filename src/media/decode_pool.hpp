#pragma once
// DecodePool — пул потоков декодирования JPEG -> YUV 4:2:0.
// Зачем: декод 2–6 мс/кадр на слабом ноуте не должен происходить в потоке
// рендера (ТЗ: «видео не должно тормозить»). Главный поток только забирает
// САМОЕ СВЕЖЕЕ декодированное изображение и заливает его в SDL-текстуру.

#include <condition_variable>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#include "sentinel/frame.hpp"
#include "media/yuv.hpp"
#include "util/mailbox.hpp"

namespace argus {

struct DecodedFrame {
    CameraId camera;
    uint64_t seq = 0;
    double ts = 0;
    int srcW = 0;
    int srcH = 0;
    int decW = 0;
    int decH = 0;
    yuv::Image420 img;
};

class DecodePool {
public:
    DecodePool(int threads, int maxWidth, int maxHeight);
    ~DecodePool();

    void start();
    void stop();

    /// Положить кадр в пул (вызывающий поток — обычно главный; копия JPEG).
    void submit(const Frame& frame);

    /// Забрать самое свежее декодированное изображение камеры (главный поток).
    [[nodiscard]] std::optional<DecodedFrame> consume(const CameraId& cam);

private:
    void workerLoop();

    struct Job {
        Frame frame;
    };

    int maxWidth_;
    int maxHeight_;
    std::vector<std::thread> threads_;
    std::mutex queueMutex_;
    std::condition_variable queueCv_;
    std::deque<Job> queue_;
    std::atomic<bool> stop_{false};
    std::map<CameraId, std::unique_ptr<Mailbox<DecodedFrame>>> out_;
};

} // namespace argus