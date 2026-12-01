// Обёртка Media Foundation: USB-камеры (Windows).
// Диагностика: запустите `argus --list-cameras` — покажет устройства и форматы.

#include "capture/mf_camera_source.hpp"

#include <chrono>
#include <cmath>
#include <cstring>

// Windows-заголовки: только здесь и только для этого модуля (см.
// Docs/ARCHITECTURE.md — минимизация поверхностей зависимости).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <shlwapi.h>
#include <wrl/client.h>

#include "media/jpeg.hpp"
#include "media/yuv.hpp"
#include "util/log.hpp"
#include "util/time.hpp"

namespace argus {

namespace wrl = Microsoft::WRL;

namespace {

/// Media Foundation инициализируется один раз на процесс.
class MfRuntime {
public:
    MfRuntime() { (void)MFStartup(MF_VERSION, MFSTARTUP_LITE); }
    ~MfRuntime() { (void)MFShutdown(); }
};

MfRuntime& mfRuntime() {
    static MfRuntime runtime;
    return runtime;
}

std::string wideToUtf8(const WCHAR* w) {
    if (!w) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len) - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len, nullptr, nullptr);
    return out;
}

/// Приоритет форматов: MJPG (passthrough JPEG) > NV12 > YUY2.
int formatPriority(const GUID& g) {
    if (IsEqualGUID(g, MFVideoFormat_MJPG)) return 3;
    if (IsEqualGUID(g, MFVideoFormat_NV12)) return 2;
    if (IsEqualGUID(g, MFVideoFormat_YUY2)) return 1;
    return 0;
}

struct MediaTypeCandidate {
    wrl::ComPtr<IMFMediaType> type;
    GUID subtype{};
    UINT32 width = 0;
    UINT32 height = 0;
    int priority = 0;
};

} // namespace

std::vector<UsbCameraInfo> listUsbCameras() {
    std::vector<UsbCameraInfo> out;
    (void)mfRuntime();

    wrl::ComPtr<IMFAttributes> attrs;
    if (FAILED(MFCreateAttributes(attrs.GetAddressOf(), 1))) return out;
    if (FAILED(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                              MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID))) {
        return out;
    }

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    if (FAILED(MFEnumDeviceSources(attrs.Get(), &devices, &count)) || !devices) {
        return out;
    }

    for (UINT32 i = 0; i < count; ++i) {
        UsbCameraInfo info;
        info.index = static_cast<int>(i);
        WCHAR* name = nullptr;
        if (SUCCEEDED(devices[i]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &name, nullptr)) && name) {
            info.name = wideToUtf8(name);
            CoTaskMemFree(name);
        }
        WCHAR* link = nullptr;
        if (SUCCEEDED(devices[i]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK,
                &link, nullptr)) && link) {
            info.symbolicLink = wideToUtf8(link);
            CoTaskMemFree(link);
        }
        devices[i]->Release();
        out.push_back(std::move(info));
    }
    CoTaskMemFree(devices);
    return out;
}

MfCameraSource::MfCameraSource(SourceConfig cfg) : cfg_(std::move(cfg)) {}

MfCameraSource::~MfCameraSource() { stop(); }

void MfCameraSource::start(IFrameSink& sink) {
    sink_ = &sink;
    stop_ = false;
    worker_ = std::thread(&MfCameraSource::run, this);
    ARGUS_LOG_INFO("usb[%s]: starting (device %d)", cfg_.name.c_str(), cfg_.deviceIndex);
}

void MfCameraSource::stop() {
    stop_ = true;
    if (worker_.joinable()) worker_.join();
    sink_ = nullptr;
}

bool MfCameraSource::isRunning() const { return !stop_; }

std::string MfCameraSource::statusLine() const {
    std::lock_guard<std::mutex> lock(statusMutex_);
    char buf[160];
    if (lastError_.empty()) {
        std::snprintf(buf, sizeof(buf), "%.1f fps", fps_.load());
    } else {
        std::snprintf(buf, sizeof(buf), "%.1f fps | %s", fps_.load(), lastError_.c_str());
    }
    return buf;
}

