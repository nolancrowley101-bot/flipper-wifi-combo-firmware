/*
  Flipper WiFi Dev Board — Combo Selector ("factory" app)

  Boots first (and only) when otadata is blank/invalid, i.e. right after
  flashing, or whenever one of the three app images calls comboReturnToMenu()
  (triggered by the "+++MENU+++" sentinel line patched into each app's
  serial command handler). Picks which OTA app slot to boot into, persists
  the choice in NVS, then hands off via esp_ota_set_boot_partition() and
  never returns.

  Selection is driven purely over the same UART0 pins (GPIO43 TX / GPIO44
  RX, 115200 8N1) the Flipper's own generic "UART Terminal" tool already
  talks to — no custom Flipper app needed. The board has no physical
  button or screen of its own, so a short serial prompt with a timeout
  (falling back to the last choice) is the only selection UI that works
  on this hardware.
*/

#include <Arduino.h>
#include <Preferences.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"

#define LED_R_PIN 6
#define LED_G_PIN 5
#define LED_B_PIN 4
#define LED_ACTIVE_LOW true  // common-anode RGB LED on this board

static Preferences prefs;

struct AppSlot {
  const char* key;        // typed at the prompt
  const char* name;       // shown in the banner
  esp_partition_subtype_t subtype;
};

static const AppSlot kSlots[] = {
  { "1", "ESP32 Marauder",  ESP_PARTITION_SUBTYPE_APP_OTA_0 },
  { "2", "FlipperHTTP",     ESP_PARTITION_SUBTYPE_APP_OTA_1 },
  { "3", "WoL (wol-flipper)", ESP_PARTITION_SUBTYPE_APP_OTA_2 },
};
static const int kNumSlots = sizeof(kSlots) / sizeof(kSlots[0]);

static void ledWrite(bool r, bool g, bool b) {
  if (LED_ACTIVE_LOW) { r = !r; g = !g; b = !b; }
  digitalWrite(LED_R_PIN, r);
  digitalWrite(LED_G_PIN, g);
  digitalWrite(LED_B_PIN, b);
}

static void ledOff() { ledWrite(false, false, false); }

// Blinks white `count` times so the choice is visible with no serial
// terminal attached at all.
static void blinkSelection(int count) {
  for (int i = 0; i < count; i++) {
    ledWrite(true, true, true);
    delay(120);
    ledOff();
    delay(180);
  }
}

static int matchSlot(const String& line) {
  String s = line;
  s.trim();
  s.toUpperCase();
  if (s.length() == 0) return -1;
  for (int i = 0; i < kNumSlots; i++) {
    String key = kSlots[i].key;
    String name = kSlots[i].name;
    name.toUpperCase();
    if (s == key || s == name) return i;
  }
  return -1;
}

static void bootInto(int slotIndex) {
  const AppSlot& slot = kSlots[slotIndex];
  const esp_partition_t* part = esp_partition_find_first(
      ESP_PARTITION_TYPE_APP, slot.subtype, NULL);

  if (!part) {
    Serial.printf("[combo] ERROR: partition for '%s' not found in table\n", slot.name);
    blinkSelection(5);
    return;
  }

  prefs.putInt("sel", slotIndex);
  Serial.printf("[combo] Booting %s ...\n", slot.name);
  Serial.flush();
  blinkSelection(slotIndex + 1);

  esp_err_t err = esp_ota_set_boot_partition(part);
  if (err != ESP_OK) {
    Serial.printf("[combo] ERROR: esp_ota_set_boot_partition failed (%d)\n", (int)err);
    return;
  }
  delay(50);
  esp_restart();
}

void setup() {
  pinMode(LED_R_PIN, OUTPUT);
  pinMode(LED_G_PIN, OUTPUT);
  pinMode(LED_B_PIN, OUTPUT);
  ledOff();

  Serial.begin(115200);
  delay(200); // let the Flipper's UART bridge settle

  prefs.begin("combo", false);
  int lastSel = prefs.getInt("sel", 0); // default: Marauder

  Serial.println();
  Serial.println(F("==== Flipper WiFi Dev Board Combo Selector ===="));
  for (int i = 0; i < kNumSlots; i++) {
    Serial.printf("  %s) %s%s\n", kSlots[i].key, kSlots[i].name,
                   (i == lastSel) ? "   <- last used" : "");
  }
  Serial.println(F("Send a number within 8s, or wait to boot the last used app."));
  Serial.println(F("From inside any app, send the line +++MENU+++ to come back here."));

  unsigned long start = millis();
  int chosen = -1;
  String line = "";

  while (millis() - start < 8000) {
    if (Serial.available() > 0) {
      char c = (char)Serial.read();
      if (c == '\n' || c == '\r') {
        int m = matchSlot(line);
        if (m >= 0) { chosen = m; break; }
        line = "";
      } else {
        line += c;
      }
    }
    // Slow heartbeat blink on the currently-selected slot while waiting.
    if (((millis() - start) / 500) % 2 == 0) {
      blinkSelection(1);
    } else {
      delay(1);
    }
  }

  if (chosen < 0) chosen = lastSel;
  if (chosen < 0 || chosen >= kNumSlots) chosen = 0;

  bootInto(chosen);
  // If we ever get here, bootInto() failed; sit and blink red-ish so it's
  // obvious something is wrong rather than silently rebooting forever.
}

void loop() {
  ledWrite(true, false, false);
  delay(200);
  ledOff();
  delay(800);
}
