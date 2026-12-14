#include "utils.h"
#include "core/wifi/wifi_common.h" //to return MAC addr
#include "scrollableTextArea.h"
#include <Preferences.h>
#include <globals.h>
#include <freertos/semphr.h>
#include <new>

/*********************************************************************
**  Function: backToMenu
**  sets the global var to be be used in the options second parameter
**  and returnToMenu will be user do handle the breaks of all loops

when using loopfunctions with an option to "Back to Menu", use:

add this option:
    options.push_back({"Main Menu", [=]() { backToMenu(); }});

while(1) {
    if(returnToMenu) break; // stop this loop and return to the previous loop

    ...
    loopOptions(options);
    ...
}
*/

void backToMenu() { returnToMenu = true; }

void addOptionToMainMenu() {
    returnToMenu = false;
    options.push_back({"Main Menu", backToMenu});
}

/***************************************************************************************
** Function name: getBattery()
** Description:   Returns the battery value from 1-100
***************************************************************************************/
int getBattery() {
    // Fuel gauge IC (GAUGE_*) or analog divider (ANALOG_BAT_PIN), see hal/power/gauge.*
    int percent = hal_gauge_get_percent();
    if (percent < 0) return 0;
    return (percent == 0) ? 1 : percent;
}

void updateClockTimezone() {
    timeClient.begin();
    timeClient.update();
    if (!timeClient.isTimeSet()) return;

    timeClient.setTimeOffset(bruceConfig.tmz * 3600);

    localTime = timeClient.getEpochTime() + (bruceConfig.dst ? 3600 : 0);

#if defined(HAS_RTC)
    struct tm *timeinfo = localtime(&localTime);
    RTC_TimeTypeDef TimeStruct;
    TimeStruct.Hours = timeinfo->tm_hour;
    TimeStruct.Minutes = timeinfo->tm_min;
    TimeStruct.Seconds = timeinfo->tm_sec;
    _rtc.SetTime(&TimeStruct);
    updateTimeStr(_rtc.getTimeStruct());
#else
    rtc.setTime(localTime);
    updateTimeStr(rtc.getTimeStruct());
    clock_set = true;
#endif
    // Update Internal clock to system time
    struct timeval tv = {.tv_sec = localTime};
    settimeofday(&tv, nullptr);
}

#if !defined(HAS_RTC)
// --- Persistent software clock (boards without an RTC chip) ---
// Boards without an RTC lose a set time on a full power-off. Periodically save
// the current epoch to NVS and restore it on boot, so the clock comes back
// close to correct (it re-syncs exactly via NTP/GPS when available). NVS (not
// the user filesystem) so it survives FS reformats and custom partition layouts.
#define CLOCK_PERSIST_NS "clock"
#define CLOCK_PERSIST_KEY "epoch"
#define CLOCK_PERSIST_INTERVAL_MS 300000 // 5 min: bounds NVS wear, <=5 min drift after power loss

static void time_persist_task(void *param) {
    Preferences prefs;
    uint32_t last_write_ms = 0;
    bool saved = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(60000)); // wake every minute
        if (!clock_set) continue;
        // Save promptly the first time the clock is set, then at most every 5 min.
        if (saved && (millis() - last_write_ms) < CLOCK_PERSIST_INTERVAL_MS) continue;
        if (prefs.begin(CLOCK_PERSIST_NS, false)) {
            prefs.putULong(CLOCK_PERSIST_KEY, (uint32_t)rtc.getEpoch());
            prefs.end();
            last_write_ms = millis();
            saved = true;
        }
    }
}

// Restore the last-saved time from NVS (if plausible) and start the periodic
// save task. Call once from init_clock() on boards without an RTC.
void restorePersistedClock() {
    Preferences prefs;
    if (prefs.begin(CLOCK_PERSIST_NS, true)) { // read-only
        uint32_t epoch = prefs.getULong(CLOCK_PERSIST_KEY, 0);
        prefs.end();
        if (epoch > 1735689600UL) { // sanity: only restore a plausible time (after 2025-01-01)
            rtc.setTime((unsigned long)epoch);
            clock_set = true;
            struct timeval tv = {.tv_sec = (time_t)epoch};
            settimeofday(&tv, nullptr);
        }
    }
    xTaskCreate(time_persist_task, "clockSave", 4096, NULL, 1, NULL);
}
#endif

