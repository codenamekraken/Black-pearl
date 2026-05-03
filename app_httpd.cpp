// Copyright 2015-2016 Espressif Systems (Shanghai) PTE LTD
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "Arduino.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_camera.h"
#include "img_converters.h"
#include "fb_gfx.h"
#include "esp32-hal-ledc.h"
#include "sdkconfig.h"
#include "camera_index.h"
#include "board_config.h"
#include <ctype.h>

#ifndef USE_PCA9685_SERVO
#define USE_PCA9685_SERVO 0
#endif

#if USE_PCA9685_SERVO
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>
#endif

static const int SERVO_PWM_HZ = 50;
static const int SERVO_MIN_US = 1000;
static const int SERVO_STOP_US = 1500;
static const int SERVO_MAX_US = 2000;
static const int SERVO_FRAME_US = 20000;  // 50 Hz period in microseconds

#if !defined(REFLEX_FINGER1_SERVO)
#define REFLEX_FINGER1_SERVO 1
#endif
#if !defined(REFLEX_FINGER2_SERVO)
#define REFLEX_FINGER2_SERVO 2
#endif
#if !defined(REFLEX_FINGER3_SERVO)
#define REFLEX_FINGER3_SERVO 3
#endif
#if !defined(REFLEX_WRIST_SERVO)
#define REFLEX_WRIST_SERVO -1
#endif

#if !defined(REFLEX_OPEN_ANGLE)
#define REFLEX_OPEN_ANGLE 25
#endif
#if !defined(REFLEX_GRAB_SMALL_ANGLE)
#define REFLEX_GRAB_SMALL_ANGLE 70
#endif
#if !defined(REFLEX_GRAB_MEDIUM_ANGLE)
#define REFLEX_GRAB_MEDIUM_ANGLE 105
#endif
#if !defined(REFLEX_GRAB_LARGE_ANGLE)
#define REFLEX_GRAB_LARGE_ANGLE 135
#endif
#if !defined(REFLEX_LEFT_ANGLE)
#define REFLEX_LEFT_ANGLE 60
#endif
#if !defined(REFLEX_RIGHT_ANGLE)
#define REFLEX_RIGHT_ANGLE 120
#endif
#if !defined(REFLEX_CENTER_ANGLE)
#define REFLEX_CENTER_ANGLE 90
#endif
#if !defined(REFLEX_CONTINUOUS_SERVO)
#define REFLEX_CONTINUOUS_SERVO -1
#endif
#if !defined(REFLEX_CONT_SPEED_FWD)
#define REFLEX_CONT_SPEED_FWD 70
#endif
#if !defined(REFLEX_CONT_SPEED_REV)
#define REFLEX_CONT_SPEED_REV -70
#endif

static const int SERVO_ANGLE_MIN_US = 500;
static const int SERVO_ANGLE_MAX_US = 2500;

#if USE_PCA9685_SERVO
#if !defined(PCA9685_I2C_ADDR)
#define PCA9685_I2C_ADDR 0x40
#endif
#if !defined(PCA9685_SDA_PIN)
#define PCA9685_SDA_PIN -1
#endif
#if !defined(PCA9685_SCL_PIN)
#define PCA9685_SCL_PIN -1
#endif
#if !defined(PCA9685_SERVO1_CH)
#define PCA9685_SERVO1_CH 0
#endif
#if !defined(PCA9685_SERVO2_CH)
#define PCA9685_SERVO2_CH 1
#endif
#if !defined(PCA9685_SERVO3_CH)
#define PCA9685_SERVO3_CH 2
#endif
#if !defined(PCA9685_SERVO4_CH)
#define PCA9685_SERVO4_CH -1
#endif
#if !defined(PCA9685_SERVO5_CH)
#define PCA9685_SERVO5_CH -1
#endif
#if !defined(PCA9685_SERVO6_CH)
#define PCA9685_SERVO6_CH -1
#endif

static const int kServoChannels[] = {
  PCA9685_SERVO1_CH,
  PCA9685_SERVO2_CH,
  PCA9685_SERVO3_CH,
  PCA9685_SERVO4_CH,
  PCA9685_SERVO5_CH,
  PCA9685_SERVO6_CH,
};
static const int kServoCount = sizeof(kServoChannels) / sizeof(kServoChannels[0]);
static int kServoSpeed[kServoCount] = {0};
static Adafruit_PWMServoDriver pca9685 = Adafruit_PWMServoDriver(PCA9685_I2C_ADDR);
#else
#if !defined(SERVO1_PIN)
#define SERVO1_PIN -1
#endif
#if !defined(SERVO2_PIN)
#define SERVO2_PIN -1
#endif
#if !defined(SERVO3_PIN)
#define SERVO3_PIN -1
#endif
#if !defined(SERVO4_PIN)
#define SERVO4_PIN -1
#endif
#if !defined(SERVO5_PIN)
#define SERVO5_PIN -1
#endif
#if !defined(SERVO6_PIN)
#define SERVO6_PIN -1
#endif

static const int kServoPins[] = {SERVO1_PIN, SERVO2_PIN, SERVO3_PIN, SERVO4_PIN, SERVO5_PIN, SERVO6_PIN};
static const int kServoCount = sizeof(kServoPins) / sizeof(kServoPins[0]);
static int kServoSpeed[kServoCount] = {0};
static const int SERVO_PWM_BITS = 16;
#endif

#if defined(ARDUINO_ARCH_ESP32) && defined(CONFIG_ARDUHAL_ESP_LOG)
#include "esp32-hal-log.h"
#endif

