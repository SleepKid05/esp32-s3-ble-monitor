#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <math.h>
#include <NimBLEDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <atomic>
#include <esp_system.h>
#include "ui_animation.h"

#ifndef MONITOR_SERIAL_DIAGNOSTICS
#define MONITOR_SERIAL_DIAGNOSTICS 0
#endif

// Screen: SCL=12 SDA=11 RES=8 DC=9 CS=10; power=3.3V.
constexpr int TFT_SCLK = 12, TFT_MOSI = 11, TFT_RST = 8;
constexpr int TFT_DC = 9, TFT_CS = 10;
Adafruit_ST7789 tft(TFT_CS, TFT_DC, TFT_RST);
constexpr uint16_t BG = 0x0842, CARD = 0x10A4, MUTED = 0x9CD3;
constexpr uint16_t CYAN = 0x07FF, GREEN = 0x47F0, WHITE = 0xFFFF;
constexpr char DEVICE_NAME[] = "S3-Desktop-N1";
constexpr char SERVICE_UUID[] = "b54b0001-6f0a-4c3d-9e8f-1d2a3b4c5d6e";
constexpr char DATA_UUID[] = "b54b0002-6f0a-4c3d-9e8f-1d2a3b4c5d6e";
struct Packet { char text[160]; };
QueueHandle_t packets;
std::atomic<bool> restartAdvertising{false};
bool connected = false;  // True only after receiving valid monitoring data.
uint32_t lastPacket = 0;
float history[60] = {};
int samples = 0;
std::atomic<bool> bleLink{false};
std::atomic<uint32_t> connects{0}, disconnects{0}, writes{0}, drops{0};
std::atomic<int> negotiatedMtu{23};
uint32_t accepted = 0, rejected = 0;
int resetReason = 0;

// Only small changing regions are buffered: about 19 KiB, no full-screen framebuffer.
GFXcanvas16 metricCanvas(76, 31);
GFXcanvas16 rowCanvas(300, 24);
monitor_ui::SmoothPercent animated[3];
int lastPercent[3] = {-2, -2, -2}, lastBar[3] = {-2, -2, -2};
struct Reading {
  float temp = -1, usedMiB = -1, totalMiB = -1, down = -1, up = -1;
  int hour = 0, minute = 0, second = 0;
} latest;
float previousHistory[60] = {};
int previousSamples = 0;
uint32_t historyStarted = 0;
bool detailsDirty = true, historyDirty = true, chartAnimating = false;

// Write diagnostics to both native USB CDC and the board UART bridge.
// Keep all Serial output outside BLE callbacks.
void logLine(const char *text) {
#if MONITOR_SERIAL_DIAGNOSTICS
  Serial.println(text);
  Serial0.println(text);
#else
  (void)text;
#endif
}

void label(int x, int y, const char *value, uint16_t color, int size = 1) {
  tft.setCursor(x, y);
  tft.setTextColor(color);
  tft.setTextSize(size);
  tft.print(value);
}

void frame() {
  tft.fillScreen(BG);
  label(12, 10, "DESKTOP MONITOR", WHITE, 2);
  tft.drawFastHLine(12, 34, 296, CARD);
  tft.fillRoundRect(10, 44, 96, 60, 8, CARD);
  tft.fillRoundRect(112, 44, 96, 60, 8, CARD);
  tft.fillRoundRect(214, 44, 96, 60, 8, CARD);
  label(20, 52, "CPU LOAD", MUTED);
  label(122, 52, "MEMORY", MUTED);
  label(224, 52, "GPU LOAD", MUTED);
  label(12, 110, "GPU TEMP", MUTED);
  label(174, 110, "VRAM USED / TOTAL", MUTED);
  label(12, 148, "NETWORK / KiB/s", MUTED);
  label(12, 178, "CPU HISTORY / 60 SAMPLES", MUTED);
  tft.drawFastHLine(12, 217, 296, CARD);
}

void metric(int index, int x, float value, uint16_t color, bool force) {
  int percent = value < 0 ? -1 : (int)(value + 0.5f);
  int width = value < 0 ? 0 : (int)(value * 0.76f + 0.5f);
  if (width > 76) width = 76;
  if (!force && percent == lastPercent[index] && width == lastBar[index]) return;
  lastPercent[index] = percent;
  lastBar[index] = width;
  metricCanvas.fillScreen(CARD);
  char text[16];
  if (percent < 0) snprintf(text, sizeof(text), "--%%");
  else snprintf(text, sizeof(text), "%d%%", percent);
  metricCanvas.setCursor(0, 1);
  metricCanvas.setTextColor(color);
  metricCanvas.setTextSize(2);
  metricCanvas.print(text);
  metricCanvas.fillRect(0, 24, 76, 5, BG);
  if (width > 0) metricCanvas.fillRect(0, 24, width, 5, color);
  tft.drawRGBBitmap(x, 67, metricCanvas.getBuffer(), 76, 31);
}

