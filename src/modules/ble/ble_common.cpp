#include "ble_common.h"
#include "core/mykeyboard.h"
#include "core/radio_mem.h"
#include "core/ram_profile.h"
#include "core/utils.h"
#include "core/wifi/wifi_common.h"
#include "esp_bt.h"
#include "esp_mac.h"
#include "modules/badusb_ble/ducky_typer.h"
#if !defined(LITE_VERSION)
#include "BLE_Suite.h"
#endif

#define SERVICE_UUID "1bc68b2a-f3e3-11e9-81b4-2a2ae2dbcce4"
#define CHARACTERISTIC_RX_UUID "1bc68da0-f3e3-11e9-81b4-2a2ae2dbcce4"
#define CHARACTERISTIC_TX_UUID "1bc68efe-f3e3-11e9-81b4-2a2ae2dbcce4"

BLEScan *pBLEScan = nullptr;
int scanTime = SCANTIME;

bool bleNotifyRetry(NimBLECharacteristic *chr, const uint8_t *value, size_t length, uint8_t retries) {
    if (chr == nullptr) return false;
    if (chr->notify(value, length)) return true;
    for (uint8_t i = 0; i < retries; i++) {
        vTaskDelay(1);
        if (chr->notify(value, length)) return true;
    }
    return false;
}

bool bleNotifyRetry(NimBLECharacteristic *chr, uint8_t retries) {
    if (chr == nullptr) return false;
    if (chr->notify()) return true;
    for (uint8_t i = 0; i < retries; i++) {
        vTaskDelay(1);
        if (chr->notify()) return true;
    }
    return false;
}

#define ENDIAN_CHANGE_U16(x) ((((x) & 0xFF00) >> 8) + (((x) & 0xFF) << 8))

BLEServer *pServer = NULL;
BLEService *pService = NULL;
BLECharacteristic *pTxCharacteristic;
BLECharacteristic *pRxCharacteristic;
bool bleDataTransferEnabled = false;

bool deviceConnected = false;
bool oldDeviceConnected = false;

class MyServerCallbacks : public BLEServerCallbacks {
    void onConnect(BLEServer *pServer) { deviceConnected = true; };

    void onDisconnect(BLEServer *pServer) { deviceConnected = false; }
};

class MyCallbacks : public BLECharacteristicCallbacks {
    NimBLEAttValue data;
    void onWrite(NimBLECharacteristic *pCharacteristic) { data = pCharacteristic->getValue(); }
};
// NimBLE characteristics borrow their callback; they never delete it.
static MyCallbacks g_rxCallbacks;

uint8_t sta_mac[6];
char strID[18];
char strAddl[200];

void ble_info(const String &name, const String &address, const String &signal) {
    drawMainBorder();
    tft.setTextColor(bruceConfig.priColor);
    int rowStep = max(AR_LINE_H + 4, LH * FP + 10);
    int row1Y = BORDER_PAD_Y + FM * LH + 4;
    drawUiString("-=Information=-", BORDER_PAD_X, BORDER_PAD_Y, tftWidth - 2 * BORDER_PAD_X, 1);
    tft.drawString(arFormat("Name: %s", name.c_str()), BORDER_PAD_X, row1Y);
    tft.drawString(arFormat("Address: %s", address.c_str()), BORDER_PAD_X, row1Y + rowStep);
    tft.drawString(arFormat("Signal: %s dBm", signal.c_str()), BORDER_PAD_X, row1Y + 2 * rowStep);
    tft.drawCentreString(
        arFormat("Press %s to act", String(BTN_ALIAS).c_str()), tftWidth / 2, tftHeight - BORDER_PAD_X - AR_LINE_H, 1
    );

    delay(300);
    while (!check(SelPress)) {
        while (!check(SelPress)) { yield(); }
        returnToMenu = true;
        break;
    }
}

class AdvertisedDeviceCallbacks : public NimBLEScanCallbacks {};

static AdvertisedDeviceCallbacks g_scanCallbacks;

static bool is_ble_inited = false;

