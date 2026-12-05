#include "PowerManager.h"
#include <stdio.h>

bool PowerManager::begin() {
    // No battery fuel gauge or VBAT divider is connected yet (USB-C only).
    return true;
}

PowerStatus PowerManager::readStatus() const {
    PowerStatus st;
    st.batteryInstalled = false;
    st.batteryPercent = -1; // Strictly never simulate battery percentage
    st.sourceLabel = "USB";
    return st;
}

void PowerManager::formatShort(char* buf, size_t len) const {
    PowerStatus st = readStatus();
    if (!st.batteryInstalled || st.batteryPercent < 0) {
        snprintf(buf, len, "%s / --%%", st.sourceLabel);
    } else {
        snprintf(buf, len, "%s / %d%%", st.sourceLabel, st.batteryPercent);
    }
}