// LED FLASH setup
#if defined(LED_GPIO_NUM)
#define CONFIG_LED_MAX_INTENSITY 255

int led_duty = 0;
bool isStreaming = false;

#endif

typedef struct {
  httpd_req_t *req;
  size_t len;
} jpg_chunking_t;

#define PART_BOUNDARY "123456789000000000000987654321"
static const char *_STREAM_CONTENT_TYPE = "multipart/x-mixed-replace;boundary=" PART_BOUNDARY;
static const char *_STREAM_BOUNDARY = "\r\n--" PART_BOUNDARY "\r\n";
static const char *_STREAM_PART = "Content-Type: image/jpeg\r\nContent-Length: %u\r\nX-Timestamp: %d.%06d\r\n\r\n";

httpd_handle_t stream_httpd = NULL;
httpd_handle_t camera_httpd = NULL;

typedef struct {
  size_t size;   //number of values used for filtering
  size_t index;  //current value index
  size_t count;  //value count
  int sum;
  int *values;  //array to be filled with values
} ra_filter_t;

static ra_filter_t ra_filter;

static int servo_speed_to_pulse_us(int speed) {
  speed = constrain(speed, -100, 100);
  return map(speed, -100, 100, SERVO_MIN_US, SERVO_MAX_US);
}

static int servo_angle_to_pulse_us(int angle) {
  angle = constrain(angle, 0, 180);
  return map(angle, 0, 180, SERVO_ANGLE_MIN_US, SERVO_ANGLE_MAX_US);
}

static bool set_servo_speed(int servo_index, int speed);

static bool set_servo_angle(int servo_index, int angle) {
  if (servo_index < 0 || servo_index >= kServoCount) {
    return false;
  }

  int pulse_us = servo_angle_to_pulse_us(angle);

#if USE_PCA9685_SERVO
  int channel = kServoChannels[servo_index];
  if (channel < 0 || channel > 15) {
    return false;
  }
  int ticks = (pulse_us * 4096) / SERVO_FRAME_US;
  ticks = constrain(ticks, 0, 4095);
  pca9685.setPWM(channel, 0, ticks);
  return true;
#else
  int pin = kServoPins[servo_index];
  if (pin < 0) {
    return false;
  }
  int duty = (pulse_us * ((1 << SERVO_PWM_BITS) - 1)) / SERVO_FRAME_US;
  ledcWrite(pin, duty);
  return true;
#endif
}

static bool set_servo_angle_by_id(int servo_id_1to6, int angle) {
  if (servo_id_1to6 < 1) {
    return false;
  }
  return set_servo_angle(servo_id_1to6 - 1, angle);
}

static bool set_servo_speed_by_id(int servo_id_1to6, int speed) {
  if (servo_id_1to6 < 1) {
    return false;
  }
  return set_servo_speed(servo_id_1to6 - 1, speed);
}

static bool openHand() {
  bool ok = true;
  ok &= set_servo_angle_by_id(REFLEX_FINGER1_SERVO, REFLEX_OPEN_ANGLE);
  ok &= set_servo_angle_by_id(REFLEX_FINGER2_SERVO, REFLEX_OPEN_ANGLE);
  ok &= set_servo_angle_by_id(REFLEX_FINGER3_SERVO, REFLEX_OPEN_ANGLE);
  if (REFLEX_WRIST_SERVO > 0) {
    ok &= set_servo_angle_by_id(REFLEX_WRIST_SERVO, REFLEX_CENTER_ANGLE);
  }
  return ok;
}

static bool closeHand(int gripAngle) {
  bool ok = true;
  ok &= set_servo_angle_by_id(REFLEX_FINGER1_SERVO, gripAngle);
  ok &= set_servo_angle_by_id(REFLEX_FINGER2_SERVO, gripAngle);
  ok &= set_servo_angle_by_id(REFLEX_FINGER3_SERVO, gripAngle);
  return ok;
}

static bool moveLeft() {
  if (REFLEX_WRIST_SERVO <= 0) {
    return true;
  }
#if (REFLEX_CONTINUOUS_SERVO > 0) && (REFLEX_WRIST_SERVO == REFLEX_CONTINUOUS_SERVO)
  return set_servo_speed_by_id(REFLEX_CONTINUOUS_SERVO, REFLEX_CONT_SPEED_REV);
#else
  return set_servo_angle_by_id(REFLEX_WRIST_SERVO, REFLEX_LEFT_ANGLE);
#endif
}

static bool moveRight() {
  if (REFLEX_WRIST_SERVO <= 0) {
    return true;
  }
#if (REFLEX_CONTINUOUS_SERVO > 0) && (REFLEX_WRIST_SERVO == REFLEX_CONTINUOUS_SERVO)
  return set_servo_speed_by_id(REFLEX_CONTINUOUS_SERVO, REFLEX_CONT_SPEED_FWD);
#else
  return set_servo_angle_by_id(REFLEX_WRIST_SERVO, REFLEX_RIGHT_ANGLE);
#endif
}

static bool stopContinuous() {
  if (REFLEX_CONTINUOUS_SERVO <= 0) {
    return true;
  }
  return set_servo_speed_by_id(REFLEX_CONTINUOUS_SERVO, 0);
}