void rowLabel(int x, int y, const char *text, uint16_t color, int size = 1) {
  rowCanvas.setCursor(x, y);
  rowCanvas.setTextColor(color);
  rowCanvas.setTextSize(size);
  rowCanvas.print(text);
}

void pushRow(int x, int y, int height) {
  // Canvas and transfer widths are both 300: rows have the same pixel stride.
  tft.drawRGBBitmap(x, y, rowCanvas.getBuffer(), 300, height);
}

void drawDetails(bool force) {
  static char lastTemp[24] = "", lastVram[40] = "", lastNet[64] = "";
  char temp[24], vram[40], net[64];
  if (latest.temp < 0) snprintf(temp, sizeof(temp), "-- C");
  else snprintf(temp, sizeof(temp), "%.0f C", latest.temp);
  if (latest.usedMiB < 0 || latest.totalMiB <= 0) snprintf(vram, sizeof(vram), "-- / -- GiB");
  else snprintf(vram, sizeof(vram), "%.1f / %.1f GiB", latest.usedMiB / 1024, latest.totalMiB / 1024);
  if (latest.down < 0) snprintf(net, sizeof(net), "DOWN --   UP --");
  else snprintf(net, sizeof(net), "DOWN %.1f   UP %.1f", latest.down, latest.up);
  if (force || strcmp(temp, lastTemp) || strcmp(vram, lastVram)) {
    strcpy(lastTemp, temp); strcpy(lastVram, vram);
    rowCanvas.fillScreen(BG);
    rowLabel(0, 2, temp, (int)(latest.temp + 0.5f) >= 85 ? ST77XX_ORANGE : GREEN, 2);
    rowLabel(162, 5, vram, WHITE);
    pushRow(12, 122, 21);
  }
  if (force || strcmp(net, lastNet)) {
    strcpy(lastNet, net);
    rowCanvas.fillScreen(BG);
    rowLabel(0, 1, net, latest.down < 0 ? MUTED : WHITE);
    pushRow(12, 160, 14);
  }
}

void status(bool force) {
  static char previous[48] = "", previousClock[12] = "";
  const char *text = connected ? "BLE DATA ONLINE" : (bleLink.load() ? "BLE LINK UP / NO DATA" : "WAITING FOR BLE LINK");
  char clock[12] = "";
  if (connected) snprintf(clock, sizeof(clock), "%02d:%02d:%02d", latest.hour, latest.minute, latest.second);
  if (!force && !strcmp(previous, text) && !strcmp(previousClock, clock)) return;
  strcpy(previous, text); strcpy(previousClock, clock);
  rowCanvas.fillScreen(BG);
  rowLabel(2, 1, text, connected ? GREEN : MUTED);
  rowLabel(248, 1, clock, WHITE);
  pushRow(10, 224, 12);
}

int chartY(float percent) { return 22 - (int)(percent * 0.22f + 0.5f); }

void drawHistory(uint32_t now, bool force) {
  if (!force && !historyDirty && !chartAnimating) return;
  float t = monitor_ui::ease(monitor_ui::progress(monitor_ui::elapsed(now, historyStarted), monitor_ui::kTransitionMs));
  chartAnimating = previousSamples > 0 && samples > 0 && t < 1;
  rowCanvas.fillScreen(BG);
  if (!chartAnimating) {
    for (int i = 1; i < samples; ++i)
      rowCanvas.drawLine((i - 1) * 5, chartY(history[i - 1]), i * 5, chartY(history[i]), CYAN);
    if (samples == 1) rowCanvas.drawPixel(0, chartY(history[0]), CYAN);
  } else if (previousSamples == 60) {
    int offset = (int)(5 * t + 0.5f);
    for (int i = 1; i < 60; ++i)
      rowCanvas.drawLine((i - 1) * 5 - offset, chartY(previousHistory[i - 1]), i * 5 - offset, chartY(previousHistory[i]), CYAN);
    rowCanvas.drawLine(295 - offset, chartY(previousHistory[59]), 300 - offset, chartY(history[59]), CYAN);
  } else {
    for (int i = 1; i < previousSamples; ++i)
      rowCanvas.drawLine((i - 1) * 5, chartY(previousHistory[i - 1]), i * 5, chartY(previousHistory[i]), CYAN);
    int x = (previousSamples - 1) * 5;
    int oldY = chartY(previousHistory[previousSamples - 1]), newY = chartY(history[samples - 1]);
    rowCanvas.drawLine(x, oldY, x + (int)(5 * t + 0.5f), oldY + (int)((newY - oldY) * t), CYAN);
  }
  pushRow(12, 190, 24);
  historyDirty = false;
}

