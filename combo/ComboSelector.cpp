/*
  Shared across all three app images in the combo build. Called when the
  "+++MENU+++" sentinel line is seen on the UART. Switches the OTA boot
  pointer back to the "factory" selector partition and reboots into it.
  Never returns on success.
*/

#include <Arduino.h>
#include "esp_ota_ops.h"
#include "esp_partition.h"

void comboReturnToMenu() {
  const esp_partition_t* factory = esp_partition_find_first(
      ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);

  if (!factory) {
    // No factory partition in the flashed table (e.g. a non-combo build) —
    // nothing to return to.
    return;
  }

  Serial.println(F("[combo] Returning to selector menu..."));
  Serial.flush();
  esp_ota_set_boot_partition(factory);
  delay(50);
  esp_restart();
}