void updateTimeStr(struct tm timeInfo) {
    if (bruceConfig.clock24hr) {
        // Use 24 hour format
        snprintf(
            timeStr, sizeof(timeStr), "%02d:%02d:%02d", timeInfo.tm_hour, timeInfo.tm_min, timeInfo.tm_sec
        );
    } else {
        // Use 12 hour format with AM/PM
        int hour12 = (timeInfo.tm_hour == 0)   ? 12
                     : (timeInfo.tm_hour > 12) ? timeInfo.tm_hour - 12
                                               : timeInfo.tm_hour;
        const char *ampm = (timeInfo.tm_hour < 12) ? "AM" : "PM";

        snprintf(
            timeStr, sizeof(timeStr), "%02d:%02d:%02d %s", hour12, timeInfo.tm_min, timeInfo.tm_sec, ampm
        );
    }
}

void showDeviceInfo() {
    ScrollableTextArea area = ScrollableTextArea("DEVICE INFO");

    area.addUiLine("Bruce Version: " + String(BRUCE_VERSION));
    area.addUiLine("EEPROM size: " + String(EEPROMSIZE));
    area.addUiLine("");
    area.addUiLine("[MEMORY]");
    area.addUiLine("Total heap: " + formatBytes(ESP.getHeapSize()));
    area.addUiLine("Free heap: " + formatBytes(ESP.getFreeHeap()));
    if (psramFound()) {
        area.addUiLine("Total PSRAM: " + formatBytes(ESP.getPsramSize()));
        area.addUiLine("Free PSRAM: " + formatBytes(ESP.getFreePsram()));
    }
    area.addUiLine("");
    area.addUiLine("[NETWORK]");
    area.addUiLine("MAC addr: " + String(WiFi.macAddress()));
    String localIP = WiFi.localIP().toString();
    String softAPIP = WiFi.softAPIP().toString();
    String ipStatus = (WiFi.isConnected()) ? (localIP != "0.0.0.0"    ? localIP
                                              : softAPIP != "0.0.0.0" ? softAPIP
                                                                      : "No valid IP")
                                           : "Not connected";
    area.addUiLine("IP address: " + ipStatus);
    area.addUiLine("");
    area.addUiLine("[STORAGE]");
    area.addUiLine("LittleFS total: " + formatBytes(LittleFS.totalBytes()));
    area.addUiLine("LittleFS used: " + formatBytes(LittleFS.usedBytes()));
    area.addUiLine("LittleFS free: " + formatBytes(LittleFS.totalBytes() - LittleFS.usedBytes()));
    area.addUiLine("");
    area.addUiLine("SD Card total: " + formatBytes(SD.totalBytes()));
    area.addUiLine("SD Card used: " + formatBytes(SD.usedBytes()));
    area.addUiLine("SD Card free: " + formatBytes(SD.totalBytes() - SD.usedBytes()));
    area.addUiLine("");

#ifndef USE_DUMMY_TFT
    area.addUiLine("[SCREEN]");
    area.addUiLine("Rotation: " + String(bruceConfigPins.rotation));
    area.addUiLine("Width: " + String(tftWidth) + "px");
    area.addUiLine("Height: " + String(tftHeight) + "px");
    area.addUiLine("Brightness: " + String(bruceConfig.bright) + "%");
    area.addUiLine("");
#endif

    area.addUiLine("[GPIO]");
    area.addUiLine("GROVE_SDA: " + String(bruceConfigPins.i2c_bus.sda));
    area.addUiLine("GROVE_SCL: " + String(bruceConfigPins.i2c_bus.scl));
    area.addUiLine("SYS_I2C_SDA: " + String(bruceConfigPins.sys_i2c.sda));
    area.addUiLine("SYS_I2C_SCL: " + String(bruceConfigPins.sys_i2c.scl));
    area.addUiLine("SERIAL TX: " + String(bruceConfigPins.uart_bus.tx));
    area.addUiLine("SERIAL RX: " + String(bruceConfigPins.uart_bus.rx));
    area.addUiLine("IR TX: " + String(bruceConfigPins.irTx));
    area.addUiLine("IR RX: " + String(bruceConfigPins.irRx));
    area.addUiLine("");

    auto addSpiBusLine = [&](const char *label, const BruceConfigPins::SPIPins &bus) {
        area.addUiLine(
            String(label) + ": " + String(bus.miso) + ", " + String(bus.mosi) + ", " + String(bus.sck) +
            ", " + String(bus.cs) + ", " + String(bus.io0) + ", " + String(bus.io2)
        );
    };
    area.addUiLine("SPI buses: MI, MO, SCK, CS, IO0, IO2");
    addSpiBusLine("Default", bruceConfigPins.outer_bus);
    addSpiBusLine("CC1101", bruceConfigPins.CC1101_bus);
    addSpiBusLine("nRF24", bruceConfigPins.NRF24_bus);
    addSpiBusLine("PN532", bruceConfigPins.PN532_bus);
    addSpiBusLine("SDCard", bruceConfigPins.SDCARD_bus);
#if !defined(LITE_VERSION)
    addSpiBusLine("ST25R", bruceConfigPins.ST25R_bus);
    addSpiBusLine("W5500", bruceConfigPins.W5500_bus);
    addSpiBusLine("LoRa", bruceConfigPins.LoRa_bus);
#endif
    area.addUiLine("");

    area.addUiLine("[BAT]");
    area.addUiLine("Charge: " + String(getBattery()) + "%");
    DeviceGaugeInfo gi;
    if (hal_gauge_get_info(gi)) {
#ifdef BQ27220_I2C_ADDRESS
        area.addUiLine("BQ27220 ADDR: " + String(BQ27220_I2C_ADDRESS));
#endif
        area.addUiLine("Curr Capacity: " + String(gi.remain_cap_mah) + "mAh");
        area.addUiLine("Full Capacity: " + String(gi.full_cap_mah) + "mAh");
        area.addUiLine("Design Capacity: " + String(gi.design_cap_mah) + "mAh");
        area.addUiLine("Charging: " + String(gi.charging));
        area.addUiLine("Charging Voltage: " + String(((double)gi.charging_mv / 1000.0)) + "V");
        area.addUiLine("Charging Current: " + String(gi.charging_ma) + "mA");
        area.addUiLine(
            arFormat("Time to Empty: %d days %d hrs %d mins", (int)(gi.time_to_empty_min / 1440),
                     (int)((gi.time_to_empty_min % 1440) / 60), (int)(gi.time_to_empty_min % 60))
        );
        area.addUiLine("Avg Power Use: " + String(gi.avg_power_mw) + "mW");
        area.addUiLine("Voltage: " + String(((double)gi.volt_mv / 1000.0)) + "V");
        area.addUiLine("Raw Voltage: " + String(gi.volt_raw_mv) + "mV");
        area.addUiLine("Curr Current: " + String(gi.curr_instant_ma) + "mA");
        area.addUiLine("Avg Current: " + String(gi.curr_average_ma) + "mA");
        area.addUiLine("Raw Current: " + String(gi.curr_raw_ma) + "mA");
    }

    area.show();
}

