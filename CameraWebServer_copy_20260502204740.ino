#include <Arduino.h>
#include "esp_camera.h"
#include <WiFi.h>
#include <ArduinoOTA.h>

// ===========================
// Select camera model in board_config.h
// ===========================
#include "board_config.h"

// ===========================
// Enter your WiFi credentials
// ===========================
const char *ssid = "kracken5G";
const char *password = "6260302033";

// Per-attempt timeout (ms) and max attempts before falling back to SoftAP.
// Per-attempt timeout (ms) and max attempts before falling back to SoftAP.
static const unsigned long WIFI_CONNECT_TIMEOUT_MS = 30000;
static const int WIFI_MAX_ATTEMPTS = 3;
// Wait briefly at boot to allow RF and PSRAM to settle before scanning/connecting.
static const unsigned long BOOT_SETTLE_MS = 2000;
// Time to scan for available networks before attempting to connect.
static const unsigned long SCAN_TIMEOUT_MS = 15000;
static const char *fallbackApSsid = OTA_HOSTNAME;
static const char *fallbackApPassword = "12345678";

void startCameraServer();
void setupLedFlash();
bool executeReflexCommand(const char *cmd);

static void setupOTA() {
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);

  ArduinoOTA
    .onStart([]() {
      Serial.println("OTA start");
    })
    .onEnd([]() {
      Serial.println("OTA end");
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      Serial.printf("OTA progress: %u%%\r", (progress * 100U) / total);
    })
    .onError([](ota_error_t error) {
      Serial.printf("OTA error[%u]\n", error);
    });

  ArduinoOTA.begin();
  Serial.printf("OTA ready on %s\n", OTA_HOSTNAME);
}

static void handleSerialCommands() {
  static char line[40];
  static size_t pos = 0;

  while (Serial.available() > 0) {
    char ch = (char)Serial.read();
    if (ch == '\r' || ch == '\n') {
      if (pos > 0) {
        line[pos] = 0;
        bool ok = executeReflexCommand(line);
        Serial.printf("CMD:%s => %s\n", line, ok ? "OK" : "ERR");
        pos = 0;
      }
      continue;
    }

    if (pos < sizeof(line) - 1) {
      line[pos++] = ch;
    }
  }
}

void setup() {
  Serial.begin(115200);
  Serial.setDebugOutput(true);
  Serial.println();

  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = CAMERA_STREAM_XCLK_HZ;
  config.frame_size = CAMERA_STREAM_FRAMESIZE;
  config.pixel_format = PIXFORMAT_JPEG;  // for streaming
  //config.pixel_format = PIXFORMAT_RGB565; // for face detection/recognition
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.jpeg_quality = CAMERA_STREAM_JPEG_QUALITY;
  config.fb_count = 1;

  // if PSRAM IC present, init with UXGA resolution and higher JPEG quality
  //                      for larger pre-allocated frame buffer.
  if (config.pixel_format == PIXFORMAT_JPEG) {
    if (psramFound()) {
      config.jpeg_quality = CAMERA_STREAM_JPEG_QUALITY;
      config.fb_count = CAMERA_STREAM_FB_COUNT_PSRAM;
      config.grab_mode = CAMERA_GRAB_LATEST;
    } else {
      // Limit the frame size when PSRAM is not available
      config.frame_size = CAMERA_STREAM_FRAMESIZE;
      config.fb_location = CAMERA_FB_IN_DRAM;
      config.fb_count = CAMERA_STREAM_FB_COUNT_DRAM;
    }
  } else {
    // Best option for face detection/recognition
    config.frame_size = FRAMESIZE_240X240;
#if CONFIG_IDF_TARGET_ESP32S3
    config.fb_count = 2;
#endif
  }

#if defined(CAMERA_MODEL_ESP_EYE)
  pinMode(13, INPUT_PULLUP);
  pinMode(14, INPUT_PULLUP);
#endif

  // camera init
  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed with error 0x%x", err);
    return;
  }

  sensor_t *s = esp_camera_sensor_get();
  // initial sensors are flipped vertically and colors are a bit saturated
  if (s->id.PID == OV3660_PID) {
    s->set_vflip(s, 1);        // flip it back
    s->set_brightness(s, 1);   // up the brightness just a bit
    s->set_saturation(s, -2);  // lower the saturation
  }
  // drop down frame size for higher initial frame rate
  if (config.pixel_format == PIXFORMAT_JPEG) {
    s->set_framesize(s, CAMERA_STREAM_FRAMESIZE);
    s->set_quality(s, CAMERA_STREAM_JPEG_QUALITY);
  }

#if defined(CAMERA_MODEL_M5STACK_WIDE) || defined(CAMERA_MODEL_M5STACK_ESP32CAM)
  s->set_vflip(s, 1);
  s->set_hmirror(s, 1);
#endif

#if defined(CAMERA_MODEL_ESP32S3_EYE)
  s->set_vflip(s, 1);
#endif

// Setup LED FLash if LED pin is defined in camera_pins.h
#if defined(LED_GPIO_NUM)
  setupLedFlash();
#endif

  // Allow hardware to settle
  delay(BOOT_SETTLE_MS);

#if SOFTAP_ONLY_MODE
  WiFi.mode(WIFI_AP);
  WiFi.softAP(fallbackApSsid, fallbackApPassword);
  Serial.println("SoftAP-only mode enabled");
  Serial.print("AP SSID: ");
  Serial.println(fallbackApSsid);
  Serial.print("AP IP: ");
  Serial.println(WiFi.softAPIP());
#else
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);

  Serial.print("WiFi connecting to '");
  Serial.print(ssid);
  Serial.println("'");

  // Simple single attempt connect with blocking wait (like older working code)
  WiFi.begin(ssid, password);
  unsigned long wifiStart = millis();
  Serial.print("Connecting");
  while (WiFi.status() != WL_CONNECTED && (millis() - wifiStart) < WIFI_CONNECT_TIMEOUT_MS) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("");

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi connected");
    Serial.printf("IP: %s\n", WiFi.localIP().toString().c_str());
    Serial.printf("RSSI: %d dBm\n", WiFi.RSSI());
  } else {
    Serial.println("WiFi failed, starting fallback AP");
    WiFi.disconnect();
    WiFi.mode(WIFI_AP);
    WiFi.softAP(fallbackApSsid, fallbackApPassword);
    Serial.print("AP SSID: ");
    Serial.println(fallbackApSsid);
    Serial.print("AP IP: ");
    Serial.println(WiFi.softAPIP());
  }
#endif

#if ENABLE_OTA
  setupOTA();
#else
  Serial.println("OTA disabled by configuration");
#endif

  startCameraServer();

  IPAddress cameraIp = WiFi.softAPIP();
#if !SOFTAP_ONLY_MODE
  cameraIp = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP() : WiFi.softAPIP();
#endif
  Serial.print("Camera Ready! Use 'http://");
  Serial.print(cameraIp);
  Serial.println("' to connect");
}

void loop() {
  // Non-blocking command pump (camera server keeps running in background tasks)
#if ENABLE_OTA
  ArduinoOTA.handle();
#endif
  handleSerialCommands();
  delay(2);
}
