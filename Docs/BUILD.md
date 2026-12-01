# Argus — сборка (Windows)

Поддерживаемые компиляторы: **clang-cl** (основной, проект) и **MSVC**.
Требуется **CMake ≥ 3.24**, **Ninja** (или VS-генератор), **Python 3.9+**
(только для сервера).

## 1. Зависимости

Все библиотеки скачиваются и собираются автоматически через FetchContent
при первой конфигурации (~5–15 минут, потом кэшируется):

SDL2, SDL2_ttf (+freetype), libjpeg-turbo, Dear ImGui, cpp-httplib,
nlohmann/json, toml++, doctest.

> **NASM** (не обязателен): с ним libjpeg-turbo собирается с SIMD — декод
> в 2–4 раза быстрее. Поставить: `winget install nasm` (перезапустить
> консеку), затем переконфигурировать. Без NASM всё работает, просто медленнее.

## 2. Конфигурация и сборка

> Быстрый путь: в корне лежит **`build.cmd`** — configure + build (Release,
> clang-cl + Ninja, из окружения VS2022). Лог: `cmake-build.log`.

### CLion
1. `File → Open` → корень проекта.
2. Toolchain: Visual Studio (clang-cl) или CLang-cl; CMake-профиль — по умолчанию.
3. Reload/Build. Цели: `argus` (приложение), `argus_tests` (тесты).

### Командная строка (Ninja + clang-cl из VS environment)

```powershell
# из «x64 Native Tools Command Prompt» (или PowerShell с vcvars):
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl
cmake --build build -j
.\build\apps\sentinel\argus.exe --demo
```

### Visual Studio (MSVC)

```powershell
cmake -B build-vs -G "Visual Studio 17 2022" -A x64
cmake --build build-vs --config Release -j
.\build-vs\apps\sentinel\Release\argus.exe --demo
```

## 3. Опции CMake

| Опция | По умолчанию | Что делает |
|---|---|---|
| `ARGUS_BUILD_APP` | ON | собирать приложение `argus` |
| `ARGUS_BUILD_TESTS` | ON | собирать `argus_tests` (ctest) |
| `ARGUS_WARNINGS_AS_ERRORS` | OFF | предупреждения = ошибки |

## 4. Тесты

```powershell
ctest --test-dir build --output-on-failure     # или ctest --test-dir build-vs -C Release
```

## 5. Запуск

| Задача | Команда |
|---|---|
| Демо (без камер и сервера) | `argus --demo` |
| Список USB-камер | `argus --list-cameras` |
| Подключить сервер распознавания | `argus --server http://IP:8000` |
| Добавить MJPEG-камеру | `argus --camera http://IP:81/stream` |
| Свой конфиг | `argus -c путь/к/config.toml` |

Приложение ждёт `config/default.toml` **относительно текущего каталога** —
запускайте из корня репозитория (в CLion/VS рабочий каталог настроен).

## 6. Сервер распознавания (Python)

```powershell
cd python\inference_server
python -m venv .venv
.venv\Scripts\activate
pip install -r requirements.txt
python server.py --host 0.0.0.0 --model yolov8n.pt
```

* Устройство выбирается автоматически: CUDA → **DirectML** (AMD/RX, Windows)
  → CPU. Проверить: `curl http://127.0.0.1:8000/v1/health`.
* Через **Radmin VPN**: разрешить порт 8000 в брандмауэре Windows для
  адаптера Radmin; клиенту дать `http://<radmin-ip>:8000`.

## 7. Возможные проблемы

| Симптом | Решение |
|---|---|
| Первая configure «зависла» на FetchContent | качается из сети; смотрите `build/_deps`; прокси? `set HTTP(S)_PROXY` |
| `NASM not found` | предупреждение ожидаемо; для скорости поставьте NASM и переконфигурируйте |
| Нет окна при запуске из терминала | запущено из каталога без `config/`; пользуйтесь `--demo` из корня |
| `listUsbCameras` пуст, камера есть | камера занята другим приложением (Zoom/OBS); MF её не даст |
| ImGui-панель перехватывает мышь | так задумано: клик по сцене работает вне панели (F1 скрывает) |