#if defined(HAS_TOUCH)
/*********************************************************************
** Function: touchHeatMap
** Touchscreen Mapping, include this function after reading the touchPoint
**********************************************************************/
void touchHeatMap(struct BruceTouchPoint t) {
    int third_x = tftWidth / 3;
    int third_y = tftHeight / 3;

    // The footer band always reads as PREV/SEL/NEXT (the labels TouchFooter() draws there).
    // Everything above it is opt-out via touchZoneOutsideFooterEnabled, so a screen that wants to
    // hit-test raw taps itself (see loopOptions()) can turn zone-reading off without losing the footer.
    if (t.y <= tftHeight && !touchZoneOutsideFooterEnabled) return;

    if (t.x > third_x * 0 && t.x < third_x * 1) PrevPress = true;
    if (t.x > third_x * 1 && t.x < third_x * 2 && ((t.y > third_y && t.y < third_y * 2) || t.y > tftHeight))
        SelPress = true;
    if (t.x > third_x * 2 && t.x < third_x * 3 && t.y > third_y) NextPress = true;
    if (t.x > third_x * 2 && t.x < third_x * 3 && t.y < third_y) EscPress = true;
    if (t.x > third_x * 1 && t.x < third_x * 2 && t.y < third_y) UpPress = true;
    if (t.x > third_x * 1 && t.x < third_x * 2 && t.y > third_y * 2 && t.y < third_y * 3) DownPress = true;
    /*
                        Touch area Map
                ________________________________ 0
                |         |   UP    |   Esc   |
                |         |_________|_________|_> third_y
                |         |   Sel   |         |
                |  Prev   |_________|  Next   |_> third_y*2
                |         |  Down   |         |
                |_________|_________|_________|_> third_y*3
                |__Prev___|___Sel___|__Next___| 20 pixel touch area where the touchFooter is drawn
                0         L third_x |         |
                                    Lthird_x*2|
                                              Lthird_x*3
    */
}

