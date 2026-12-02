#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
Argus Inference Server — сервер распознавания людей (отдельный модуль ТЗ).

Кто запускает: МОЩНЫЙ ПК с видеокартой (например, RX 9070 XT).
Кто обращается: слабый ноутбук с приложением Argus (C++-часть) через
Radmin VPN / LAN. Отправляются только уменьшенные JPEG-кадры
(~480px), возвращаются боксы людей — сеть не перегружается.

Эндпоинты (см. Docs/PROTOCOL.md):
  GET  /v1/health   -> {"ok", "model", "device", "warm"}
  POST /v1/detect   -> детекции одного JPEG (body: image/jpeg)

Запуск:
  python server.py                        # устройство: CUDA -> DirectML -> CPU
  python server.py --model yolov8n.onnx --device dml
  python server.py --host 0.0.0.0 --port 8000
"""

from __future__ import annotations

import argparse
import logging
import os
import socket
import threading
import time

# ultralytics при загрузке *.onnx проверяет зависимости (onnx/onnxruntime) и
# может авто-установить CPU-сборку 'onnxruntime' ПОВЕРХ 'onnxruntime-directml':
# файлы двух пакетов накладываются и import onnxruntime ломается. Все его
# авто-установки отключаем — окружение ставится вручную (requirements.txt).
os.environ.setdefault("ULTRALYTICS_SKIP_REQUIREMENTS_CHECKS", "1")

import cv2
import numpy as np
from fastapi import FastAPI, Request
from fastapi.concurrency import run_in_threadpool
from fastapi.responses import JSONResponse
import uvicorn

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(message)s",
)
log = logging.getLogger("argus-server")

app = FastAPI(title="Argus Inference Server", version="0.1.0")

_STATE = {
    "model": None,          # ultralytics.YOLO
    "model_name": "-",
    "device": "cpu",
    "lock": threading.Lock(),
    "warm": False,
    "last_conf": 0.35,
    "person_only": True,
}


def _pick_device() -> str:
    """CUDA (NVIDIA) -> DirectML (AMD/любая DX12-карта) -> CPU."""
    try:
        import torch  # noqa: PLC0415

        if torch.cuda.is_available():
            return "cuda:0"
    except Exception:  # noqa: BLE001
        pass
    try:
        import onnxruntime as ort  # noqa: PLC0415

        if "DmlExecutionProvider" in ort.get_available_providers():
            return "dml"
    except Exception:  # noqa: BLE001
        pass
    return "cpu"


def _enable_dml_provider() -> bool:
    """DirectML для ONNX-инференса (AMD RX и любые DX12-карты, Windows).

    ultralytics при загрузке *.onnx запрашивает у onnxruntime только
    CUDA/CPU-провайдеры (ultralytics/nn/backends/onnx.py), ветки для
    DmlExecutionProvider там нет — без этой обёртки модель считалась бы
    на CPU даже при установленном onnxruntime-directml. Поэтому при
    device=dml оборачиваем onnxruntime.InferenceSession: если запрошен
    CPU-only список провайдеров, подставляем DirectML с фолбэком на CPU.
    """
    import onnxruntime as ort  # noqa: PLC0415

    if "DmlExecutionProvider" not in ort.get_available_providers():
        log.warning("DmlExecutionProvider недоступен: onnxruntime без DirectML?")
        return False
    if getattr(ort.InferenceSession, "_argus_dml", False):
        return True  # уже обёрнуто

    original = ort.InferenceSession

    def session_with_dml(*args, **kwargs):
        if len(args) > 3:  # нестандартный вызов — не вмешиваемся
            return original(*args, **kwargs)
        providers = kwargs.pop("providers", args[2] if len(args) >= 3 else None)
        if providers is None or list(providers) == ["CPUExecutionProvider"]:
            providers = ["DmlExecutionProvider", "CPUExecutionProvider"]
        session = original(*args[:2], providers=providers, **kwargs)
        log.info("ONNX-сессия: провайдеры %s", session.get_providers())
        return session

    session_with_dml._argus_dml = True
    ort.InferenceSession = session_with_dml
    return True


def _load_model(path: str, device: str) -> None:
    """Загрузка YOLO (ultralytics). Для dml требуется *.onnx."""
    from ultralytics import YOLO  # noqa: PLC0415

    if device == "dml" and not _enable_dml_provider():
        log.warning("DirectML недоступен — переключаюсь на cpu")
        device = "cpu"

    model_path = path
    if device == "dml" and not path.endswith(".onnx"):
        base = YOLO(path)
        out = base.export(format="onnx", imgsz=640)   # экспорт один раз
        model_path = str(out)
        log.info("экспортирована ONNX-модель: %s", model_path)

    model = YOLO(model_path)
    # .to() в ultralytics допустим только для *.pt: экспортированные форматы
    # (onnx и т.п.) ругаются "should be a *.pt PyTorch model".
    if device != "dml" and not model_path.endswith((".onnx", ".engine", ".tnn")):
        model.to(device)

    _STATE["model"] = model
    _STATE["model_name"] = model_path
    _STATE["device"] = device
    log.info("модель загружена: %s @ %s", model_path, device)

    # Прогрев: DML-сессия и шейдеры создаются при ПЕРВОМ predict (~2-3 с).
    # Без прогрева первый запрос клиента упирается в его read-таймаут
    # (у Argus request_timeout_ms=2000 -> ~3 с) и соединение «рвётся».
    # Гоняем фиктивный кадр на старте — дальше все запросы быстрые.
    try:
        import numpy as np  # noqa: PLC0415

        t0 = time.perf_counter()
        model.predict(np.zeros((480, 640, 3), dtype=np.uint8),
                      conf=0.9, verbose=False)
        log.info("модель прогрета за %.1f с", time.perf_counter() - t0)
        _STATE["warm"] = True
    except Exception as exc:  # noqa: BLE001
        log.warning("прогрев не удался (%s) — первый запрос будет медленным", exc)


def _to_np(x) -> np.ndarray:
    return x.cpu().numpy() if hasattr(x, "cpu") else np.asarray(x)


def _detect_array(img: np.ndarray) -> dict:
    """Детекция BGR-массива -> фрагмент ответа протокола (боксы в px кадра)."""
    t0 = time.perf_counter()
    model = _STATE["model"]
    classes = [0] if _STATE["person_only"] else None   # COCO: 0 = person
    results = model.predict(
        img, conf=_STATE["last_conf"], iou=0.45,
        classes=classes, verbose=False,
    )
    inference_ms = (time.perf_counter() - t0) * 1000.0

    detections = []
    if results:
        r = results[0]
        boxes = getattr(r, "boxes", None)
        if boxes is not None and len(boxes) > 0:
            xyxy = _to_np(boxes.xyxy)
            confs = _to_np(boxes.conf)
            clss = _to_np(boxes.cls)
            names = getattr(r, "names", {})
            for (x1, y1, x2, y2), conf, cls in zip(xyxy, confs, clss):
                detections.append({
                    "x": float(x1), "y": float(y1),
                    "w": float(x2 - x1), "h": float(y2 - y1),
                    "conf": float(conf),
                    "cls": int(cls),
                    "label": str(names.get(int(cls), str(int(cls)))),
                })
    return {"inference_ms": inference_ms, "detections": detections}

@app.get("/v1/health")
def health() -> dict:
    return {
        "ok": _STATE["model"] is not None,
        "model": _STATE["model_name"],
        "device": _STATE["device"],
        "warm": _STATE["warm"],
    }


@app.post("/v1/detect")
async def detect(request: Request) -> JSONResponse:
    body = await request.body()
    if not body:
        return JSONResponse({"ok": False, "error": "empty body"}, status_code=400)

    camera = request.headers.get("X-Argus-Camera", "?")
    buf = np.frombuffer(body, dtype=np.uint8)
    img = cv2.imdecode(buf, cv2.IMREAD_COLOR)
    if img is None:
        return JSONResponse({"ok": False, "error": "bad jpeg"}, status_code=400)

    h, w = img.shape[:2]
    # Один инференс за раз: GPU-модель гонять конкурентно бессмысленно,
    # сериализуем обращения к модели.
    # ВАЖНО: инференс уводим в threadpool (run_in_threadpool). Раньше модель
    # считалась прямо в async-эндпоинте и БЛОКИРОВАЛА event loop uvicorn:
    # пока шёл долгий predict (прогрев DirectML и т.п.), зависали ВСЕ
    # запросы, включая /v1/health — клиент Argus при этом выглядел
    # «зависшим» на кнопке Проверить/Применить.
    with _STATE["lock"]:
        try:
            payload = await run_in_threadpool(_detect_array, img)
        except Exception as exc:  # noqa: BLE001
            log.exception("detect failed: %s", exc)
            return JSONResponse({"ok": False, "error": str(exc)}, status_code=500)

    _STATE["warm"] = True
    response = {
        "ok": True,
        "model": _STATE["model_name"],
        "device": _STATE["device"],
        "camera": camera,
        "width": int(w),
        "height": int(h),
    }
    response.update(payload)
    return JSONResponse(response)


def _lan_ips() -> list[str]:
    """Все IPv4-адреса этого ПК (кроме loopback) — чтобы не угадывать,
    какой IP вводить в Argus при подключении по LAN/Radmin VPN."""
    ips: set[str] = set()
    try:
        for ip in socket.gethostbyname_ex(socket.gethostname())[2]:
            if not ip.startswith("127."):
                ips.add(ip)
    except OSError:
        pass
    try:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        s.settimeout(0)
        s.connect(("8.8.8.8", 80))  # никакие пакеты не отправляются
        ips.add(s.getsockname()[0])
        s.close()
    except OSError:
        pass
    return sorted(ips)


def main() -> None:
    parser = argparse.ArgumentParser(description="Argus Inference Server")
    parser.add_argument("--model", default="yolov8n.pt",
                        help="модель: yolov8n.pt | yolov8s.pt | *.onnx")
    parser.add_argument("--device", default=None,
                        help="cuda:0 | dml | cpu (по умолчанию авто)")
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--conf", type=float, default=0.35,
                        help="порог уверенности на сервере")
    parser.add_argument("--all-classes", action="store_true",
                        help="искать не только людей")
    args = parser.parse_args()

    device = args.device or _pick_device()
    log.info("выбрано устройство: %s", device)
    _STATE["last_conf"] = args.conf
    _STATE["person_only"] = not args.all_classes
    _load_model(args.model, device)

    log.info("Argus server: http://%s:%d/v1/health", args.host, args.port)
    lan = _lan_ips()
    if lan:
        log.info("адреса этого ПК для подключения из Argus (URL сервера):")
        for ip in lan:
            log.info("  http://%s:%d", ip, args.port)
    else:
        log.warning("не удалось определить LAN-адрес; попробуйте ipconfig")
    if os.name == "nt":
        log.info("если Argus не подключается даже в локальной сети — "
                 "разрешите порт %d в Windows Firewall (на этом ПК):", args.port)
        log.info('  netsh advfirewall firewall add rule name="Argus Server" '
                 'dir=in action=allow protocol=TCP localport=%d', args.port)
    uvicorn.run(app, host=args.host, port=args.port, log_level="info")


if __name__ == "__main__":
    main()