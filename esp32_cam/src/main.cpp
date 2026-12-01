#include <Arduino.h>
#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_camera.h>
#include <esp_http_server.h>

#include "secrets.h"
// --- Пины AI-Thinker ESP32-CAM -------------------------------------------------
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

// --- Настройки по умолчанию (меняются через /set) -------------------------------
static framesize_t g_frame_size = FRAMESIZE_VGA;  // VGA: sweet spot WiFi
static int g_quality = 12;                        // 4..63 (меньше = лучше)
static int g_fps = 10;
static httpd_handle_t g_server = nullptr;

static const char kBeaconFmt[] =
    "{\"beacon\":\"argus-cam\",\"name\":\"%s\",\"port\":80,\"fw\":\"1.0\"}";

// ---------------------------------------------------------------------------
static void initCamera() {
    camera_config_t cfg = {};
    cfg.ledc_channel = LEDC_CHANNEL_0;
    cfg.ledc_timer    = LEDC_TIMER_0;
    cfg.pin_pwdn      = PWDN_GPIO_NUM;
    cfg.pin_reset     = RESET_GPIO_NUM;
    cfg.pin_xclk      = XCLK_GPIO_NUM;
    cfg.pin_sccb_sda  = SIOD_GPIO_NUM;
    cfg.pin_sccb_scl  = SIOC_GPIO_NUM;
    cfg.pin_d7        = Y9_GPIO_NUM;
    cfg.pin_d6        = Y8_GPIO_NUM;
    cfg.pin_d5        = Y7_GPIO_NUM;
    cfg.pin_d4        = Y6_GPIO_NUM;
    cfg.pin_d3        = Y5_GPIO_NUM;
    cfg.pin_d2        = Y4_GPIO_NUM;
    cfg.pin_d1        = Y3_GPIO_NUM;
    cfg.pin_d0        = Y2_GPIO_NUM;
    cfg.pin_vsync     = VSYNC_GPIO_NUM;
    cfg.pin_href      = HREF_GPIO_NUM;
    cfg.pin_pclk      = PCLK_GPIO_NUM;
    cfg.xclk_freq_hz  = 20000000;
    cfg.pixel_format  = PIXFORMAT_JPEG;          // MJPEG-камера «из коробки»
    cfg.grab_mode     = CAMERA_GRAB_LATEST;      // всегда свежий кадр, без очередей

    if (psramFound()) {
        cfg.frame_size  = FRAMESIZE_UXGA;        // максимум при init, ниже урежем
        cfg.fb_count    = 2;                     // двойной буфер: стрим без рваний
        cfg.fb_location = CAMERA_FB_IN_PSRAM;
    } else {
        cfg.frame_size  = FRAMESIZE_QVGA;
        cfg.fb_count    = 1;
        cfg.fb_location = CAMERA_FB_IN_DRAM;
    }

    const esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        Serial.printf("[cam] init error: 0x%x (питание? brownout?)\r\n", err);
        return;
    }
    sensor_t* s = esp_camera_sensor_get();
    if (s) {
        s->set_framesize(s, g_frame_size);
        s->set_quality(s, g_quality);
    }
    Serial.printf("[cam] ok, PSRAM=%d\r\n", (int)psramFound());
}

// --- HTTP: /status -------------------------------------------------------------
static esp_err_t handlerStatus(httpd_req_t* req) {
    char body[192];
    const int n = snprintf(body, sizeof(body),
                           "{\"name\":\"%s\",\"ip\":\"%s\",\"quality\":%d,"
                           "\"fps\":%d,\"psram\":%s}",
                           CAMERA_NAME, WiFi.localIP().toString().c_str(),
                           g_quality, g_fps,
                           psramFound() ? "true" : "false");
    httpd_resp_set_type(req, HTTPD_TYPE_JSON);
    httpd_resp_send(req, body, n);
    return ESP_OK;
}

// --- HTTP: /snapshot -------------------------------------------------------------
static esp_err_t handlerSnapshot(httpd_req_t* req) {
    camera_fb_t* fb = esp_camera_fb_get();
    if (!fb) return ESP_FAIL;
    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_send(req, (const char*)fb->buf, fb->len);
    esp_camera_fb_return(fb);
    return ESP_OK;
}

// --- HTTP: /stream — multipart/x-mixed-replace --------------------------------------
static esp_err_t handlerStream(httpd_req_t* req) {
    Serial.println("[stream] start");
    char header[128];  // заголовок части ~70+ байт: в 64 не влезал, усечение ломало стрим

    httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=argusframe");  // MJPEG-стрим
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");

    // httpd у ESP32 однопоточный: стрим занимает воркер целиком, и пока
    // кто-то держит /stream (например, открытая вкладка браузера), сервер
    // не отвечает никому другому. Ограничиваем сеанс — воркер регулярно
    // освобождается, Argus переподключается сам и незаметно для пользователя.
    const size_t sessionStart = millis();
    constexpr uint32_t kMaxSessionMs = 60 * 1000;
    size_t last = millis();
    while (millis() - sessionStart < kMaxSessionMs) {
        camera_fb_t* fb = esp_camera_fb_get();
        if (!fb) break;

        const int hn = snprintf(header, sizeof(header),
                                 "\r\n--argusframe\r\nContent-Type: image/jpeg\r\n"
                                 "Content-Length: %u\r\n\r\n",
                                 (unsigned)fb->len);
        if (httpd_resp_send_chunk(req, header, hn) != ESP_OK ||
            httpd_resp_send_chunk(req, (const char*)fb->buf, fb->len) != ESP_OK) {
            esp_camera_fb_return(fb);
            break;  // клиент ушёл
        }
        esp_camera_fb_return(fb);

        // Плавный темп (не грузим WiFi сверх нужного).
        const size_t nowMs = millis();
        const int wantDelay = 1000 / (g_fps > 0 ? g_fps : 10);
        const int spent = (int)(nowMs - last);
        if (spent < wantDelay) delay(wantDelay - spent);
        last = millis();
    }
    Serial.println("[stream] stop");
    return ESP_OK;
}