static void logBleLifecycle(const char *phase, int result = -1) {
    const unsigned long time = millis();
    const bool appInitialized = is_ble_inited;
    const bool nimbleInitialized = BLEDevice::isInitialized();
    const int controller = static_cast<int>(esp_bt_controller_get_status());
    const unsigned long dma = radioLargestDmaBlock();
    const unsigned long freeDma = heap_caps_get_free_size(MALLOC_CAP_DMA);
    const unsigned long heap = ESP.getFreeHeap();
    const unsigned long capacity = options.capacity();
    const bool hasScan = pBLEScan != nullptr;
    multi_heap_info_t dmaInfo{};
    multi_heap_info_t internalInfo{};
    heap_caps_get_info(&dmaInfo, MALLOC_CAP_DMA);
    heap_caps_get_info(&internalInfo, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    char line[192];
    auto writeLine = [&line](int length) {
        if (length <= 0) return;
        const size_t count = static_cast<size_t>(length);
        Serial.write(reinterpret_cast<const uint8_t *>(line), count < sizeof(line) ? count : sizeof(line) - 1);
    };
    writeLine(snprintf(
        line, sizeof(line),
        "[BLE-LIFE] %s t=%lu app=%d nimble=%d ctl=%d dma=%lu free_dma=%lu heap=%lu opts=%lu scan=%d rc=%d\n",
        phase, time, appInitialized, nimbleInitialized, controller, dma, freeDma, heap, capacity, hasScan,
        result
    ));
    const multi_heap_info_t *infos[] = {&dmaInfo, &internalInfo};
    const char *caps[] = {"dma", "internal8"};
    for (size_t i = 0; i < 2; i++) {
        const multi_heap_info_t &info = *infos[i];
        writeLine(snprintf(
            line, sizeof(line),
            "[BLE-HEAP] %s caps=%s free=%lu big=%lu used=%lu allocated_blocks=%lu free_blocks=%lu\n",
            phase, caps[i], static_cast<unsigned long>(info.total_free_bytes),
            static_cast<unsigned long>(info.largest_free_block), static_cast<unsigned long>(info.total_allocated_bytes),
            static_cast<unsigned long>(info.allocated_blocks), static_cast<unsigned long>(info.free_blocks)
        ));
    }
}

static bool finishBleControllerStop() {
    // A failed init can leave an SDK controller allocation without an initialized
    // NimBLE host. Release only after the host is stopped, and never permanently
    // release the controller's memory (subsequent BLE tools must still work).
    if (BLEDevice::isInitialized()) return false;
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_ENABLED &&
        esp_bt_controller_disable() != ESP_OK) return false;
    if (esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_INITED &&
        esp_bt_controller_deinit() != ESP_OK) return false;
    return esp_bt_controller_get_status() == ESP_BT_CONTROLLER_STATUS_IDLE;
}

bool stopBLEStack() {
    logBleLifecycle("stop-enter");
    if (pBLEScan && BLEDevice::isInitialized()) {
        pBLEScan->stop();
        pBLEScan->clearResults();
    }

    bool stopped = true;
    logBleLifecycle("stop-pre-deinit");
#if !defined(LITE_VERSION)
    if (BLEStateManager::isBLEActive() || BLEStateManager::getActiveClientCount() > 0) {
        BLEStateManager::deinitBLE(true);
        stopped = !BLEDevice::isInitialized();
        logBleLifecycle("stop-post-mgr", stopped);
    } else
#endif
    {
        // The library owns its singletons even when another module initialized it.
        // Do not use allocating getters to decide whether cleanup is needed.
        // Keep objects alive if stopping the host fails; a retry must not use dangling handles.
        stopped = BLEDevice::deinit(false);
        if (stopped) stopped = BLEDevice::deinit(true);
        logBleLifecycle("stop-post-direct", stopped);
    }
    if (!stopped || BLEDevice::isInitialized()) {
        is_ble_inited = BLEDevice::isInitialized();
        logBleLifecycle("stop-failed");
        return false;
    }

    pBLEScan = nullptr;
    pServer = nullptr;
    pService = nullptr;
    pTxCharacteristic = nullptr;
    pRxCharacteristic = nullptr;
    deviceConnected = false;
    oldDeviceConnected = false;
    bleDataTransferEnabled = false;
    is_ble_inited = false;
    BLEConnected = false;
#if !defined(LITE_VERSION)
    if (hid_ble) {
        delete hid_ble;
        hid_ble = nullptr;
    }
#endif
    // deinit(true) already deleted the library objects. Handles must stay null
    // even if the remaining SDK controller cleanup fails and needs a retry.
    const bool controllerStopped = finishBleControllerStop();
    logBleLifecycle(controllerStopped ? "stop-exit" : "stop-controller-failed", controllerStopped);
    return controllerStopped;
}