void clearMetrics() {
  for (int i = 0; i < 3; ++i) animated[i].set(-1, millis());
  latest = Reading{};
  samples = previousSamples = 0;
  chartAnimating = false;
  detailsDirty = historyDirty = true;
}

void renderUi(uint32_t now, bool force = false) {
  metric(0, 20, animated[0].value(now), CYAN, force);
  metric(1, 122, animated[1].value(now), GREEN, force);
  metric(2, 224, animated[2].value(now), ST77XX_ORANGE, force);
  if (force || detailsDirty) { drawDetails(force); detailsDirty = false; }
  drawHistory(now, force);
  status(force);
  static uint32_t lastDiagnostic = 0;
  if (force || now - lastDiagnostic >= 1000) {
    lastDiagnostic = now;
    char line[80];
    snprintf(line, sizeof(line), "S2 UP%lus L%d W%lu OK%lu BAD%lu", (unsigned long)(now / 1000),
      (int)bleLink.load(), (unsigned long)writes.load(), (unsigned long)accepted, (unsigned long)rejected);
    rowCanvas.fillScreen(BG);
    rowLabel(0, 0, line, WHITE);
    pushRow(12, 26, 8);
  }
}

void parsePacket(const char *line) {
  float cpu, mem, down, up;
  float gpu = -1, temp = -1, vramUsed = -1, vramTotal = -1;
  int h, m, s, end = 0;
  if (strncmp(line, "M2,", 3) == 0) {
    if (sscanf(line, "M2,%f,%f,%f,%f,%f,%f,%f,%f,%d,%d,%d%n",
        &cpu, &mem, &gpu, &temp, &vramUsed, &vramTotal, &down, &up, &h, &m, &s, &end) != 11) return;
  } else {
    // Old PC clients still display CPU/RAM, with GPU marked unavailable.
    if (sscanf(line, "M,%f,%f,%f,%f,%d,%d,%d%n", &cpu, &mem, &down, &up, &h, &m, &s, &end) != 7) return;
  }
  if (line[end] != '\0' || !isfinite(cpu) || !isfinite(mem) || !isfinite(down) || !isfinite(up)) return;
  if (!isfinite(gpu) || !isfinite(temp) || !isfinite(vramUsed) || !isfinite(vramTotal)) return;
  if (cpu < 0 || cpu > 100 || mem < 0 || mem > 100 || down < 0 || up < 0) return;
  if (gpu != -1 && (gpu < 0 || gpu > 100)) return;
  if (temp != -1 && (temp < 0 || temp > 150)) return;
  bool noVram = vramUsed == -1 && vramTotal == -1;
  if (!noVram && (vramUsed < 0 || vramTotal <= 0 || vramUsed > vramTotal || vramTotal > 1048576)) return;
  if (h < 0 || h > 23 || m < 0 || m > 59 || s < 0 || s > 59) return;
  ++accepted;
  connected = true;
  lastPacket = millis();
  animated[0].set(cpu, lastPacket);
  animated[1].set(mem, lastPacket);
  animated[2].set(gpu, lastPacket);
  latest.temp = temp; latest.usedMiB = vramUsed; latest.totalMiB = vramTotal;
  latest.down = down; latest.up = up;
  latest.hour = h; latest.minute = m; latest.second = s;
  detailsDirty = true;
  memcpy(previousHistory, history, sizeof(history));
  previousSamples = samples;
  historyStarted = lastPacket;
  if (samples < 60) history[samples++] = cpu;
  else {
    for (int i = 0; i < 59; ++i) history[i] = history[i + 1];
    history[59] = cpu;
  }
  historyDirty = true;
}

