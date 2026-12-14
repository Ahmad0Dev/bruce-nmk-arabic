#include <cstdint>
#include <functional>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
using String = std::string;
#include "option.inc"
std::vector<Option> options;
static int checks = 0, failures = 0;
static int uiCalls = 0, initCalls = 0, stopCalls = 0, dataClears = 0, welcomeCalls = 0;
static int scanStops = 0, scanClears = 0, selectedCalls = 0, deadCaptures = 0;
static bool suspended = false;
static std::weak_ptr<int> selectedOwner;
static std::vector<std::weak_ptr<int>> otherOwners;
static std::vector<int> choices;
static size_t choicePos = 0;
static std::vector<int> actions;
static void expect(bool ok, const char *label) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL " << label << '\n'; }
}
static void checkReleased() {
    expect(suspended, "menu detached before callback");
    expect(options.empty(), "parent entries released before UI/init");
    expect(options.capacity() == 0, "parent storage released before UI/init");
    expect(!selectedOwner.expired(), "executing callback capture remains alive");
    for (const auto &owner : otherOwners) expect(owner.expired(), "unselected callback released");
}
struct RemoteStub { void suspend() { suspended = true; } };
struct ScannerDataStub { void clear() { ++dataClears; } } scannerData;
struct SelectedDeviceStub { String address, name; } g_selectedDevice;
struct ScanStub {
    void stop() { ++scanStops; }
    void clearResults() { expect(scanStops > 0, "scan stopped before results clear"); ++scanClears; }
};
static ScanStub scan;
static ScanStub *g_pBLEScan = nullptr;
static bool g_bleScanActive = false;
constexpr int ESP_PWR_LVL_P9 = 9;
struct BLEStateManager {
    static bool initBLE(const char *, int) { ++initCalls; checkReleased(); return true; }
    static void deinitBLE(bool clear) {
        expect(clear, "suite exit requests complete cleanup");
        expect(dataClears == 2, "suite data cleared at entry and exit");
        ++stopCalls;
    }
};
static void bleSpamMenuUi() { ++uiCalls; checkReleased(); }
static void showWelcomeScreen() { ++welcomeCalls; }
static const char **bleTextRow(const char **labels) { return labels; }
static int bleListLoop(const char *, int count, const char *, const char **labels, int *) {
    expect(count == 12, "suite item count preserved");
    expect(std::string(labels[11]) == "BLE Sniffer", "last suite item preserved");
    if (choicePos >= choices.size()) { expect(false, "unexpected extra suite loop"); return -1; }
    return choices[choicePos++];
}
static void BLE_Sniffer() { actions.push_back(11); }
static void executeAttackWithTargetScan(int n) { actions.push_back(n); }
#if defined(OLD_SPAM)
#include "old-spam.inc"
#elif defined(OLD_SUITE)
#include "old-suite.inc"
#else
#include "entries.inc"
#endif
static void dispatch() {
    const size_t chosen = 0;
    RemoteStub remoteMenu;
#include "dispatch.inc"
}
static void runCase(bool suite, int capacity, bool scanPresent, std::vector<int> menuChoices) {
    std::vector<Option>().swap(options);
    options.reserve(capacity);
    suspended = false;
    uiCalls = initCalls = stopCalls = dataClears = welcomeCalls = scanStops = scanClears = selectedCalls = 0;
    choices = std::move(menuChoices); choicePos = 0; actions.clear(); otherOwners.clear();
    g_pBLEScan = scanPresent ? &scan : nullptr;
    g_bleScanActive = scanPresent;
    g_selectedDevice.address = "synthetic-address"; g_selectedDevice.name = "synthetic-name";
    {
        auto owner = std::make_shared<int>(17);
        selectedOwner = owner;
        options.emplace_back("selected", [owner, suite]() {
            ++selectedCalls;
            if (*owner != 17) ++deadCaptures;
            if (suite) BleSuiteMenu(); else spamMenu();
            expect(*owner == 17, "selected capture survives entry return");
        });
    }
    for (int i = 1; i < capacity; ++i) {
        auto owner = std::make_shared<int>(i);
        otherOwners.push_back(owner);
        options.emplace_back(std::string(128, 'x'), [owner]() { (void)owner; });
    }
    dispatch();
    expect(selectedCalls == 1, "selected callback invoked exactly once");
    expect(selectedOwner.expired(), "selected callback released after return");
    expect(options.empty() && options.capacity() == 0, "empty menu stays released after return");
    if (suite) {
        expect(initCalls == 1 && stopCalls == 1, "suite init and exit each invoked once");
        expect(welcomeCalls == 1, "suite welcome behavior preserved");
        expect(g_selectedDevice.address.empty() && g_selectedDevice.name.empty(), "selected device cleared");
        expect(scanStops == (scanPresent ? 1 : 0) && scanClears == (scanPresent ? 1 : 0), "scan cleanup preserved");
        expect(!g_bleScanActive, "scan state cleared");
        expect(choicePos == choices.size(), "all chosen local actions consumed");
        std::vector<int> expectedActions(choices.begin(), choices.end() - 1);
        expect(actions == expectedActions, "suite routing unchanged");
    } else expect(uiCalls == 1 && initCalls == 0, "spam entry opens UI only");
    std::vector<Option>().swap(options);
}
int main() {
    for (int repeat = 0; repeat < 20; ++repeat) {
        for (int capacity : {1, 16, 256}) {
            runCase(false, capacity, false, {});
            runCase(true, capacity, false, {-1});
            runCase(true, capacity, true, {0, 5, 11, -1});
        }
    }
    expect(deadCaptures == 0, "no invalid selected callback capture");
    std::cout << "{\"checks\":" << checks << ",\"failures\":" << failures << "}\n";
    return failures ? 1 : 0;
}