// --- HTTP: /set — размер/качество/темп -----------------------------------------------
static esp_err_t handlerSet(httpd_req_t* req) {
    char query[128] = {0};
    if (strlen(req->uri) > 5) {
        strncpy(query, req->uri + 5, sizeof(query) - 1);  // после "/set?"
    }
    char val[24];
    auto param = [&](const char* key) -> bool {
        const char* p = strstr(query, key);
        if (!p) return false;
        p += strlen(key);
        size_t i = 0;
        while (*p && *p != '&' && i < sizeof(val) - 1) {
            val[i++] = *p++;
        }
        val[i] = 0;
        return true;
    };

    if (param("size=")) {
        struct { const char* name; framesize_t fs; } sizes[] = {
            {"QVGA", FRAMESIZE_QVGA}, {"CIF", FRAMESIZE_CIF},
            {"VGA", FRAMESIZE_VGA},   {"SVGA", FRAMESIZE_SVGA},
            {"XGA", FRAMESIZE_XGA},   {"HD", FRAMESIZE_HD},
            {"SXGA", FRAMESIZE_SXGA}, {"UXGA", FRAMESIZE_UXGA},
        };
        for (auto& e : sizes) {
            if (strcmp(val, e.name) == 0) {
                g_frame_size = e.fs;
                sensor_t* s = esp_camera_sensor_get();
                if (s) s->set_framesize(s, g_frame_size);
                break;
            }
        }
    }
    if (param("quality=")) {
        const int q = atoi(val);
        if (q >= 4 && q <= 63) {
            g_quality = q;
            sensor_t* s = esp_camera_sensor_get();
            if (s) s->set_quality(s, g_quality);
        }
    }
    if (param("fps=")) {
        const int f = atoi(val);
        if (f >= 1 && f <= 30) g_fps = f;
    }
    httpd_resp_set_type(req, HTTPD_TYPE_JSON);
    httpd_resp_send(req, "{\"ok\":true}", 11);
    return ESP_OK;
}

// --- HTTP сервер ----------------------------------------------------------------
static void startServer() {
    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.server_port      = 80;
    cfg.ctrl_port        = 32468;    // не пересекаться со стандартным
    cfg.stack_size       = 1024 * 6; // стрим в задаче: стек потолще
    cfg.max_uri_handlers = 8;

    if (httpd_start(&g_server, &cfg) != ESP_OK) {
        Serial.println("[http] start FAILED");
        return;
    }
    httpd_uri_t status = {};
    status.uri = "/status";
    status.method = HTTP_GET;
    status.handler = handlerStatus;
    httpd_uri_t snap = {};
    snap.uri = "/snapshot";
    snap.method = HTTP_GET;
    snap.handler = handlerSnapshot;
    httpd_uri_t stream = {};
    stream.uri = "/stream";
    stream.method = HTTP_GET;
    stream.handler = handlerStream;
    httpd_uri_t setr = {};
    setr.uri = "/set";
    setr.method = HTTP_GET;
    setr.handler = handlerSet;

    httpd_register_uri_handler(g_server, &status);
    httpd_register_uri_handler(g_server, &snap);
    httpd_register_uri_handler(g_server, &stream);
    httpd_register_uri_handler(g_server, &setr);
}

// --- UDP-маячок (автообнаружение из Argus) -------------------------------------------
static void beaconTask(void*) {
    constexpr uint16_t kBeaconPort = 50505;
    constexpr uint32_t kDelayMs = 2000;
    WiFiUDP udp;
    udp.begin(kBeaconPort);  // сокет открываем один раз: без begin() пакеты не уходят
    while (true) {
        if (WiFi.status() == WL_CONNECTED) {
            char msg[128];
            const int n = snprintf(msg, sizeof(msg), kBeaconFmt, CAMERA_NAME);
            udp.beginPacket(IPAddress(255, 255, 255, 255), kBeaconPort);
            udp.write((const uint8_t*)msg, (size_t)n);
            udp.endPacket();
        }
        vTaskDelay(pdMS_TO_TICKS(kDelayMs));
    }
}

// ---------------------------------------------------------------------------
void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.printf("\r\n=== Argus ESP32-CAM (%s) ===\r\n", CAMERA_NAME);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print("[wifi] connect");
    int wait = 0;
    while (WiFi.status() != WL_CONNECTED && wait < 40) {
        delay(500);
        Serial.print('.');
        ++wait;
    }
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("\r\n[wifi] FAILED (проверьте secrets.h)");
        return;
    }
    Serial.printf("\r\n[wifi] ok, ip=%s\r\n", WiFi.localIP().toString().c_str());
    WiFi.setSleep(false);  // иначе Wi-Fi power-save дёргает поток

    initCamera();
    startServer();

    xTaskCreatePinnedToCore(beaconTask, "beacon", 4096, nullptr, 1, nullptr, 0);
    Serial.println("[ready] stream: http://" + WiFi.localIP().toString() + "/stream");
}

void loop() {
    // Всё живёт в задачах HTTP-сервера; не душим watchdog.
    delay(1000);
}