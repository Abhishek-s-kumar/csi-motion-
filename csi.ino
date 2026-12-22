#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_wifi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "arduino_secrets.h"

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
WiFiUDP udp;

// Rolling window for amplitude variance
const int WINDOW_SIZE = 50;
float ampHistory[WINDOW_SIZE];
int historyIndex = 0;
bool historyFilled = false;

volatile float currentVar = 0.0f;
volatile uint32_t csiPackets = 0;

void csiCallback(void *ctx, wifi_csi_info_t *info) {
  if (!info || !info->buf || info->len < 4) return;

  const int n = info->len / 2; // number of complex subcarriers
  float sum = 0.0f;
  float sumSq = 0.0f;

  for (int i = 0; i < n; i++) {
    float q = (float)info->buf[2 * i];
    float i_val = (float)info->buf[2 * i + 1];
    float amp = sqrtf(i_val * i_val + q * q);
    sum += amp;
    sumSq += amp * amp;
  }

  float mean = sum / n;
  float var = (sumSq / n) - (mean * mean);

  // Update rolling window
  ampHistory[historyIndex] = var;
  historyIndex = (historyIndex + 1) % WINDOW_SIZE;
  if (historyIndex == 0) historyFilled = true;

  // Compute rolling variance
  float rollingSum = 0.0f, rollingSumSq = 0.0f;
  int count = historyFilled ? WINDOW_SIZE : historyIndex;
  for (int i = 0; i < count; i++) {
    rollingSum += ampHistory[i];
    rollingSumSq += ampHistory[i] * ampHistory[i];
  }
  float rollingMean = rollingSum / count;
  currentVar = (rollingSumSq / count) - (rollingMean * rollingMean);

  csiPackets++;
}

bool csiStarted = false;
bool calibrated = false;
unsigned long calStart = 0;
float baseline = 0.0f;
int calCount = 0;
bool motion = false;
unsigned long lastUdp = 0;

void startCSI() {
  wifi_csi_config_t cfg = {};
  cfg.lltf_en = true;
  cfg.htltf_en = true;
  cfg.stbc_htltf2_en = true;
  cfg.ltf_merge_en = true;
  cfg.channel_filter_en = false;
  cfg.manu_scale = false;
  cfg.shift = 0;

  esp_wifi_set_csi_config(&cfg);
  esp_wifi_set_csi_rx_cb(csiCallback, NULL);
  esp_wifi_set_csi(true);

  csiStarted = true;
  calStart = millis();
}

void setup() {
  Serial.begin(115200);
  Wire.begin(17, 18);

  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 init failed");
    for (;;);
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Connecting WiFi...");
  display.display();

  WiFi.mode(WIFI_STA);
  WiFi.begin(SECRET_SSID, SECRET_PASSWORD);

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected");

  // CRITICAL: Disable modem sleep and enable promiscuous mode
  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_promiscuous(true);

  startCSI();
}

void loop() {
  // Generate high-rate traffic (~50 pps)
  if (WiFi.status() == WL_CONNECTED && millis() - lastUdp > 20) {
    lastUdp = millis();
    udp.beginPacket(WiFi.gatewayIP(), 9);
    udp.write((uint8_t)0);
    udp.endPacket();
  }

  // Calibrate over 1000 packets (~10-20 seconds)
  if (csiStarted && !calibrated) {
    if (csiPackets < 1000) {
      baseline += currentVar;
      calCount++;
    } else {
      baseline = (calCount > 0) ? baseline / calCount : currentVar;
      calibrated = true;
      Serial.printf("Baseline: %.4f\n", baseline);
    }
  }

  if (calibrated) {
    // Adaptive threshold: 1.5x baseline noise
    motion = currentVar > (baseline * 1.5f + 5.0f);
  }

  display.clearDisplay();
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("WiFi CSI Motion");

  display.setCursor(0, 16);
  if (!csiStarted) {
    display.println("CSI not started");
  } else if (!calibrated) {
    display.print("Calibrating ");
    display.print(csiPackets);
    display.println("/1000");
  } else {
    display.print("Var: ");
    display.println(currentVar, 2);
    display.setCursor(0, 32);
    display.setTextSize(2);
    display.println(motion ? "MOTION" : "IDLE");
  }

  display.setTextSize(1);
  display.setCursor(0, 56);
  display.print("Pkts: ");
  display.println(csiPackets);

  display.display();
  delay(100);
}
