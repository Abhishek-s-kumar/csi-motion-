#include <WiFi.h>
#include <WiFiUdp.h>
#include <esp_wifi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <JBImprov.h>
#include <JBImprovBLE.h>   // FIX: Required for JBImprovBLE

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define BOOT_BTN_PIN 0

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
WiFiUDP udp;

JBImprov improv;
JBImprovBLE improvBLE;   // BLE transport now properly declared

// Rolling window for amplitude variance
const int WINDOW_SIZE = 50;
float ampHistory[WINDOW_SIZE];
int historyIndex = 0;
bool historyFilled = false;

volatile float currentVar = 0.0f;
volatile uint32_t csiPackets = 0;

bool csiStarted = false;
bool calibrated = false;
unsigned long calStart = 0;
float baseline = 0.0f;
int calCount = 0;
bool motion = false;
unsigned long lastUdp = 0;

void csiCallback(void *ctx, wifi_csi_info_t *info) {
  if (!info || !info->buf || info->len < 4) return;

  const int n = info->len / 2;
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

  ampHistory[historyIndex] = var;
  historyIndex = (historyIndex + 1) % WINDOW_SIZE;
  if (historyIndex == 0) historyFilled = true;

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
  pinMode(BOOT_BTN_PIN, INPUT_PULLUP);

  Wire.begin(17, 18);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("SSD1306 init failed");
    for (;;);
  }

  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.println("Starting...");
  display.display();

  // Hold BOOT at power-up to clear saved Wi-Fi credentials
  if (digitalRead(BOOT_BTN_PIN) == LOW) {
    delay(100);
    if (digitalRead(BOOT_BTN_PIN) == LOW) {
      Serial.println("BOOT held at startup: clearing Wi-Fi credentials");
      WiFi.disconnect(true, true);
      delay(200);
    }
  }

  // Initialize Improv BLE
  improv.setFirmware("CSI-Motion", "1.0.0");
  improv.setDeviceName("CSI-Prov");
  improv.addTransport(improvBLE);
  improv.begin();   // Required to start the Improv service

  // Reconnect with stored credentials; if none, BLE provisioning starts
  WiFi.mode(WIFI_STA);
  WiFi.begin();

  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("Waiting for WiFi...");
  display.println("BLE name: CSI-Prov");
  display.display();

  // Wait for Wi-Fi connection while keeping BLE responsive
  while (WiFi.status() != WL_CONNECTED) {
    improv.loop();
    delay(50);
    Serial.print(".");
  }

  Serial.println("\nWiFi connected");
  Serial.print("IP: ");
  Serial.println(WiFi.localIP());

  esp_wifi_set_ps(WIFI_PS_NONE);
  esp_wifi_set_promiscuous(true);
  startCSI();
}

void loop() {
  // Handle Improv BLE provisioning
  improv.loop();

  // Generate traffic for CSI
  if (WiFi.status() == WL_CONNECTED && millis() - lastUdp > 20) {
    lastUdp = millis();
    udp.beginPacket(WiFi.gatewayIP(), 9);
    udp.write((uint8_t)0);
    udp.endPacket();
  }

  // Calibration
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
    motion = currentVar > (baseline * 1.5f + 5.0f);
  }

  // OLED display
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