// BLE callbacks run on another task: queue complete lines, draw only in loop().
class DataCallbacks : public NimBLECharacteristicCallbacks {
  Packet pending{};
  size_t used = 0;
  bool dropping = false;
public:
  void reset() { used = 0; dropping = false; }
  void onWrite(NimBLECharacteristic *characteristic) override {
    writes.fetch_add(1);
    auto value = characteristic->getValue();
    for (size_t i = 0; i < value.length(); ++i) {
      char ch = value[i];
      if (ch == '\r') continue;
      if (ch == '\n') {
        pending.text[used] = '\0';
        if (!dropping && xQueueSend(packets, &pending, 0) != pdTRUE) drops.fetch_add(1);
        reset();
      } else if (!dropping) {
        // Reject embedded NUL and oversized lines until the next newline.
        if (ch != '\0' && used < sizeof(pending.text) - 1) pending.text[used++] = ch;
        else dropping = true;
      }
    }
  }
};
DataCallbacks dataCallbacks;

class ServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer *server) override {
    dataCallbacks.reset();
    xQueueReset(packets);
    connects.fetch_add(1);
    bleLink.store(true);
  }
  void onDisconnect(NimBLEServer *server) override {
    bleLink.store(false);
    disconnects.fetch_add(1);
    restartAdvertising.store(true);
  }
  void onMTUChange(uint16_t mtu, ble_gap_conn_desc *desc) override {
    negotiatedMtu.store(mtu);
  }
};
ServerCallbacks serverCallbacks;

void setup() {
  resetReason = (int)esp_reset_reason();
  Serial.begin(115200);
  Serial0.begin(115200);
  char boot[96];
  snprintf(boot, sizeof(boot), "BOOT S2 smooth UI reset=%d heap=%lu", resetReason, (unsigned long)ESP.getFreeHeap());
  logLine(boot);
  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  tft.init(240, 320);
  tft.setSPISpeed(20000000);
  tft.setRotation(1);  // Landscape 320x240; use 3 to flip by 180 degrees.
  tft.setTextWrap(false);
  if (!metricCanvas.getBuffer() || !rowCanvas.getBuffer()) {
    tft.fillScreen(BG);
    label(12, 12, "DISPLAY BUFFER ERROR", ST77XX_RED);
    while (true) delay(1000);
  }
  metricCanvas.setTextWrap(false);
  rowCanvas.setTextWrap(false);
  frame();
  clearMetrics();
  renderUi(millis(), true);
  packets = xQueueCreate(4, sizeof(Packet));
  if (!packets) {
    label(12, 146, "ERROR: PACKET QUEUE", ST77XX_RED);
    while (true) delay(1000);
  }
  logLine("DISPLAY ready; BLE init starting");
  NimBLEDevice::init(DEVICE_NAME);
  logLine("BLE init complete");
  NimBLEServer *server = NimBLEDevice::createServer();
  server->setCallbacks(&serverCallbacks, false);
  server->advertiseOnDisconnect(false);
  NimBLEService *service = server->createService(SERVICE_UUID);
  NimBLECharacteristic *data = service->createCharacteristic(DATA_UUID, NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::WRITE, 160);
  data->setValue("N1 READY");
  data->setCallbacks(&dataCallbacks);
  service->start();
  logLine("GATT service started");
  NimBLEAdvertising *advertising = NimBLEDevice::getAdvertising();
  advertising->addServiceUUID(SERVICE_UUID);
  advertising->setScanResponse(true);
  advertising->start();
  logLine("ADV started: S3-Desktop-N1");
}

void loop() {
  if (restartAdvertising.exchange(false)) {
    logLine("BLE disconnected; restarting advertising");
    NimBLEDevice::startAdvertising();
  }
  Packet packet;
  while (xQueueReceive(packets, &packet, 0) == pdTRUE) {
    uint32_t before = accepted;
    parsePacket(packet.text);
    if (accepted == before) ++rejected;
  }
  static uint32_t lastRender = 0, lastLog = 0;
  uint32_t now = millis();
  if (MONITOR_SERIAL_DIAGNOSTICS && now - lastLog >= 5000) {
    lastLog = now;
    char line[240];
    snprintf(line, sizeof(line),
      "S2 up=%lus reset=%d link=%d connects=%lu disconnects=%lu mtu=%d writes=%lu ok=%lu bad=%lu drops=%lu heap=%lu",
      (unsigned long)(now / 1000), resetReason, (int)bleLink.load(),
      (unsigned long)connects.load(), (unsigned long)disconnects.load(), 
      negotiatedMtu.load(), (unsigned long)writes.load(), (unsigned long)accepted,
      (unsigned long)rejected, (unsigned long)drops.load(), (unsigned long)ESP.getFreeHeap());
    logLine(line);
  }
  if (connected && (uint32_t)(millis() - lastPacket) > 4000) {
    connected = false;
    clearMetrics();
  }
  if (now - lastRender >= monitor_ui::kFrameIntervalMs) {
    lastRender = now;
    renderUi(now);
  }
  delay(2);
}