bool ble_scan_setup() {
    if (FORCE_RADIO_TEARDOWN_ON_SWITCH) {
        if (WiFi.getMode() != WIFI_MODE_NULL || wifiConnected) {
            wifiDisconnect();
            delay(200);
        }

        if (!stopBLEStack()) return false;
        delay(100);
    }

    RAM_LOG("ble-scan pre-init");
    logBleLifecycle("scan-pre-init");

    // FIX: Always try to init - if already init'd, it's a no-op
    if (!BLEDevice::isInitialized() && !radioHasMemForBle()) {
        displayError("Low RAM: free WiFi/SD first", true);
        returnToMenu = true;
        return false;
    }

    const bool initResult = BLEDevice::init("");
    is_ble_inited = initResult;
    logBleLifecycle("scan-post-init", initResult);
    if (!initResult) {
        stopBLEStack();
        displayError("Failed to init BLE scan", true);
        return false;
    }

    RAM_LOG("ble-scan post-init");
    pBLEScan = BLEDevice::getScan();
    if (!pBLEScan) {
        stopBLEStack();
        displayError("Failed to get scan object", true);
        return false;
    }

    pBLEScan->setScanCallbacks(&g_scanCallbacks);
    pBLEScan->setActiveScan(true);
    pBLEScan->setInterval(SCAN_INT);
    pBLEScan->setWindow(SCAN_WINDOW);
    pBLEScan->setDuplicateFilter(false);

    esp_read_mac(sta_mac, ESP_MAC_BT);

    sprintf(
        strID,
        "%02X:%02X:%02X:%02X:%02X:%02X",
        sta_mac[0],
        sta_mac[1],
        sta_mac[2],
        sta_mac[3],
        sta_mac[4],
        sta_mac[5]
    );
    vTaskDelay(100 / portTICK_PERIOD_MS);
    return true;
}

void ble_scan() {
    logBleLifecycle("scan-enter");
    displayTextLine("Scanning..");

    std::vector<Option>().swap(options);

    bool bleWasActiveBefore = BLEDevice::isInitialized();
#if !defined(LITE_VERSION)
    bleWasActiveBefore =
        bleWasActiveBefore || BLEStateManager::isBLEActive() || BLEStateManager::getActiveClientCount() > 0;
#endif

    auto stopScan = [bleWasActiveBefore]() {
        if (pBLEScan) { pBLEScan->stop(); }

        if (!bleWasActiveBefore) {
#if !defined(LITE_VERSION)
            if (!BLEStateManager::isBLEActive()) { stopBLEStack(); }
#else
            stopBLEStack();
#endif
        }
    };

    if (!ble_scan_setup() || pBLEScan == nullptr) {
        stopScan();
        displayError("Failed to init BLE scan");
        std::vector<Option>().swap(options);
        logBleLifecycle("scan-setup-fail");
        return;
    }

    pBLEScan->clearResults();

    try {
        BLEScanResults foundDevices = pBLEScan->getResults(scanTime * 1000, false);
        int deviceCount = foundDevices.getCount();
        int processedCount = 0;
        int maxToProcess = min(deviceCount, MAX_DISPLAY_DEVICES);
        // Reserve only the observed bounded list, after controller allocation.
        options.reserve(maxToProcess + 1);

        for (int i = 0; i < maxToProcess && processedCount < MAX_DISPLAY_DEVICES; i++) {
            const NimBLEAdvertisedDevice *advertisedDevice = foundDevices.getDevice(i);
            if (!advertisedDevice) continue;

            String bt_title = "";
            String bt_name;
            String bt_address;
            String bt_signal;

            bt_name = advertisedDevice->getName().c_str();
            bt_address = advertisedDevice->getAddress().toString().c_str();
            bt_signal = String(advertisedDevice->getRSSI());

            if (bt_name.isEmpty()) bt_name = "<no name>";
            else bt_title = bt_name;
            if (bt_title.isEmpty()) bt_title = bt_address;

            if (options.size() < MAX_DISPLAY_DEVICES) {
                options.emplace_back(bt_title.c_str(), [=]() { ble_info(bt_name, bt_address, bt_signal); });
                processedCount++;
            }
        }

        if (options.size() >= MAX_DISPLAY_DEVICES) { options.emplace_back("... and more devices", nullptr); }
    } catch (...) {
        stopScan();
        if (pBLEScan) { pBLEScan->clearResults(); }
        displayError("BLE scan error");
        std::vector<Option>().swap(options);
        logBleLifecycle("scan-catch");
        return;
    }

    stopScan();

    if (!options.empty()) {
        addOptionToMainMenu();
        loopOptions(options);
    } else {
        displayError("No devices found");
        delay(1000);
    }

    // Release the scan menu's enlarged capacity after its callbacks are no longer in use.
    std::vector<Option>().swap(options);
    logBleLifecycle("scan-release");
}

