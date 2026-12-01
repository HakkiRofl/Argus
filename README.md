# Argus — система распознавания и «наведения» на людей

Приложение на ПК наводится на людей с одной или нескольких камер:
анимации захвата, ведения цели, кино-зум, «стена людей» из живых кропов.
Слабый ноутбук рисует картинку, распознавание делает **отдельный модуль** —
Python-сервер с YOLO на мощном ПК (сети уходят только уменьшенные JPEG,
не кадры целиком). ESP32-CAM подключается как «универсальная» HTTP-камера
и обнаруживается автоматически.

```
┌──────────► docs: Docs/ARCHITECTURE.md — устройство системы
│             Docs/DECISIONS.md  — журнал архитектурных решений (справка)
│             Docs/BUILD.md     — как собрать
│             Docs/PROTOCOL.md  — протокол клиент↔сервер
│             Docs/CONFIG.md    — все ключи config/default.toml
```

## Быстрый старт

### 1. Собрать (Windows, clang-cl или MSVC)

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
```

Первая конфигурация скачает зависимости через FetchContent
(SDL2, SDL_ttf, libjpeg-turbo, Dear ImGui, cpp-httplib, toml++, doctest)
— это ~5–15 минут один раз. Подробности и требования: **Docs/BUILD.md**.

### 2. Демо без камер и сервера

```powershell
.\build\apps\sentinel\argus.exe --demo
```

Появится синтетическая сцена с движущимися «людьми», на которых система
наводится так же, как на настоящих: скобки захвата, ведение, зум, стена людей.
Клавиши: `1/2/3` — режимы, `Space` — зум, `Tab` — камера, `F1` — панель.

### 3. Реальное распознавание (два компьютера)

**На мощном ПК (сервер, напр. RX 9070 XT):**

```powershell
cd python\inference_server
pip install -r requirements.txt
python server.py --host 0.0.0.0
```

Сервер сам выберет CUDA → DirectML (AMD) → CPU. Проверка:
`http://<ip-мощного-ПК>:8000/v1/health`.

**На ноутбуке (клиент):** запустить Argus и указать адрес сервера:

```powershell
argus.exe --server http://<ip-мощного-ПК>:8000
```

или вписать URL в панели (F1 → «URL сервера»). Машины соединяются
Radmin VPN / LAN — идёт **~10–20 КБ на кадр** (см. `max_send_width`),
а не видеопоток.

### 4. ESP32-CAM

Прошивка и руководство: [`esp32_cam/README.md`](esp32_cam/README.md).
После прошивки камера сама появится в панели Argus («Найдено в сети»).

## Структура

```
include/sentinel/   публичные заголовки ядра
src/                ядро: capture/ media/ detect/ tracking/ targeting/
                    render/ discovery/ app/ util/ config
apps/sentinel/     исполняемое приложение (main)
tests/              юнит-тесты (doctest): ctest
python/inference_server/  сервер распознавания (FastAPI + YOLO)
esp32_cam/          прошивка камеры (PlatformIO/Arduino) + руководство
config/default.toml конфигурация
Docs/               архитектура, решения (ADR), сборка, протокол
```

## Тесты

```powershell
ctest --test-dir build --output-on-failure
```

## Лицензия и авторство

Учебный проект ГПО-2026. Все сторонние библиотеки — FetchContent с
официальных репозиториев (их лицензии — в соответствующих проектах).