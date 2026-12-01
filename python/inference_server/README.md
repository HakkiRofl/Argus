# Argus Inference Server

Сервер распознавания людей — **отдельный модуль** системы (ТЗ). Ставится на
мощный ПК с видеокартой; к нему подключается приложение Argus с ноутбука
(Radmin VPN / LAN). Полный протокол: `Docs/PROTOCOL.md`.

## Установка

```powershell
python -m venv .venv
.venv\Scripts\activate
pip install -r requirements.txt
```

`ultralytics` скачает веса YOLO при первом запуске (при наличии интернета).

## Запуск

```powershell
python server.py                       # авто: CUDA -> DirectML -> CPU
python server.py --model yolov8s.pt    # модель побольше (мощный GPU)
python server.py --device dml          # принудительно DirectML (AMD/RX)
python server.py --host 0.0.0.0 --port 8000
```

Проверка: `curl http://127.0.0.1:8000/v1/health`.

## GPU на Windows

| Карта | Что ставится | Устройство |
|---|---|---|
| NVIDIA | `torch` + CUDA (см. pytorch.org) | `cuda:0` (авто) |
| **AMD (RX 9070 XT и др.)** | `onnxruntime-directml` (в requirements) | `dml` (авто, ONNX) |
| любое CPU | — | `cpu` |

DirectML требует ONNX-модель: сервер сам экспортирует `*.pt -> *.onnx`
при первом старте (`--model yolov8n.pt` → рядом появится `yolov8n.onnx`).

⚠ **Два пакета `onnxruntime*` ставить вместе нельзя**: `onnxruntime` (CPU)
и `onnxruntime-directml` накладывают друг на друга файлы, после чего
`import onnxruntime` падает с `ImportError: set_default_logger_callback`
и сервер молча уходит на CPU. Проверка/лечение:

```powershell
pip uninstall -y onnxruntime onnxruntime-directml
pip install --no-deps onnxruntime-directml==1.24.4
python -c "import onnxruntime as ort; print(ort.get_available_providers())"
# должно быть: ['DmlExecutionProvider', 'CPUExecutionProvider']
```

Проверить, что инференс действительно на GPU, можно по логам сервера:
при старте печатается `ONNX-сессия: провайдеры ['DmlExecutionProvider', ...]`,
а `/v1/health` отвечает `"device": "dml"`.

## Через Radmin VPN

1. Обе машины — в одной сети Radmin.
2. На сервере: разрешить входящие TCP:8000 в брандмауэре Windows
   (профиль «Частная» для адаптера Radmin).
3. `python server.py --host 0.0.0.0` (слушает все интерфейсы).
4. На ноутбуке указать `http://<radmin-ip-сервера>:8000`.

## Нагрузка

При частоте ≤8 запросов/с/камера и кадрах ~480px JPEG: **~160–400 КБ/с**
на две камеры — несопоставимо меньше, чем передача видео целиком.