// Lab 00 - Board test for the AI-Thinker ESP32-CAM
//
// What this checks, in order:
//   1. The chip boots and talks over serial
//   2. PSRAM (the extra 4 MB of RAM we need for images and ML models)
//   3. The camera (OV2640 / OV3660 / ...) initialises
//   4. We can grab frames - and how fast
//   5. The flash LED on GPIO 4 works
//
// Open the serial monitor at 115200 baud to see the results.

#include <Arduino.h>
#include "esp_camera.h"

// ---- AI-Thinker ESP32-CAM camera pins ----
#define PWDN_GPIO_NUM   32
#define RESET_GPIO_NUM  -1
#define XCLK_GPIO_NUM    0
#define SIOD_GPIO_NUM   26
#define SIOC_GPIO_NUM   27
#define Y9_GPIO_NUM     35
#define Y8_GPIO_NUM     34
#define Y7_GPIO_NUM     39
#define Y6_GPIO_NUM     36
#define Y5_GPIO_NUM     21
#define Y4_GPIO_NUM     19
#define Y3_GPIO_NUM     18
#define Y2_GPIO_NUM      5
#define VSYNC_GPIO_NUM  25
#define HREF_GPIO_NUM   23
#define PCLK_GPIO_NUM   22

#define FLASH_LED_PIN    4

#define BAUDRATE 921600

static int passed = 0, failed = 0;

static void check(const char *name, bool ok) {
  Serial.printf("[%s] %s\n", ok ? "PASS" : "FAIL", name);
  ok ? passed++ : failed++;
}

static bool initCamera() {
  camera_config_t c = {};
  c.pin_pwdn = PWDN_GPIO_NUM;   c.pin_reset = RESET_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;   c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.pin_d7 = Y9_GPIO_NUM; c.pin_d6 = Y8_GPIO_NUM; c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM; c.pin_d3 = Y5_GPIO_NUM; c.pin_d2 = Y4_GPIO_NUM;
  c.pin_d1 = Y3_GPIO_NUM; c.pin_d0 = Y2_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM; c.pin_href = HREF_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.ledc_timer = LEDC_TIMER_0;
  c.ledc_channel = LEDC_CHANNEL_0;
  // Grayscale 96x96 is exactly what TinyML image models usually consume.
  c.pixel_format = PIXFORMAT_RGB565;
  c.frame_size = FRAMESIZE_96X96;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("  esp_camera_init error 0x%x\n", err);
    return false;
  }
  // Cheap ESP32-CAM boards ship with different camera modules.
  // All of these work for our labs.
  sensor_t *s = esp_camera_sensor_get();
  const char *name = "unknown";
  switch (s->id.PID) {
    case OV2640_PID: name = "OV2640"; break;
    case OV3660_PID: name = "OV3660"; break;
    case OV5640_PID: name = "OV5640"; break;
    case OV7725_PID: name = "OV7725"; break;
  }
  Serial.printf("  camera sensor: %s (PID 0x%04x)\n", name, s->id.PID);
  return true;
}

// Average brightness 0..255 of a frame, for GRAYSCALE or RGB565 frames.
// RGB565 packs one pixel into 2 bytes (high byte first):
//   RRRRRGGG GGGBBBBB
static uint32_t meanBrightness(const camera_fb_t *fb) {
  uint64_t sum = 0;
  size_t pixels = fb->width * fb->height;
  if (fb->format == PIXFORMAT_RGB565) {
    for (size_t i = 0; i < pixels; i++) {
      uint16_t v = (fb->buf[2 * i] << 8) | fb->buf[2 * i + 1];
      uint32_t r = (v >> 11) * 255 / 31;
      uint32_t g = ((v >> 5) & 0x3F) * 255 / 63;
      uint32_t b = (v & 0x1F) * 255 / 31;
      sum += (r * 77 + g * 150 + b * 29) >> 8;  // standard luma weights
    }
  } else if (fb->format == PIXFORMAT_GRAYSCALE) {
    for (size_t i = 0; i < pixels; i++) sum += fb->buf[i];
  } else {
    return 0;  // JPEG etc.: would need decoding first
  }
  return pixels ? sum / pixels : 0;
}

