#ifndef BOARD_CONFIG_H
#define BOARD_CONFIG_H

//
// WARNING!!! PSRAM IC required for UXGA resolution and high JPEG quality
//            Ensure ESP32 Wrover Module or other board with PSRAM is selected
//            Partial images will be transmitted if image exceeds buffer size
//
//            You must select partition scheme from the board menu that has at least 3MB APP space.

// ===================
// Select camera model
// ===================
//#define CAMERA_MODEL_WROVER_KIT // Has PSRAM
//#define CAMERA_MODEL_ESP_EYE  // Has PSRAM
//#define CAMERA_MODEL_ESP32S3_EYE // Has PSRAM
//#define CAMERA_MODEL_M5STACK_PSRAM // Has PSRAM
//#define CAMERA_MODEL_M5STACK_V2_PSRAM // M5Camera version B Has PSRAM
//#define CAMERA_MODEL_M5STACK_WIDE // Has PSRAM
//#define CAMERA_MODEL_M5STACK_ESP32CAM // No PSRAM
//#define CAMERA_MODEL_M5STACK_UNITCAM // No PSRAM
//#define CAMERA_MODEL_M5STACK_CAMS3_UNIT  // Has PSRAM
#define CAMERA_MODEL_AI_THINKER // Has PSRAM
//#define CAMERA_MODEL_TTGO_T_JOURNAL // No PSRAM
//#define CAMERA_MODEL_XIAO_ESP32S3 // Has PSRAM
// ** Espressif Internal Boards **
//#define CAMERA_MODEL_ESP32_CAM_BOARD
//#define CAMERA_MODEL_ESP32S2_CAM_BOARD
//#define CAMERA_MODEL_ESP32S3_CAM_LCD
//#define CAMERA_MODEL_DFRobot_FireBeetle2_ESP32S3 // Has PSRAM
//#define CAMERA_MODEL_DFRobot_Romeo_ESP32S3 // Has PSRAM
#include "camera_pins.h"

// ===================
// Servo control mode
// ===================
// 1 = Use PCA9685 16-channel servo driver (recommended for MG996R)
// 0 = Use direct ESP32 GPIO PWM pins
#define USE_PCA9685_SERVO 1

// ===================
// OTA update settings
// ===================
// ArduinoOTA will publish this hostname on the network.
// Change the password before sharing the device.
// Set to 1 to enable Arduino OTA updates (development). Set to 0 to disable.
#define ENABLE_OTA 0
#define OTA_HOSTNAME "micarosoft-cam"
#define OTA_PASSWORD  "micarosoft"

// ===================
// Network mode
// ===================
// 1 = Always run as SoftAP for maximum stability (PC connects directly to ESP32 AP)
// 0 = Try STA Wi-Fi first, then fallback to SoftAP
#define SOFTAP_ONLY_MODE 1

// ===================
// Camera stream tuning
// ===================
// Keep the ESP32 workload low and the MJPEG stream easy for the PC AI to read.
// QVGA is a good balance of speed, latency, and detection quality.
#define CAMERA_STREAM_FRAMESIZE FRAMESIZE_QVGA
#define CAMERA_STREAM_JPEG_QUALITY 12
#define CAMERA_STREAM_FB_COUNT_PSRAM 2
#define CAMERA_STREAM_FB_COUNT_DRAM 1
#define CAMERA_STREAM_XCLK_HZ 20000000

// ===================
// PCA9685 configuration (I2C + channel mapping)
// Your wiring: SDA=GPIO15, SCL=GPIO13
// ===================
#define PCA9685_I2C_ADDR  0x40
#define PCA9685_SDA_PIN   15
#define PCA9685_SCL_PIN   13

// 6 servo outputs on PCA9685 channels CH0..CH5
#define PCA9685_SERVO1_CH 0
#define PCA9685_SERVO2_CH 1
#define PCA9685_SERVO3_CH 2
#define PCA9685_SERVO4_CH 3
#define PCA9685_SERVO5_CH 4
#define PCA9685_SERVO6_CH 5

// ===================
// Direct GPIO fallback (used only when USE_PCA9685_SERVO == 0)
// ===================
#define SERVO1_PIN -1
#define SERVO2_PIN -1
#define SERVO3_PIN -1
#define SERVO4_PIN -1
#define SERVO5_PIN -1
#define SERVO6_PIN -1

// ===================
// Reflex command mapping (1..6 servo logical IDs)
// Tune these angles for your real glove mechanics
// ===================
#define REFLEX_FINGER1_SERVO 1
#define REFLEX_FINGER2_SERVO 2
#define REFLEX_FINGER3_SERVO 3
#define REFLEX_WRIST_SERVO   4

#define REFLEX_OPEN_ANGLE         20
#define REFLEX_GRAB_SMALL_ANGLE   58
#define REFLEX_GRAB_MEDIUM_ANGLE  92
#define REFLEX_GRAB_LARGE_ANGLE   128

#define REFLEX_LEFT_ANGLE         58
#define REFLEX_RIGHT_ANGLE        122
#define REFLEX_CENTER_ANGLE       90

// Continuous-rotation MG996R (broken pot) configuration.
// Set this to the servo logical ID (1..6) connected to PCA9685 channel above.
// Example: if continuous motor is on SERVO6/CH5, keep as 6.
#define REFLEX_CONTINUOUS_SERVO   6

// Speed range is -100..100; 0 is stop.
#define REFLEX_CONT_SPEED_FWD     70
#define REFLEX_CONT_SPEED_REV    -70

#endif  // BOARD_CONFIG_H