bool initBLEServer() {
    uint64_t chipid = ESP.getEfuseMac();
    String blename = "Bruce-" + String((uint8_t)(chipid >> 32), HEX);

    if (!is_ble_inited) {
        BLEDevice::init(blename.c_str());
        is_ble_inited = true;
    }

    pServer = BLEDevice::createServer();
    if (!pServer) {
        displayError("Failed to create BLE server");
        return false;
    }

    pServer->setCallbacks(new MyServerCallbacks());
    pService = pServer->createService(SERVICE_UUID);
    if (!pService) {
        displayError("Failed to create BLE service");
        return false;
    }

    pTxCharacteristic = pService->createCharacteristic(CHARACTERISTIC_RX_UUID, NIMBLE_PROPERTY::NOTIFY);
    if (!pTxCharacteristic) {
        displayError("Failed to create TX characteristic");
        return false;
    }

    pTxCharacteristic->addDescriptor(new NimBLE2904());
    pRxCharacteristic = pService->createCharacteristic(
        CHARACTERISTIC_TX_UUID, NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
    );
    if (!pRxCharacteristic) {
        displayError("Failed to create RX characteristic");
        return false;
    }
    pRxCharacteristic->setCallbacks(&g_rxCallbacks);

    return true;
}

void disPlayBLESend() {
    uint8_t senddata[2] = {0};
    tft.fillScreen(bruceConfig.bgColor);
    drawMainBorder();
    tft.setTextSize(FP);
    int contentY = STATUS_BAR_HEIGHT - 4;
    int contentH = tftHeight - contentY - 10;
    int textX = BORDER_PAD_X + 2;
    int rowStep = FM * LH + 9;
    int row1Y = contentY + FM * LH + 8;

    if (!pServer) {
        if (!initBLEServer()) {
            displayError("Failed to init BLE server");
            return;
        }
    }

    pServer->getAdvertising()->start();

    uint64_t chipid = ESP.getEfuseMac();
    String blename = "Bruce-" + String((uint8_t)(chipid >> 32), HEX);

    BLEConnected = true;

    bool wasConnected = false;
    bool first_run = true;
    while (!check(EscPress)) {
        if (deviceConnected) {
            if (!wasConnected) {
                tft.fillRect(BORDER_PAD_X, contentY, tftWidth - 2 * BORDER_PAD_X, contentH, TFT_BLACK);
                drawBLE_beacon(180, contentY + 2, TFT_BLUE);
                tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
                tft.setTextSize(FM);
                tft.setCursor(textX, row1Y);
                tft.printf("BLE Send\n");
                tft.setTextSize(FM);
            }
            tft.fillRect(BORDER_PAD_X, row1Y + 2 * rowStep, tftWidth - 2 * BORDER_PAD_X, LH * FM + 12, TFT_BLACK);
            tft.setCursor(textX, row1Y + 2 * rowStep);
            if (senddata[0] % 4 == 0) {
                tft.printf("0x%02X>    ", senddata[0]);
            } else if (senddata[0] % 4 == 1) {
                tft.printf("0x%02X>>   ", senddata[0]);
            } else if (senddata[0] % 4 == 2) {
                tft.printf("0x%02X >>  ", senddata[0]);
            } else if (senddata[0] % 4 == 3) {
                tft.printf("0x%02X  >  ", senddata[0]);
            }

            senddata[1]++;
            if (senddata[1] > 3) {
                senddata[1] = 0;
                senddata[0]++;
                pTxCharacteristic->setValue(senddata, 1);
                pTxCharacteristic->notify();
            }
            wasConnected = true;
        } else {
            if (wasConnected or first_run) {
                first_run = false;
                tft.fillRect(BORDER_PAD_X, contentY, tftWidth - 2 * BORDER_PAD_X, contentH, TFT_BLACK);
                tft.setTextSize(FM);
                tft.setCursor(textX, row1Y);
                tft.setTextColor(TFT_RED);
                tft.printf("BLE disconnect\n");
                tft.setCursor(textX, row1Y + rowStep);
                tft.setTextColor(tft.color565(18, 150, 219));

                tft.printf(String("Name:" + blename + "\n").c_str());
                tft.setCursor(textX, row1Y + 2 * rowStep);
                tft.printf("UUID:1bc68b2a\n");
                drawBLE_beacon(180, 40, TFT_DARKGREY);
            }
            wasConnected = false;
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }

    tft.setTextColor(TFT_WHITE);
    pServer->getAdvertising()->stop();
    BLEConnected = false;
}

void ble_test() {
    printf("ble test\n");

    if (!is_ble_inited) {
        printf("Init ble server\n");
        if (!initBLEServer()) {
            displayError("Failed to init BLE server");
            return;
        }
        delay(100);
    }

    disPlayBLESend();

    if (pServer) { pServer->getAdvertising()->stop(); }
    stopBLEStack();

    printf("Quit ble test\n");
}