bool executeReflexCommand(const char *cmd) {
  if (!cmd || !cmd[0]) {
    return false;
  }

  char norm[24];
  size_t i = 0;
  for (; i < sizeof(norm) - 1 && cmd[i]; ++i) {
    norm[i] = (char)toupper((unsigned char)cmd[i]);
  }
  norm[i] = 0;

  if (!strcmp(norm, "OPEN")) {
    return openHand();
  }
  if (!strcmp(norm, "GRAB_SMALL")) {
    return closeHand(REFLEX_GRAB_SMALL_ANGLE);
  }
  if (!strcmp(norm, "GRAB_MEDIUM")) {
    return closeHand(REFLEX_GRAB_MEDIUM_ANGLE);
  }
  if (!strcmp(norm, "GRAB_LARGE")) {
    return closeHand(REFLEX_GRAB_LARGE_ANGLE);
  }
  if (!strcmp(norm, "LEFT")) {
    return moveLeft();
  }
  if (!strcmp(norm, "RIGHT")) {
    return moveRight();
  }
  if (!strcmp(norm, "FORWARD") || !strcmp(norm, "FWD") || !strcmp(norm, "CW")) {
    if (REFLEX_CONTINUOUS_SERVO <= 0) {
      return false;
    }
    return set_servo_speed_by_id(REFLEX_CONTINUOUS_SERVO, REFLEX_CONT_SPEED_FWD);
  }
  if (!strcmp(norm, "REVERSE") || !strcmp(norm, "REV") || !strcmp(norm, "CCW")) {
    if (REFLEX_CONTINUOUS_SERVO <= 0) {
      return false;
    }
    return set_servo_speed_by_id(REFLEX_CONTINUOUS_SERVO, REFLEX_CONT_SPEED_REV);
  }
  if (!strcmp(norm, "STOP")) {
    return stopContinuous();
  }
  return false;
}

static bool set_servo_speed(int servo_index, int speed) {
  if (servo_index < 0 || servo_index >= kServoCount) {
    return false;
  }

  speed = constrain(speed, -100, 100);
  kServoSpeed[servo_index] = speed;

#if USE_PCA9685_SERVO
  int channel = kServoChannels[servo_index];
  if (channel < 0 || channel > 15) {
    return false;
  }

  int pulse_us = servo_speed_to_pulse_us(speed);
  int ticks = (pulse_us * 4096) / SERVO_FRAME_US;
  ticks = constrain(ticks, 0, 4095);
  pca9685.setPWM(channel, 0, ticks);
  return true;
#else

  int pin = kServoPins[servo_index];
  if (pin < 0) {
    return false;
  }

  int pulse_us = servo_speed_to_pulse_us(speed);
  int duty = (pulse_us * ((1 << SERVO_PWM_BITS) - 1)) / SERVO_FRAME_US;
  ledcWrite(pin, duty);
  return true;
#endif
}

static void setupServos() {
#if USE_PCA9685_SERVO
  if (PCA9685_SDA_PIN >= 0 && PCA9685_SCL_PIN >= 0) {
    Wire.begin(PCA9685_SDA_PIN, PCA9685_SCL_PIN);
  } else {
    Wire.begin();
  }

  pca9685.begin();
  pca9685.setPWMFreq(SERVO_PWM_HZ);

  for (int i = 0; i < kServoCount; ++i) {
    if (kServoChannels[i] >= 0 && kServoChannels[i] <= 15) {
      int stop_ticks = (SERVO_STOP_US * 4096) / SERVO_FRAME_US;
      pca9685.setPWM(kServoChannels[i], 0, stop_ticks);
      kServoSpeed[i] = 0;
      log_i("Servo %d initialized on PCA9685 channel %d", i + 1, kServoChannels[i]);
    }
  }
#else
  for (int i = 0; i < kServoCount; ++i) {
    if (kServoPins[i] >= 0) {
      ledcAttach(kServoPins[i], SERVO_PWM_HZ, SERVO_PWM_BITS);
      ledcWrite(kServoPins[i], (SERVO_STOP_US * ((1 << SERVO_PWM_BITS) - 1)) / SERVO_FRAME_US);
      kServoSpeed[i] = 0;
      log_i("Servo %d initialized on GPIO %d", i + 1, kServoPins[i]);
    }
  }
#endif
}

static ra_filter_t *ra_filter_init(ra_filter_t *filter, size_t sample_size) {
  memset(filter, 0, sizeof(ra_filter_t));

  filter->values = (int *)malloc(sample_size * sizeof(int));
  if (!filter->values) {
    return NULL;
  }
  memset(filter->values, 0, sample_size * sizeof(int));

  filter->size = sample_size;
  return filter;
}

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
static int ra_filter_run(ra_filter_t *filter, int value) {
  if (!filter->values) {
    return value;
  }
  filter->sum -= filter->values[filter->index];
  filter->values[filter->index] = value;
  filter->sum += filter->values[filter->index];
  filter->index++;
  filter->index = filter->index % filter->size;
  if (filter->count < filter->size) {
    filter->count++;
  }
  return filter->sum / filter->count;
}
#endif

#if defined(LED_GPIO_NUM)
void enable_led(bool en) {  // Turn LED On or Off
  int duty = en ? led_duty : 0;
  if (en && isStreaming && (led_duty > CONFIG_LED_MAX_INTENSITY)) {
    duty = CONFIG_LED_MAX_INTENSITY;
  }
  ledcWrite(LED_GPIO_NUM, duty);
  //ledc_set_duty(CONFIG_LED_LEDC_SPEED_MODE, CONFIG_LED_LEDC_CHANNEL, duty);
  //ledc_update_duty(CONFIG_LED_LEDC_SPEED_MODE, CONFIG_LED_LEDC_CHANNEL);
  log_i("Set LED intensity to %d", duty);
}
#endif

