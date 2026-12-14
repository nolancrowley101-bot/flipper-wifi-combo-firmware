#pragma once

// Switches the OTA boot pointer to the "factory" selector partition and
// reboots into it. Only meaningful when flashed with the combo partition
// table (which defines a "factory" app partition); a no-op otherwise.
void comboReturnToMenu();