static const char *formatName(pixformat_t f) {
  switch (f) {
    case PIXFORMAT_GRAYSCALE: return "gray";
    case PIXFORMAT_RGB565: return "rgb565";
    case PIXFORMAT_JPEG: return "jpeg";
    default: return "other";
  }
}

void setup() {
  Serial.begin(BAUDRATE);
  delay(500);
  Serial.println("\n\n===== ESP32-CAM board test =====");

  // 1. Chip
  Serial.printf("Chip: %s rev %d, %d cores, %d MHz\n", ESP.getChipModel(),
                ESP.getChipRevision(), ESP.getChipCores(), ESP.getCpuFreqMHz());
  Serial.printf("Flash: %u bytes\n", ESP.getFlashChipSize());
  Serial.printf("Internal heap free: %u bytes\n", ESP.getFreeHeap());
  check("chip boots", true);

  // 2. PSRAM
  bool psram = psramFound();
  Serial.printf("PSRAM: %u bytes total, %u free\n", ESP.getPsramSize(),
                ESP.getFreePsram());
  check("PSRAM present", psram && ESP.getPsramSize() > 1000000);

  // 3. Camera
  bool cam = initCamera();
  check("camera init", cam);

  // 4. Capture frames
  if (cam) {
    // Throw away the first few frames while auto-exposure settles.
    for (int i = 0; i < 5; i++) esp_camera_fb_return(esp_camera_fb_get());

    const int N = 20;
    int ok = 0;
    uint32_t t0 = millis();
    uint32_t bright = 0;
    size_t w = 0, h = 0, len = 0;
    const char *fmt = "?";
    for (int i = 0; i < N; i++) {
      camera_fb_t *fb = esp_camera_fb_get();
      if (!fb) continue;
      ok++;
      w = fb->width; h = fb->height; len = fb->len;
      fmt = formatName(fb->format);
      if (i == N - 1) bright = meanBrightness(fb);
      esp_camera_fb_return(fb);
    }
    uint32_t dt = millis() - t0;
    Serial.printf("  %d/%d frames, %ux%u %s, %u bytes each\n", ok, N, w, h,
                  fmt, len);
    Serial.printf("  %.1f fps, mean brightness %u/255\n", ok * 1000.0 / dt,
                  bright);
    check("frame capture", ok == N && w == 96 && h == 96);
  }

  // 5. Flash LED - short blink (it is very bright!)
  pinMode(FLASH_LED_PIN, OUTPUT);
  digitalWrite(FLASH_LED_PIN, HIGH);
  delay(50);
  digitalWrite(FLASH_LED_PIN, LOW);
  check("flash LED toggled (did you see it blink?)", true);

  Serial.printf("===== %d passed, %d failed =====\n", passed, failed);
}

// Send one raw frame over serial when the computer asks for it with 'c'.
// Format: a text header line "IMG <width> <height> <bytes> <format>\n", then
// the raw frame bytes, row by row. tools/capture.py reads it.
static void sendFrame() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("ERR capture failed");
    return;
  }
  Serial.printf("IMG %u %u %u %s\n", fb->width, fb->height, fb->len,
                formatName(fb->format));
  Serial.write(fb->buf, fb->len);
  Serial.flush();
  esp_camera_fb_return(fb);
}

void loop() {
  while (Serial.available()) {
    if (Serial.read() == 'c') sendFrame();
  }

  // Print a tiny live brightness reading so you can wave a hand over the lens.
  static uint32_t last = 0;
  if (millis() - last < 1000) return;
  last = millis();
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return;
  uint32_t bright = meanBrightness(fb);
  Serial.printf("brightness: %3u  ", bright);
  int bars = bright / 8;
  for (int i = 0; i < bars; i++) Serial.print('#');
  Serial.println();
  esp_camera_fb_return(fb);
}
