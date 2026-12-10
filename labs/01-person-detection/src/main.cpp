
#include <Arduino.h>
#include "esp_camera.h"
#include <esp_heap_caps.h>

// TensorFlow Lite Micro
#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/schema/schema_generated.h"

// The model (copied from the library's person_detection example)
#include "model_settings.h"
#include "person_detect_model_data.h"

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

camera_fb_t *fb = nullptr;
TfLiteTensor* input_tensor = nullptr;
TfLiteTensor* output_tensor = nullptr;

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
  c.pixel_format = PIXFORMAT_GRAYSCALE;
  c.frame_size = FRAMESIZE_96X96;
  c.fb_count = 2;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;

  esp_err_t err = esp_camera_init(&c);
  if (err != ESP_OK) {
    Serial.printf("  esp_camera_init error 0x%x\r\n", err);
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
  Serial.printf("  camera sensor: %s (PID 0x%04x)\r\n", name, s->id.PID);
  return true;
}


static void captureFrame() {
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get();
  if (!fb) return;
}


static const char *formatName(pixformat_t f) {
  switch (f) {
    case PIXFORMAT_GRAYSCALE: return "gray";
    case PIXFORMAT_RGB565: return "rgb565";
    case PIXFORMAT_JPEG: return "jpeg";
    default: return "other";
  }
}


static void sendFrame() {
  if (fb) {
    Serial.printf("IMG %u %u %u %s\n", fb->width, fb->height, fb->len,
                    formatName(fb->format));
    Serial.write(fb->buf, fb->len);
    Serial.flush();
  }

}




// ============================ TinyML model ============================

// "Tensor arena": working memory where the model keeps its intermediate
// results while it runs. 81 KB is what the library's example uses.
constexpr int kTensorArenaSize = 81 * 1024;
static uint8_t *tensor_arena = nullptr;

static tflite::MicroInterpreter *interpreter = nullptr;

static const char *typeName(TfLiteType t) {
  switch (t) {
    case kTfLiteInt8:    return "int8";
    case kTfLiteUInt8:   return "uint8";
    case kTfLiteFloat32: return "float32";
    default:             return "other";
  }
}

// Print a tensor's type, shape, size and quantization parameters.
static void printTensor(const char *label, const TfLiteTensor *t) {
  Serial.printf("%s: %s, shape [", label, typeName(t->type));
  for (int i = 0; i < t->dims->size; i++)
    Serial.printf(i ? ", %d" : "%d", t->dims->data[i]);
  Serial.printf("], %u bytes\r\n", t->bytes);
  Serial.printf("        real value = (stored value - %d) * %f\r\n",
                t->params.zero_point, t->params.scale);
}

static bool initModel() {
  static tflite::MicroErrorReporter error_reporter;

  // 1. Point TFLite at the model bytes that are stored in flash.
  const tflite::Model *model = tflite::GetModel(g_person_detect_model_data);
  if (model->version() != TFLITE_SCHEMA_VERSION) {
    Serial.printf("Model schema %d, library expects %d\r\n", model->version(),
                  TFLITE_SCHEMA_VERSION);
    return false;
  }

  // 2. Reserve the arena in fast internal RAM.
  tensor_arena = (uint8_t *)heap_caps_malloc(
      kTensorArenaSize, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  if (!tensor_arena) {
    Serial.printf("Could not allocate %d bytes for the arena\r\n", kTensorArenaSize);
    return false;
  }

  // 3. List the layer types this model uses, so only their code is built in.
  static tflite::MicroMutableOpResolver<5> resolver;
  resolver.AddAveragePool2D();
  resolver.AddConv2D();
  resolver.AddDepthwiseConv2D();
  resolver.AddReshape();
  resolver.AddSoftmax();

  // 4. Build the interpreter and let it plan where every tensor goes.
  static tflite::MicroInterpreter static_interpreter(
      model, resolver, tensor_arena, kTensorArenaSize, &error_reporter);
  interpreter = &static_interpreter;
  if (interpreter->AllocateTensors() != kTfLiteOk) {
    Serial.println("AllocateTensors() failed - arena too small?");
    return false;
  }

  input_tensor = interpreter->input(0);
  output_tensor = interpreter->output(0);

  return true;
}

void fillInputTensor() {
  if (!fb) return;
  if (input_tensor->type != kTfLiteInt8) {
    Serial.printf("Input tensor type is %s, expected int8\r\n",
                  typeName(input_tensor->type));
    return;
  }
  if (fb->len != input_tensor->bytes) {
    Serial.printf("Input tensor size %u bytes, camera frame is %u bytes\r\n",
                  input_tensor->bytes, fb->len);
    return;
  }
  for (size_t i = 0; i < fb->len; i++) {
    // Convert 0..255 to -128..127
    input_tensor->data.int8[i] = (int8_t)(fb->buf[i] - 128);
  }
}

void printOutputTensor(bool as_percentage = false) {
  if (output_tensor->type != kTfLiteInt8) {
    Serial.printf("Output tensor type is %s, expected int8\r\n",
                  typeName(output_tensor->type));
    return;
  }
  Serial.printf("Output tensor values: ");

  if (as_percentage) {
    for (int i = 0; i < output_tensor->bytes; i++) {
      float p = (output_tensor->data.int8[i] - output_tensor->params.zero_point)
                * output_tensor->params.scale;
      Serial.printf(i ? ", %s %.1f%%" : "%s %.1f%%", kCategoryLabels[i], p * 100);
    }
  } else {
    for (int i = 0; i < output_tensor->bytes; i++)
      Serial.printf(i ? ", %d" : "%d", output_tensor->data.int8[i]);
  }
  Serial.println();
}


void setup() {
  Serial.begin(BAUDRATE);
  delay(500);
  Serial.println("\n\n===== Lab 01 - step 1: load the model =====");
  Serial.printf("Model size: %d bytes (stored in flash)\r\n",
                g_person_detect_model_data_len);

  size_t ramBefore = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  if (!initModel()) {
    Serial.println("Model setup FAILED");
    return;
  }
  size_t ramAfter = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);

  Serial.printf("Internal RAM free: %u -> %u bytes\r\n", ramBefore, ramAfter);
  Serial.printf("Tensor arena: %d bytes reserved, %u bytes actually used\r\n",
                kTensorArenaSize, interpreter->arena_used_bytes());
  printTensor("Input ", input_tensor);
  printTensor("Output", output_tensor);
  Serial.printf("Labels: [%d] %s, [%d] %s\r\n", kNotAPersonIndex,
                kCategoryLabels[kNotAPersonIndex], kPersonIndex,
                kCategoryLabels[kPersonIndex]);

  // Initialize the camera
  if (!initCamera()) {
    Serial.println("Camera setup FAILED");
    return;
  }
}

void loop() {
  captureFrame();
  
  if (Serial.available() && Serial.read() == 'c') sendFrame();

  if (!interpreter || !fb) {
    delay(1000);
    return;
  }

  uint32_t t0 = millis();
  fillInputTensor();
  if (interpreter->Invoke() != kTfLiteOk) {
    Serial.println("Invoke() failed");
    return;
  }
  printOutputTensor(true);
  uint32_t dt = millis() - t0;  Serial.printf("Inference time: %d ms\r\n", dt);
  Serial.println("-----");
  delay(1000);
}