static esp_err_t bmp_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  int64_t fr_start = esp_timer_get_time();
#endif
  fb = esp_camera_fb_get();
  if (!fb) {
    log_e("Camera capture failed");
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  httpd_resp_set_type(req, "image/x-windows-bmp");
  httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.bmp");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  char ts[32];
  // Cast to uint32_t is safe until year 2106.
  snprintf(ts, 32, "%" PRIu32 ".%06" PRIu32, (uint32_t)fb->timestamp.tv_sec, (uint32_t)fb->timestamp.tv_usec);
  httpd_resp_set_hdr(req, "X-Timestamp", (const char *)ts);

  uint8_t *buf = NULL;
  size_t buf_len = 0;
  bool converted = frame2bmp(fb, &buf, &buf_len);
  esp_camera_fb_return(fb);
  if (!converted) {
    log_e("BMP Conversion failed");
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }
  res = httpd_resp_send(req, (const char *)buf, buf_len);
  free(buf);
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  int64_t fr_end = esp_timer_get_time();
#endif
  log_i("BMP: %" PRId32 "ms, %" PRIu32 "B", (int32_t)((fr_end - fr_start) / 1000), (uint32_t)buf_len);
  return res;
}

static size_t jpg_encode_stream(void *arg, size_t index, const void *data, size_t len) {
  jpg_chunking_t *j = (jpg_chunking_t *)arg;
  if (!index) {
    j->len = 0;
  }
  if (httpd_resp_send_chunk(j->req, (const char *)data, len) != ESP_OK) {
    return 0;
  }
  j->len += len;
  return len;
}

static esp_err_t capture_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  esp_err_t res = ESP_OK;
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  int64_t fr_start = esp_timer_get_time();
#endif

#if defined(LED_GPIO_NUM)
  enable_led(true);
  vTaskDelay(150 / portTICK_PERIOD_MS);  // The LED needs to be turned on ~150ms before the call to esp_camera_fb_get()
  fb = esp_camera_fb_get();              // or it won't be visible in the frame. A better way to do this is needed.
  enable_led(false);
#else
  fb = esp_camera_fb_get();
#endif

  if (!fb) {
    log_e("Camera capture failed");
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  httpd_resp_set_type(req, "image/jpeg");
  httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  char ts[32];
  // Cast to uint32_t is safe until year 2106.
  snprintf(ts, 32, "%" PRIu32 ".%06" PRIu32, (uint32_t)fb->timestamp.tv_sec, (uint32_t)fb->timestamp.tv_usec);
  httpd_resp_set_hdr(req, "X-Timestamp", (const char *)ts);

#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  size_t fb_len = 0;
#endif
  if (fb->format == PIXFORMAT_JPEG) {
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
    fb_len = fb->len;
#endif
    res = httpd_resp_send(req, (const char *)fb->buf, fb->len);
  } else {
    jpg_chunking_t jchunk = {req, 0};
    res = frame2jpg_cb(fb, 80, jpg_encode_stream, &jchunk) ? ESP_OK : ESP_FAIL;
    httpd_resp_send_chunk(req, NULL, 0);
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
    fb_len = jchunk.len;
#endif
  }
  esp_camera_fb_return(fb);
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
  int64_t fr_end = esp_timer_get_time();
#endif
  log_i("JPG: %" PRIu32 "B %" PRId32 " ms", (uint32_t)fb_len, (int32_t)((fr_end - fr_start) / 1000));
  return res;
}

static esp_err_t stream_handler(httpd_req_t *req) {
  camera_fb_t *fb = NULL;
  struct timeval _timestamp;
  esp_err_t res = ESP_OK;
  size_t _jpg_buf_len = 0;
  uint8_t *_jpg_buf = NULL;
  char *part_buf[128];

  static int64_t last_frame = 0;
  if (!last_frame) {
    last_frame = esp_timer_get_time();
  }

  res = httpd_resp_set_type(req, _STREAM_CONTENT_TYPE);
  if (res != ESP_OK) {
    return res;
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  httpd_resp_set_hdr(req, "X-Framerate", "60");

#if defined(LED_GPIO_NUM)
  isStreaming = true;
  enable_led(true);
#endif

  while (true) {
    fb = esp_camera_fb_get();
    if (!fb) {
      log_e("Camera capture failed");
      res = ESP_FAIL;
    } else {
      _timestamp.tv_sec = fb->timestamp.tv_sec;
      _timestamp.tv_usec = fb->timestamp.tv_usec;
      if (fb->format != PIXFORMAT_JPEG) {
        bool jpeg_converted = frame2jpg(fb, 80, &_jpg_buf, &_jpg_buf_len);
        esp_camera_fb_return(fb);
        fb = NULL;
        if (!jpeg_converted) {
          log_e("JPEG compression failed");
          res = ESP_FAIL;
        }
      } else {
        _jpg_buf_len = fb->len;
        _jpg_buf = fb->buf;
      }
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, _STREAM_BOUNDARY, strlen(_STREAM_BOUNDARY));
    }
    if (res == ESP_OK) {
      size_t hlen = snprintf((char *)part_buf, 128, _STREAM_PART, _jpg_buf_len, _timestamp.tv_sec, _timestamp.tv_usec);
      res = httpd_resp_send_chunk(req, (const char *)part_buf, hlen);
    }
    if (res == ESP_OK) {
      res = httpd_resp_send_chunk(req, (const char *)_jpg_buf, _jpg_buf_len);
    }
    if (fb) {
      esp_camera_fb_return(fb);
      fb = NULL;
      _jpg_buf = NULL;
    } else if (_jpg_buf) {
      free(_jpg_buf);
      _jpg_buf = NULL;
    }
    if (res != ESP_OK) {
      log_e("Send frame failed");
      break;
    }
    int64_t fr_end = esp_timer_get_time();

    int64_t frame_time = fr_end - last_frame;
    last_frame = fr_end;

    frame_time /= 1000;
#if ARDUHAL_LOG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO
    uint32_t avg_frame_time = ra_filter_run(&ra_filter, frame_time);
#endif
    log_i(
      "MJPG: %" PRIu32 "B %" PRId32 "ms (%.1ffps), AVG: %" PRIu32 "ms (%.1ffps)", (uint32_t)_jpg_buf_len, (int32_t)frame_time, 1000.0 / frame_time,
      avg_frame_time, 1000.0 / avg_frame_time
    );
  }

#if defined(LED_GPIO_NUM)
  isStreaming = false;
  enable_led(false);
#endif

  return res;
}