#endif

struct RemoteMenuScope::State {
    struct Entry { String label; bool enabled; };
    std::vector<Entry> entries;
    String title;
    uint8_t type;
    int index;
    int requested = -1;
};

namespace {
RemoteMenuScope::State *activeRemoteMenu = nullptr;
SemaphoreHandle_t remoteMenuMutex() {
    static StaticSemaphore_t storage;
    static SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);
    return handle;
}
struct RemoteMenuLock {
    RemoteMenuLock() { xSemaphoreTake(remoteMenuMutex(), portMAX_DELAY); }
    ~RemoteMenuLock() { xSemaphoreGive(remoteMenuMutex()); }
};
}

RemoteMenuScope::RemoteMenuScope(
    const std::vector<Option> &items, uint8_t type, const char *title, int index
) {
    _state = new (std::nothrow) State;
    if (!_state) return;
    _state->entries.reserve(items.size());
    for (const auto &item : items) _state->entries.push_back({item.label, item.enabled});
    _state->title = title ? title : "";
    _state->type = type;
    _state->index = index;
    RemoteMenuLock lock;
    activeRemoteMenu = _state;
}

RemoteMenuScope::~RemoteMenuScope() {
    suspend();
}

void RemoteMenuScope::suspend() {
    RemoteMenuLock lock;
    if (activeRemoteMenu == _state) activeRemoteMenu = nullptr;
    // No caller resumes a suspended scope. Holding its label vector until the
    // parent callback returns can pin internal RAM throughout a nested tool.
    // Readers use this same lock, so detach and destroy only after they finish.
    delete _state;
    _state = nullptr;
}

void RemoteMenuScope::updateIndex(int index) {
    RemoteMenuLock lock;
    if (_state && activeRemoteMenu == _state && index >= 0 && index < _state->entries.size())
        _state->index = index;
}

int RemoteMenuScope::takeSelection() {
    RemoteMenuLock lock;
    if (!_state || activeRemoteMenu != _state) return -1;
    int chosen = _state->requested;
    _state->requested = -1;
    return chosen;
}

bool requestRemoteMenuOption(int index, String *label) {
    RemoteMenuLock lock;
    if (!activeRemoteMenu || index < 0 || index >= activeRemoteMenu->entries.size() ||
        !activeRemoteMenu->entries[index].enabled) return false;
    if (label) *label = activeRemoteMenu->entries[index].label;
    activeRemoteMenu->requested = index;
    return true;
}

