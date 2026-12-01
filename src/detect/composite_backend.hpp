#pragma once
// CompositeBackend: синтетические камеры обслуживает стаб (идеальные рамки),
// реальные — удалённый сервер YOLO. Позволяет смешивать демо-источники и
// живые камеры в одном прогоне.

#include <map>

#include "detect/remote_backend.hpp"
#include "detect/stub_backend.hpp"

namespace argus {

class CompositeBackend final : public IDetectorBackend {
public:
    CompositeBackend(std::map<CameraId, int> synthSeeds, DetectorConfig remoteCfg)
        : synthSeeds_(std::move(synthSeeds)), stub_({}), remote_(std::move(remoteCfg)) {}

    [[nodiscard]] std::string name() const override {
        return remote_.name() + "+stub";
    }

    [[nodiscard]] DetectResult detect(const Frame& frame) override {
        if (synthSeeds_.count(frame.camera) > 0) {
            DetectResult r = stub_.detect(frame);
            r.backendName = "stub(synth)";
            return r;
        }
        DetectResult r = remote_.detect(frame);
        if (!r.ok && r.error.find("connection") != std::string::npos) {
            r.error += " (server down?)";
        }
        return r;
    }

private:
    std::map<CameraId, int> synthSeeds_;
    StubBackend stub_;
    RemoteBackend remote_;
};

} // namespace argus