static esp_err_t parse_get(httpd_req_t *req, char **obuf) {
  char *buf = NULL;
  size_t buf_len = 0;

  buf_len = httpd_req_get_url_query_len(req) + 1;
  if (buf_len > 1) {
    buf = (char *)malloc(buf_len);
    if (!buf) {
      httpd_resp_send_500(req);
      return ESP_FAIL;
    }
    if (httpd_req_get_url_query_str(req, buf, buf_len) == ESP_OK) {
      *obuf = buf;
      return ESP_OK;
    }
    free(buf);
  }
  httpd_resp_send_404(req);
  return ESP_FAIL;
}

static esp_err_t motor_handler(httpd_req_t *req) {
  static const char motor_page[] = R"rawliteral(
<!doctype html>
<html>
<head>
  <meta name="viewport" content="width=device-width,initial-scale=1" />
  <title>Servo Motor Control</title>
  <style>
    body{font-family:Arial,sans-serif;background:#0f172a;color:#e2e8f0;margin:0;padding:16px}
    h1{margin:0 0 14px 0;font-size:22px}
    .grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(280px,1fr));gap:12px}
    .card{background:#1e293b;border-radius:12px;padding:12px;box-shadow:0 2px 12px rgba(0,0,0,.25)}
    .row{display:flex;align-items:center;justify-content:space-between;gap:10px;margin-bottom:8px}
    .buttons{display:flex;gap:8px;flex-wrap:wrap}
    button{border:0;border-radius:8px;padding:8px 10px;cursor:pointer;color:#fff}
    .fwd{background:#16a34a}.stop{background:#475569}.rev{background:#dc2626}
    input[type=range]{width:100%}
    .small{color:#94a3b8;font-size:12px}
  </style>
</head>
<body>
  <h1>6x Continuous Servo Control (MG996R)</h1>
  <p class="small">Speed range: -100 (full reverse) to 100 (full forward). 0 = stop.</p>
  <div class="grid" id="grid"></div>

  <script>
    const count = 6;
    const grid = document.getElementById('grid');

    async function send(servo, val){
      try{
        await fetch(`/control?var=servo${servo}&val=${val}`);
      }catch(e){}
      const v = document.getElementById(`v${servo}`);
      const s = document.getElementById(`s${servo}`);
      if(v) v.textContent = val;
      if(s) s.value = val;
    }

    function card(i){
      const el = document.createElement('div');
      el.className = 'card';
      el.innerHTML = `
        <div class="row"><b>Servo ${i}</b><span>Speed: <span id="v${i}">0</span></span></div>
        <input id="s${i}" type="range" min="-100" max="100" value="0" oninput="send(${i}, this.value)">
        <div class="buttons">
          <button class="rev" onclick="send(${i}, -100)">Reverse</button>
          <button class="stop" onclick="send(${i}, 0)">Stop</button>
          <button class="fwd" onclick="send(${i}, 100)">Forward</button>
        </div>
      `;
      return el;
    }

    for(let i=1;i<=count;i++) grid.appendChild(card(i));
  </script>
</body>
</html>
)rawliteral";

  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, motor_page, strlen(motor_page));
}

static esp_err_t action_cmd_handler(httpd_req_t *req) {
  char *buf = NULL;
  char cmd[32];

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }

  if (httpd_query_key_value(buf, "c", cmd, sizeof(cmd)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);

  bool ok = executeReflexCommand(cmd);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  if (!ok) {
    httpd_resp_set_status(req, "400 Bad Request");
    return httpd_resp_send(req, "ERR", 3);
  }
  return httpd_resp_send(req, "OK", 2);
}

static esp_err_t cmd_handler(httpd_req_t *req) {
  char *buf = NULL;
  char variable[32];
  char value[32];

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }
  if (httpd_query_key_value(buf, "var", variable, sizeof(variable)) != ESP_OK || httpd_query_key_value(buf, "val", value, sizeof(value)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);

  int val = atoi(value);
  log_i("%s = %d", variable, val);
  sensor_t *s = esp_camera_sensor_get();
  int res = 0;

  if (!strcmp(variable, "framesize")) {
    if (s->pixformat == PIXFORMAT_JPEG) {
      res = s->set_framesize(s, (framesize_t)val);
    }
  } else if (!strcmp(variable, "quality")) {
    res = s->set_quality(s, val);
  } else if (!strcmp(variable, "contrast")) {
    res = s->set_contrast(s, val);
  } else if (!strcmp(variable, "brightness")) {
    res = s->set_brightness(s, val);
  } else if (!strcmp(variable, "saturation")) {
    res = s->set_saturation(s, val);
  } else if (!strcmp(variable, "gainceiling")) {
    res = s->set_gainceiling(s, (gainceiling_t)val);
  } else if (!strcmp(variable, "colorbar")) {
    res = s->set_colorbar(s, val);
  } else if (!strcmp(variable, "awb")) {
    res = s->set_whitebal(s, val);
  } else if (!strcmp(variable, "agc")) {
    res = s->set_gain_ctrl(s, val);
  } else if (!strcmp(variable, "aec")) {
    res = s->set_exposure_ctrl(s, val);
  } else if (!strcmp(variable, "hmirror")) {
    res = s->set_hmirror(s, val);
  } else if (!strcmp(variable, "vflip")) {
    res = s->set_vflip(s, val);
  } else if (!strcmp(variable, "awb_gain")) {
    res = s->set_awb_gain(s, val);
  } else if (!strcmp(variable, "agc_gain")) {
    res = s->set_agc_gain(s, val);
  } else if (!strcmp(variable, "aec_value")) {
    res = s->set_aec_value(s, val);
  } else if (!strcmp(variable, "aec2")) {
    res = s->set_aec2(s, val);
  } else if (!strcmp(variable, "dcw")) {
    res = s->set_dcw(s, val);
  } else if (!strcmp(variable, "bpc")) {
    res = s->set_bpc(s, val);
  } else if (!strcmp(variable, "wpc")) {
    res = s->set_wpc(s, val);
  } else if (!strcmp(variable, "raw_gma")) {
    res = s->set_raw_gma(s, val);
  } else if (!strcmp(variable, "lenc")) {
    res = s->set_lenc(s, val);
  } else if (!strcmp(variable, "special_effect")) {
    res = s->set_special_effect(s, val);
  } else if (!strcmp(variable, "wb_mode")) {
    res = s->set_wb_mode(s, val);
  } else if (!strcmp(variable, "ae_level")) {
    res = s->set_ae_level(s, val);
  } else if (!strncmp(variable, "servo", 5)) {
    int servo_number = 0;
    if (sscanf(variable, "servo%d", &servo_number) == 1) {
      int servo_index = servo_number - 1;
      res = set_servo_speed(servo_index, val) ? 0 : -1;
    } else {
      res = -1;
    }
  }
#if defined(LED_GPIO_NUM)
  else if (!strcmp(variable, "led_intensity")) {
    led_duty = val;
    if (isStreaming) {
      enable_led(true);
    }
  }
#endif
  else {
    log_i("Unknown command: %s", variable);
    res = -1;
  }

  if (res < 0) {
    return httpd_resp_send_500(req);
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

static int print_reg(char *p, char *end, sensor_t *s, uint16_t reg, uint32_t mask) {
  return snprintf(p, end - p, "\"0x%04x\":%d,", reg, s->get_reg(s, reg, mask));
}

static esp_err_t status_handler(httpd_req_t *req) {
  static char json_response[1536];

  sensor_t *s = esp_camera_sensor_get();
  char *p = json_response;
  char *end = json_response + sizeof(json_response);
  *p++ = '{';

  if (s->id.PID == OV5640_PID || s->id.PID == OV3660_PID) {
    for (int reg = 0x3400; reg < 0x3406; reg += 2) {
      p += print_reg(p, end, s, reg, 0xFFF);  //12 bit
    }
    p += print_reg(p, end, s, 0x3406, 0xFF);

    p += print_reg(p, end, s, 0x3500, 0xFFFF0);  //16 bit
    p += print_reg(p, end, s, 0x3503, 0xFF);
    p += print_reg(p, end, s, 0x350a, 0x3FF);   //10 bit
    p += print_reg(p, end, s, 0x350c, 0xFFFF);  //16 bit

    for (int reg = 0x5480; reg <= 0x5490; reg++) {
      p += print_reg(p, end, s, reg, 0xFF);
    }

    for (int reg = 0x5380; reg <= 0x538b; reg++) {
      p += print_reg(p, end, s, reg, 0xFF);
    }

    for (int reg = 0x5580; reg < 0x558a; reg++) {
      p += print_reg(p, end, s, reg, 0xFF);
    }
    p += print_reg(p, end, s, 0x558a, 0x1FF);  //9 bit
  } else if (s->id.PID == OV2640_PID) {
    p += print_reg(p, end, s, 0xd3, 0xFF);
    p += print_reg(p, end, s, 0x111, 0xFF);
    p += print_reg(p, end, s, 0x132, 0xFF);
  }

  p += snprintf(p, end - p, "\"xclk\":%u,", s->xclk_freq_hz / 1000000);
  p += snprintf(p, end - p, "\"pixformat\":%u,", s->pixformat);
  p += snprintf(p, end - p, "\"framesize\":%u,", s->status.framesize);
  p += snprintf(p, end - p, "\"quality\":%u,", s->status.quality);
  p += snprintf(p, end - p, "\"brightness\":%d,", s->status.brightness);
  p += snprintf(p, end - p, "\"contrast\":%d,", s->status.contrast);
  p += snprintf(p, end - p, "\"saturation\":%d,", s->status.saturation);
  p += snprintf(p, end - p, "\"sharpness\":%d,", s->status.sharpness);
  p += snprintf(p, end - p, "\"special_effect\":%u,", s->status.special_effect);
  p += snprintf(p, end - p, "\"wb_mode\":%u,", s->status.wb_mode);
  p += snprintf(p, end - p, "\"awb\":%u,", s->status.awb);
  p += snprintf(p, end - p, "\"awb_gain\":%u,", s->status.awb_gain);
  p += snprintf(p, end - p, "\"aec\":%u,", s->status.aec);
  p += snprintf(p, end - p, "\"aec2\":%u,", s->status.aec2);
  p += snprintf(p, end - p, "\"ae_level\":%d,", s->status.ae_level);
  p += snprintf(p, end - p, "\"aec_value\":%u,", s->status.aec_value);
  p += snprintf(p, end - p, "\"agc\":%u,", s->status.agc);
  p += snprintf(p, end - p, "\"agc_gain\":%u,", s->status.agc_gain);
  p += snprintf(p, end - p, "\"gainceiling\":%u,", s->status.gainceiling);
  p += snprintf(p, end - p, "\"bpc\":%u,", s->status.bpc);
  p += snprintf(p, end - p, "\"wpc\":%u,", s->status.wpc);
  p += snprintf(p, end - p, "\"raw_gma\":%u,", s->status.raw_gma);
  p += snprintf(p, end - p, "\"lenc\":%u,", s->status.lenc);
  p += snprintf(p, end - p, "\"hmirror\":%u,", s->status.hmirror);
  p += snprintf(p, end - p, "\"vflip\":%u,", s->status.vflip);
  p += snprintf(p, end - p, "\"dcw\":%u,", s->status.dcw);
  p += snprintf(p, end - p, "\"colorbar\":%u", s->status.colorbar);
#if defined(LED_GPIO_NUM)
  p += snprintf(p, end - p, ",\"led_intensity\":%u", led_duty);
#else
  p += snprintf(p, end - p, ",\"led_intensity\":%d", -1);
#endif
  for (int i = 0; i < kServoCount; ++i) {
    p += snprintf(p, end - p, ",\"servo%d\":%d", i + 1, kServoSpeed[i]);
  }
  *p++ = '}';
  *p++ = 0;
  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, json_response, strlen(json_response));
}

static esp_err_t xclk_handler(httpd_req_t *req) {
  char *buf = NULL;
  char _xclk[32];

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }
  if (httpd_query_key_value(buf, "xclk", _xclk, sizeof(_xclk)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);

  int xclk = atoi(_xclk);
  log_i("Set XCLK: %d MHz", xclk);

  sensor_t *s = esp_camera_sensor_get();
  int res = s->set_xclk(s, LEDC_TIMER_0, xclk);
  if (res) {
    return httpd_resp_send_500(req);
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

static esp_err_t reg_handler(httpd_req_t *req) {
  char *buf = NULL;
  char _reg[32];
  char _mask[32];
  char _val[32];

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }
  if (httpd_query_key_value(buf, "reg", _reg, sizeof(_reg)) != ESP_OK || httpd_query_key_value(buf, "mask", _mask, sizeof(_mask)) != ESP_OK
      || httpd_query_key_value(buf, "val", _val, sizeof(_val)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);

  int reg = atoi(_reg);
  int mask = atoi(_mask);
  int val = atoi(_val);
  log_i("Set Register: reg: 0x%02x, mask: 0x%02x, value: 0x%02x", reg, mask, val);

  sensor_t *s = esp_camera_sensor_get();
  int res = s->set_reg(s, reg, mask, val);
  if (res) {
    return httpd_resp_send_500(req);
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

static esp_err_t greg_handler(httpd_req_t *req) {
  char *buf = NULL;
  char _reg[32];
  char _mask[32];

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }
  if (httpd_query_key_value(buf, "reg", _reg, sizeof(_reg)) != ESP_OK || httpd_query_key_value(buf, "mask", _mask, sizeof(_mask)) != ESP_OK) {
    free(buf);
    httpd_resp_send_404(req);
    return ESP_FAIL;
  }
  free(buf);

  int reg = atoi(_reg);
  int mask = atoi(_mask);
  sensor_t *s = esp_camera_sensor_get();
  int res = s->get_reg(s, reg, mask);
  if (res < 0) {
    return httpd_resp_send_500(req);
  }
  log_i("Get Register: reg: 0x%02x, mask: 0x%02x, value: 0x%02x", reg, mask, res);

  char buffer[20];
  const char *val = itoa(res, buffer, 10);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, val, strlen(val));
}

static int parse_get_var(char *buf, const char *key, int def) {
  char _int[16];
  if (httpd_query_key_value(buf, key, _int, sizeof(_int)) != ESP_OK) {
    return def;
  }
  return atoi(_int);
}

static esp_err_t pll_handler(httpd_req_t *req) {
  char *buf = NULL;

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }

  int bypass = parse_get_var(buf, "bypass", 0);
  int mul = parse_get_var(buf, "mul", 0);
  int sys = parse_get_var(buf, "sys", 0);
  int root = parse_get_var(buf, "root", 0);
  int pre = parse_get_var(buf, "pre", 0);
  int seld5 = parse_get_var(buf, "seld5", 0);
  int pclken = parse_get_var(buf, "pclken", 0);
  int pclk = parse_get_var(buf, "pclk", 0);
  free(buf);

  log_i("Set Pll: bypass: %d, mul: %d, sys: %d, root: %d, pre: %d, seld5: %d, pclken: %d, pclk: %d", bypass, mul, sys, root, pre, seld5, pclken, pclk);
  sensor_t *s = esp_camera_sensor_get();
  int res = s->set_pll(s, bypass, mul, sys, root, pre, seld5, pclken, pclk);
  if (res) {
    return httpd_resp_send_500(req);
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

static esp_err_t win_handler(httpd_req_t *req) {
  char *buf = NULL;

  if (parse_get(req, &buf) != ESP_OK) {
    return ESP_FAIL;
  }

  int startX = parse_get_var(buf, "sx", 0);
  int startY = parse_get_var(buf, "sy", 0);
  int endX = parse_get_var(buf, "ex", 0);
  int endY = parse_get_var(buf, "ey", 0);
  int offsetX = parse_get_var(buf, "offx", 0);
  int offsetY = parse_get_var(buf, "offy", 0);
  int totalX = parse_get_var(buf, "tx", 0);
  int totalY = parse_get_var(buf, "ty", 0);  // codespell:ignore totaly
  int outputX = parse_get_var(buf, "ox", 0);
  int outputY = parse_get_var(buf, "oy", 0);
  bool scale = parse_get_var(buf, "scale", 0) == 1;
  bool binning = parse_get_var(buf, "binning", 0) == 1;
  free(buf);

  log_i(
    "Set Window: Start: %d %d, End: %d %d, Offset: %d %d, Total: %d %d, Output: %d %d, Scale: %u, Binning: %u", startX, startY, endX, endY, offsetX, offsetY,
    totalX, totalY, outputX, outputY, scale, binning  // codespell:ignore totaly
  );
  sensor_t *s = esp_camera_sensor_get();
  int res = s->set_res_raw(s, startX, startY, endX, endY, offsetX, offsetY, totalX, totalY, outputX, outputY, scale, binning);  // codespell:ignore totaly
  if (res) {
    return httpd_resp_send_500(req);
  }

  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
  return httpd_resp_send(req, NULL, 0);
}

static esp_err_t index_handler(httpd_req_t *req) {
  httpd_resp_set_type(req, "text/html");
  httpd_resp_set_hdr(req, "Content-Encoding", "gzip");
  sensor_t *s = esp_camera_sensor_get();
  if (s != NULL) {
    if (s->id.PID == OV3660_PID) {
      return httpd_resp_send(req, (const char *)index_ov3660_html_gz, index_ov3660_html_gz_len);
    } else if (s->id.PID == OV5640_PID) {
      return httpd_resp_send(req, (const char *)index_ov5640_html_gz, index_ov5640_html_gz_len);
    } else {
      return httpd_resp_send(req, (const char *)index_ov2640_html_gz, index_ov2640_html_gz_len);
    }
  } else {
    log_e("Camera sensor not found");
    return httpd_resp_send_500(req);
  }
}

void startCameraServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.max_uri_handlers = 22;

  httpd_uri_t index_uri = {
    .uri = "/",
    .method = HTTP_GET,
    .handler = index_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t status_uri = {
    .uri = "/status",
    .method = HTTP_GET,
    .handler = status_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t cmd_uri = {
    .uri = "/control",
    .method = HTTP_GET,
    .handler = cmd_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t action_cmd_uri = {
    .uri = "/cmd",
    .method = HTTP_GET,
    .handler = action_cmd_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t motor_uri = {
    .uri = "/motor",
    .method = HTTP_GET,
    .handler = motor_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t capture_uri = {
    .uri = "/capture",
    .method = HTTP_GET,
    .handler = capture_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t stream_uri = {
    .uri = "/stream",
    .method = HTTP_GET,
    .handler = stream_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t bmp_uri = {
    .uri = "/bmp",
    .method = HTTP_GET,
    .handler = bmp_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t xclk_uri = {
    .uri = "/xclk",
    .method = HTTP_GET,
    .handler = xclk_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t reg_uri = {
    .uri = "/reg",
    .method = HTTP_GET,
    .handler = reg_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t greg_uri = {
    .uri = "/greg",
    .method = HTTP_GET,
    .handler = greg_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t pll_uri = {
    .uri = "/pll",
    .method = HTTP_GET,
    .handler = pll_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  httpd_uri_t win_uri = {
    .uri = "/resolution",
    .method = HTTP_GET,
    .handler = win_handler,
    .user_ctx = NULL
#ifdef CONFIG_HTTPD_WS_SUPPORT
    ,
    .is_websocket = true,
    .handle_ws_control_frames = false,
    .supported_subprotocol = NULL
#endif
  };

  ra_filter_init(&ra_filter, 20);

  log_i("Starting web server on port: '%u'", config.server_port);
  if (httpd_start(&camera_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(camera_httpd, &index_uri);
    httpd_register_uri_handler(camera_httpd, &motor_uri);
    httpd_register_uri_handler(camera_httpd, &action_cmd_uri);
    httpd_register_uri_handler(camera_httpd, &cmd_uri);
    httpd_register_uri_handler(camera_httpd, &status_uri);
    httpd_register_uri_handler(camera_httpd, &capture_uri);
    httpd_register_uri_handler(camera_httpd, &bmp_uri);

    httpd_register_uri_handler(camera_httpd, &xclk_uri);
    httpd_register_uri_handler(camera_httpd, &reg_uri);
    httpd_register_uri_handler(camera_httpd, &greg_uri);
    httpd_register_uri_handler(camera_httpd, &pll_uri);
    httpd_register_uri_handler(camera_httpd, &win_uri);
    // Also expose /stream on the main web server port (80) for clients that
    // cannot reliably access the separate stream port.
    httpd_register_uri_handler(camera_httpd, &stream_uri);
  }

  setupServos();
  openHand();  // Safe default pose on startup

  config.server_port += 1;
  config.ctrl_port += 1;
  log_i("Starting stream server on port: '%u'", config.server_port);
  if (httpd_start(&stream_httpd, &config) == ESP_OK) {
    httpd_register_uri_handler(stream_httpd, &stream_uri);
  }
}

void setupLedFlash() {
#if defined(LED_GPIO_NUM)
  ledcAttach(LED_GPIO_NUM, 5000, 8);
#else
  log_i("LED flash is disabled -> LED_GPIO_NUM undefined");
#endif
}
