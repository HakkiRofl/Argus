#include "media/decode_pool.hpp"

#include "media/jpeg.hpp"
#include "util/log.hpp"

namespace argus {

DecodePool::DecodePool(int threads, int maxWidth, int maxHeight)
    : maxWidth_(std::max(64, maxWidth)), maxHeight_(std::max(64, maxHeight)) {
    if (threads <= 0) threads = 2;
    threads_ = std::vector<std::thread>(static_cast<size_t>(threads));
}

DecodePool::~DecodePool() { stop(); }

void DecodePool::start() {
    stop_ = false;
    for (auto& t : threads_) {
        if (t.joinable()) continue;
        t = std::thread(&DecodePool::workerLoop, this);
    }
    ARGUS_LOG_INFO("decode pool: %zu thread(s), budget %dx%d",
                   threads_.size(), maxWidth_, maxHeight_);
}

void DecodePool::stop() {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        stop_ = true;
    }
    queueCv_.notify_all();
    for (auto& t : threads_) {
        if (t.joinable()) t.join();
    }
    for (auto& [id, box] : out_) box->close();
}

void DecodePool::submit(const Frame& frame) {
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        // Backpressure: в очереди не накапливаем — выталкиваем старые.
        constexpr size_t kMaxQueue = 8;
        if (queue_.size() >= kMaxQueue) {
            // Держим «новейший» кадр на камеру: если он уже в очереди, не дублируем.
            queue_.pop_front();
        }
        queue_.push_back(Job{frame});
    }
    queueCv_.notify_one();
}

std::optional<DecodedFrame> DecodePool::consume(const CameraId& cam) {
    auto it = out_.find(cam);
    if (it == out_.end()) return std::nullopt;
    return it->second->consumeNewest();
}

void DecodePool::workerLoop() {
    while (true) {
        Job job;
        {
            std::unique_lock<std::mutex> lock(queueMutex_);
            queueCv_.wait(lock, [this] { return stop_ || !queue_.empty(); });
            if (stop_ && queue_.empty()) return;
            job = std::move(queue_.front());
            queue_.pop_front();
        }

        jpeg::ImageInfo info;
        if (!jpeg::readHeader(job.frame.jpeg.data(), job.frame.jpeg.size(), info)) {
            continue;
        }
        // Масштаб декода: вписать в бюджет (для сверхбольших кадров).
        const jpeg::Scale scale = jpeg::pickScale(info.width, info.height,
                                                  maxWidth_, maxHeight_);
        const int w = jpeg::scaledDim(info.width, scale);
        const int h = jpeg::scaledDim(info.height, scale);

        DecodedFrame df;
        df.camera = job.frame.camera;
        df.seq = job.frame.seq;
        df.ts = job.frame.ts;
        df.srcW = job.frame.srcW > 0 ? static_cast<int>(job.frame.srcW) : info.width;
        df.srcH = job.frame.srcH > 0 ? static_cast<int>(job.frame.srcH) : info.height;
        df.decW = w;
        df.decH = h;
        df.img.alloc(w, h);
        uint8_t* planes[3] = {df.img.y.data(), df.img.u.data(), df.img.v.data()};
        int strides[3] = {df.img.w, (df.img.w + 1) / 2, (df.img.w + 1) / 2};
        if (!jpeg::decodeToYUV420(job.frame.jpeg.data(), job.frame.jpeg.size(),
                                  scale, planes, strides)) {
            continue;
        }

        Mailbox<DecodedFrame>* box = nullptr;
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            auto& b = out_[df.camera];
            if (!b) b = std::make_unique<Mailbox<DecodedFrame>>();
            box = b.get();
        }
        // push сам потокобезопасен; записи в out_ создаются только под локом.
        box->push(std::move(df));
    }
}

} // namespace argus