String getOptionsListText() {
    RemoteMenuLock lock;
    if (!activeRemoteMenu) return "No active menu\n";
    String result = "\nActual Menu: " + activeRemoteMenu->title + "\nOptions available:\n";
    for (size_t i = 0; i < activeRemoteMenu->entries.size(); ++i) {
        const auto &entry = activeRemoteMenu->entries[i];
        result += String(static_cast<int>(i) == activeRemoteMenu->index ? ">" : " ") + String(i) +
                  " - " + entry.label + (entry.enabled ? "\n" : " (disabled)\n");
    }
    return result;
}

String getOptionsJSON() {
    JsonDocument document;
    document["width"] = tftWidth;
    document["height"] = tftHeight;
    JsonArray entries = document["options"].to<JsonArray>();
    {
        RemoteMenuLock lock;
        document["menu"] = !activeRemoteMenu ? "custom_screen" :
                           activeRemoteMenu->type == 0 ? "main_menu" :
                           activeRemoteMenu->type == 1 ? "sub_menu" : "regular_menu";
        document["menu_title"] = activeRemoteMenu ? activeRemoteMenu->title : String("");
        document["active"] = activeRemoteMenu ? activeRemoteMenu->index : -1;
        if (activeRemoteMenu) {
            for (size_t i = 0; i < activeRemoteMenu->entries.size(); ++i) {
                JsonObject item = entries.add<JsonObject>();
                item["n"] = i;
                item["label"] = activeRemoteMenu->entries[i].label;
                item["enabled"] = activeRemoteMenu->entries[i].enabled;
            }
        }
    }
    String response;
    serializeJson(document, response); // escapes quotes, backslashes, controls and UTF-8 labels correctly
    return response;
}

/*********************************************************************
** Function: i2c_bulk_write
** Sends múltiple registers via I2C using a compact table.
   bulk_data example..
   const uint8_t bulk_data[] = {
      2, 0x00, 0x00,       // <- datalen = 2, reg = 0x00, data = 0x00
      3, 0x01, 0x00, 0x02, // <- datalen = 3, reg = 0x01, data = 0x00, 0x02
      0 };                 // <- datalen 0 is end of data.
**********************************************************************/
void i2c_bulk_write(TwoWire *wire, uint8_t addr, const uint8_t *bulk_data) {
    const uint8_t *p = bulk_data;
    while (true) {
        uint8_t datalen = *p++;
        if (datalen == 0) { break; } // --- end of table ---
        uint8_t reg = *p++;
        wire->beginTransmission(addr);
        wire->write(reg);
        for (uint8_t i = 0; i < datalen - 1; i++) { wire->write(*p++); }
        uint8_t error = wire->endTransmission();
        if (error != 0) { log_e("I2C Write error %d", error); }
        delay(1);
    }
}

String formatTimeDecimal(uint32_t totalMillis) {
    uint16_t minutes = totalMillis / 60000;
    float seconds = (totalMillis % 60000) / 1000.0;

    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%02d:%06.3f", minutes, seconds);
    return String(buffer);
}

void printMemoryUsage(const char *msg) {
    Serial.printf(
        "%s:\nPSRAM: [Free: %lu, max alloc: %lu],\nRAM: [Free: %lu, "
        "max alloc: %lu]\n\n",
        msg,
        ESP.getFreePsram(),
        ESP.getMaxAllocPsram(),
        ESP.getFreeHeap(),
        ESP.getMaxAllocHeap()
    );
}

String repeatString(int length, String character) {
    String result = "";
    for (int i = 0; i < length; i++) { result += character; }
    return result;
}

String formatBytes(uint64_t bytes) {
    const char *units[] = {"B", "KB", "MB", "GB", "TB"};
    int unitIndex = 0;
    float size = bytes;

    while (size >= 1024.0 && unitIndex < 4) {
        size /= 1024.0;
        unitIndex++;
    }

    if (unitIndex == 0) {
        return String(bytes) + " " + units[unitIndex];
    } else {
        return String(size, 2) + " " + units[unitIndex];
    }
}