void MfCameraSource::run() {
    (void)mfRuntime();
    // Reader-потоку нужен COM-апартамент (multi-threaded достаточно).
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

    int backoffMs = 300;

    while (!stop_) {
        // --- Открыть устройство по индексу ---------------------------------
        wrl::ComPtr<IMFMediaSource> source;
        {
            wrl::ComPtr<IMFAttributes> attrs;
            if (FAILED(MFCreateAttributes(attrs.GetAddressOf(), 1)) ||
                FAILED(attrs->SetGUID(MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
                                      MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID))) {
                break;
            }
            IMFActivate** acts = nullptr;
            UINT32 count = 0;
            if (SUCCEEDED(MFEnumDeviceSources(attrs.Get(), &acts, &count))) {
                if (cfg_.deviceIndex >= 0 && cfg_.deviceIndex < static_cast<int>(count)) {
                    wrl::ComPtr<IMFMediaSource> src;
                    if (SUCCEEDED(acts[cfg_.deviceIndex]->ActivateObject(
                            IID_PPV_ARGS(src.GetAddressOf())))) {
                        source = src;
                    }
                }
                for (UINT32 i = 0; i < count; ++i) acts[i]->Release();
                CoTaskMemFree(acts);
            }
        }
        if (!source) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            lastError_ = "camera index not found";
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            continue;
        }

        // --- Ридер + выбор формата ----------------------------------------
        wrl::ComPtr<IMFSourceReader> reader;
        if (FAILED(MFCreateSourceReaderFromMediaSource(source.Get(), nullptr,
                                                        reader.GetAddressOf()))) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            lastError_ = "MFCreateSourceReader failed";
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            continue;
        }

        const LONG wantW = cfg_.width > 0 ? cfg_.width : 1280;
        const LONG wantH = cfg_.height > 0 ? cfg_.height : 720;
        LONG bestDist = LONG_MAX;
        MediaTypeCandidate chosen;

        for (DWORD ti = 0;; ++ti) {
            wrl::ComPtr<IMFMediaType> mt;
            if (FAILED(reader->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                                   ti, mt.GetAddressOf()))) {
                break;
            }
            GUID subtype{};
            UINT64 size = 0;
            if (FAILED(mt->GetGUID(MF_MT_SUBTYPE, &subtype)) ||
                FAILED(mt->GetUINT64(MF_MT_FRAME_SIZE, &size))) {
                continue;
            }
            MediaTypeCandidate cand;
            cand.type = mt;
            cand.subtype = subtype;
            cand.width = static_cast<UINT32>(size >> 32);
            cand.height = static_cast<UINT32>(size & 0xffffffffULL);
            cand.priority = formatPriority(subtype);
            if (cand.priority == 0) continue;

            // Приоритет формата важнее, затем близость к запрошенному размеру.
            const LONG dw = static_cast<LONG>(cand.width) - wantW;
            const LONG dh = static_cast<LONG>(cand.height) - wantH;
            const LONG dist = dw * dw + dh * dh;
            if (!chosen.type || cand.priority > chosen.priority ||
                (cand.priority == chosen.priority && dist < bestDist)) {
                chosen = cand;
                bestDist = dist;
            }
        }

        if (!chosen.type ||
            FAILED(reader->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                               nullptr, chosen.type.Get()))) {
            std::lock_guard<std::mutex> lock(statusMutex_);
            lastError_ = "no supported format (need MJPG/NV12/YUY2)";
            ARGUS_LOG_ERROR("usb[%s]: %s", cfg_.name.c_str(), lastError_.c_str());
            std::this_thread::sleep_for(std::chrono::milliseconds(1000));
            continue;
        }

        const bool isMjpg = IsEqualGUID(chosen.subtype, MFVideoFormat_MJPG);
        const bool isNv12 = IsEqualGUID(chosen.subtype, MFVideoFormat_NV12);
        const UINT32 camW = chosen.width;
        const UINT32 camH = chosen.height;
        {
            std::lock_guard<std::mutex> lock(statusMutex_);
            lastError_.clear();
        }
        ARGUS_LOG_INFO("usb[%s]: %s %ux%u", cfg_.name.c_str(),
                       isMjpg ? "MJPEG" : (isNv12 ? "NV12" : "YUY2"), camW, camH);

        // --- Цикл чтения ---------------------------------------------------
        const double minInterval = cfg_.maxFps > 0 ? 1.0 / cfg_.maxFps : 0.0;
        double nextPushAt = 0.0;
        double fpsEma = 0.0;
        double lastTs = 0.0;
        bool streamError = false;

        while (!stop_) {
            DWORD flags = 0;
            LONGLONG sampleTime = 0;
            wrl::ComPtr<IMFSample> sample;
            const HRESULT hr = reader->ReadSample(
                MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr,
                &flags, &sampleTime, sample.GetAddressOf());
            if (FAILED(hr) || (flags & MF_SOURCE_READERF_ERROR) != 0) {
                // Чаще всего устройство выдернули / система уснула.
                streamError = true;
                {
                    std::lock_guard<std::mutex> lock(statusMutex_);
                    lastError_ = "ReadSample error, reopening";
                }
                break;
            }
            if (stop_) break;
            if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 || !sample) break;

            wrl::ComPtr<IMFMediaBuffer> buffer;
            if (FAILED(sample->ConvertToContiguousBuffer(buffer.GetAddressOf()))) continue;

            std::vector<uint8_t> jpegBytes;
            bool have = false;

            if (isMjpg) {
                BYTE* data = nullptr;
                DWORD maxLen = 0, curLen = 0;
                if (SUCCEEDED(buffer->Lock(&data, &maxLen, &curLen)) && data) {
                    size_t begin = 0, end = 0;
                    if (jpeg::findJpegFrame(data, curLen, begin, end)) {
                        jpegBytes.assign(data + begin, data + end);
                        have = true;
                    }
                    buffer->Unlock();
                }
            } else {
                // NV12 / YUY2: забираем через 2D-лок (шаг строк от MF).
                wrl::ComPtr<IMF2DBuffer> buf2d;
                if (SUCCEEDED(buffer.As(&buf2d))) {
                    BYTE* scan0 = nullptr;
                    LONG stride = 0;
                    if (SUCCEEDED(buf2d->Lock2D(&scan0, &stride)) && scan0) {
                        yuv::Image420 img;
                        if (isNv12) {
                            yuv::nv12To420(scan0, stride, static_cast<int>(camW),
                                           static_cast<int>(camH), img);
                        } else {
                            yuv::yuy2To420(scan0, stride, static_cast<int>(camW),
                                           static_cast<int>(camH), img);
                        }
                        const uint8_t* planes[3] = {img.y.data(), img.u.data(), img.v.data()};
                        int strides[3] = {img.w, (img.w + 1) / 2, (img.w + 1) / 2};
                        have = jpeg::encodeYUV420(planes, strides,
                                                  static_cast<int>(img.w),
                                                  static_cast<int>(img.h), 82, jpegBytes);
                        buf2d->Unlock2D();
                    }
                }
            }
            if (!have || jpegBytes.empty()) continue;

            const double now = nowSec();
            if (nextPushAt == 0.0) nextPushAt = now;
            if (now + 1e-4 < nextPushAt) continue;  // лимит fps источника
            nextPushAt += minInterval;
            if (nextPushAt < now) nextPushAt = now + minInterval;

            Frame f;
            f.camera = cfg_.id;
            f.seq = seq_++;
            f.ts = now;
            f.srcW = camW;
            f.srcH = camH;
            f.jpeg = std::move(jpegBytes);
            if (sink_) sink_->onFrame(std::move(f));

            if (lastTs > 0.0) {
                const double inst = 1.0 / std::max(1e-3, now - lastTs);
                fpsEma = fpsEma == 0.0 ? inst : (fpsEma * 0.9 + inst * 0.1);
                fps_.store(static_cast<float>(fpsEma));
            }
            lastTs = now;
        }

        // Явная остановка источника: разблокирует ожидание ReadSample.
        (void)source->Stop();
        if (streamError && !stop_) {
            ARGUS_LOG_WARN("usb[%s]: stream error, reopen in %d ms",
                           cfg_.name.c_str(), backoffMs);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            backoffMs = std::min(backoffMs * 2, 8000);
        }
    }

    if (SUCCEEDED(hrCom)) CoUninitialize();
    ARGUS_LOG_INFO("usb[%s]: stopped", cfg_.name.c_str());
}

} // namespace argus