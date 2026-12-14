#ifndef __UTILS_H__
#define __UTILS_H__
#include <Arduino.h>
#include <Wire.h>
#include <vector>
struct Option;

// The UI owns each scope; serial/WebUI only read its immutable labels and enqueue a selection.
class RemoteMenuScope {
public:
    struct State;
    RemoteMenuScope(const std::vector<Option> &items, uint8_t type, const char *title, int index);
    ~RemoteMenuScope();
    RemoteMenuScope(const RemoteMenuScope &) = delete;
    RemoteMenuScope &operator=(const RemoteMenuScope &) = delete;
    void updateIndex(int index);
    int takeSelection();
    // Terminal: detach readers and release the snapshot before invoking a tool.
    // Repeated calls are safe; this scope is never resumed after suspension.
    void suspend();

private:
    State *_state = nullptr;
};

String getOptionsListText();
bool requestRemoteMenuOption(int index, String *label = nullptr);
void backToMenu();
void addOptionToMainMenu();
int getBattery() __attribute__((weak));
void updateClockTimezone();
#if !defined(HAS_RTC)
void restorePersistedClock();
#endif
void updateTimeStr(struct tm timeInfo);
void showDeviceInfo();
String formatTimeDecimal(uint32_t totalMillis);
String getOptionsJSON();
void touchHeatMap(struct BruceTouchPoint t);
void i2c_bulk_write(TwoWire *wire, uint8_t addr, const uint8_t *bulk_data);
void printMemoryUsage(const char *msg = "");
String repeatString(int length, String character);
String formatBytes(uint64_t bytes);
#endif
