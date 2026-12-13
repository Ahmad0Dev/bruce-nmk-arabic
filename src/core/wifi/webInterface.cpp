#include "webInterface.h"
#include "core/display.h"    // using displayRedStripe as error msg
#include "core/mykeyboard.h" // using keyboard when calling rename
#include "core/passwords.h"
#include "core/ram_profile.h"
#include "core/sd_functions.h" // using sd functions called to rename and manage sd files
#include "core/serialcmds.h"
#include "core/settings.h"
#include "core/utils.h"
#include "core/wifi/wifi_common.h" // using common wifisetup
#include "esp_task_wdt.h"
#include "webFiles.h"
#include <MD5Builder.h>
#include <cstddef>
#include <esp32-hal-psram.h>
#include <esp_heap_caps.h>
#include <esp_random.h>
#include <freertos/semphr.h>
#include <new>
#include <memory>
#include <algorithm>
#include <globals.h>

File uploadFile;
FS _webFS = LittleFS;
// WiFi as a Client
const int default_webserverporthttp = 80;

// WiFi as an Access Point
IPAddress AP_GATEWAY(172, 0, 0, 1); // Gateway

AsyncWebServer *server = nullptr; // initialise webserver
const char *host = "bruce";
String uploadFolder = "";
static bool mdnsRunning = false;
static SemaphoreHandle_t webFileMutex = nullptr;

// Serialize WebUI file mutations, including upload callbacks, so checking an
// existing name and committing a staged save cannot race another WebUI write.
class WebFileGuard {
    bool locked = false;
public:
    WebFileGuard() { locked = webFileMutex && xSemaphoreTake(webFileMutex, portMAX_DELAY) == pdTRUE; }
    ~WebFileGuard() { if (locked) xSemaphoreGive(webFileMutex); }
    explicit operator bool() const { return locked; }
};

static bool validWebPath(const String &path, bool rootAllowed = false) {
    if (!path.startsWith("/") || (!rootAllowed && path == "/") || path.indexOf('\\') >= 0) return false;
    const String bounded = path + "/";
    if (bounded.indexOf("/../") >= 0 || bounded.indexOf("/./") >= 0) return false;
    for (size_t i = 0; i < path.length(); ++i) if (static_cast<uint8_t>(path[i]) < 0x20) return false;
    return true;
}

static FS *webStorage(AsyncWebServerRequest *request, const String &drive) {
    if (drive == "LittleFS" || drive.isEmpty()) return &LittleFS;
    if (drive == "SD") {
        if (sdcardMounted) return &SD;
        request->send(503, "text/plain", "SD card is not mounted");
    } else request->send(400, "text/plain", "Invalid storage device");
    return nullptr;
}
static FS *webStorage(AsyncWebServerRequest *request) { return webStorage(request, request->arg("fs")); }

// The caller holds WebFileGuard. Never open the original with FILE_WRITE.
// A failed rollback leaves the previous bytes at the returned recovery path.
static int saveWebFile(FS &fs, const String &path, const uint8_t *data, size_t size,
                       bool createOnly, String &recoveryPath) {
    recoveryPath = "";
    const bool existed = fs.exists(path);
    if (createOnly && existed) return 409;
    if (existed) {
        File current = fs.open(path, FILE_READ);
        if (!current) return 507;
        const bool directory = current.isDirectory();
        current.close();
        if (directory) return 409;
    }
    String temporary, previous;
    for (unsigned i = 0; i < 8; ++i) {
        temporary = path + ".web-" + String(esp_random(), HEX);
        previous = temporary + ".previous";
        if (!fs.exists(temporary) && !fs.exists(previous)) break;
        temporary = "";
    }
    if (temporary.isEmpty()) return 503;
    File output = fs.open(temporary, FILE_WRITE);
    bool complete = static_cast<bool>(output);
    if (complete) {
        complete = size == 0 || output.write(data, size) == size;
        output.flush();
        complete = complete && output.size() == size;
        output.close();
    }
    if (complete) {
        File verify = fs.open(temporary, FILE_READ);
        complete = verify && !verify.isDirectory() && verify.size() == size;
        uint8_t buffer[512];
        for (size_t offset = 0; complete && offset < size;) {
            size_t count = size - offset;
            if (count > sizeof(buffer)) count = sizeof(buffer);
            complete = verify.read(buffer, count) == count && memcmp(buffer, data + offset, count) == 0;
            offset += count;
        }
        verify.close();
    }
    if (!complete) { fs.remove(temporary); return 507; }
    if (existed && !fs.rename(path, previous)) { fs.remove(temporary); return 507; }
    if (!fs.rename(temporary, path)) {
        if (existed && !fs.rename(previous, path)) recoveryPath = previous;
        fs.remove(temporary);
        return 507;
    }
    if (existed && !fs.remove(previous)) recoveryPath = previous;
    return 200;
}

static bool listFilesJson(FS &fs, const String &folder, String &output, int &status) {
    File root = fs.open(folder, FILE_READ);
    if (!root) { status = fs.exists(folder) ? 500 : 404; return false; }
    if (!root.isDirectory()) { root.close(); status = 400; return false; }
    JsonDocument document;
    JsonArray entries = document["files"].to<JsonArray>();
    for (;;) {
        bool isDirectory = false;
        String path = root.getNextFileName(&isDirectory);
        if (path.isEmpty()) break;
        uint64_t size = 0;
        if (!isDirectory) {
            File file = fs.open(path, FILE_READ);
            if (!file) { root.close(); status = 500; return false; }
            size = file.size();
            file.close();
        }
        JsonObject entry = entries.add<JsonObject>();
        entry["name"] = path.substring(path.lastIndexOf('/') + 1);
        entry["path"] = path;
        entry["type"] = isDirectory ? "dir" : "file";
        entry["size"] = size;
        if (document.overflowed()) { root.close(); status = 503; return false; }
    }
    root.close();
    const size_t bytes = measureJson(document);
    if (!output.reserve(bytes + 1) || serializeJson(document, output) != bytes) { status = 503; return false; }
    status = 200;
    return true;
}

static TaskHandle_t webRebootTaskHandle = nullptr;
static void webRebootTask(void *) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    vTaskDelay(pdMS_TO_TICKS(1750));
    ESP.restart();
    vTaskDelete(nullptr);
}

// Generate random token
String generateToken(int length = 24) {
    String token = "";
    const char charset[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    for (int i = 0; i < length; i++) { token += charset[random(0, sizeof(charset) - 1)]; }
    return token;
}

/**********************************************************************
**  Function: stopWebUi
**  Turn off the WebUI
**********************************************************************/
void stopWebUi() {
    tft.setLogging(false);
    isWebUIActive = false;
    if (server) {
        server->end();
        server->~AsyncWebServer();
        free(server);
        server = nullptr;
    }
    if (mdnsRunning) {
        MDNS.end();
        mdnsRunning = false;
    }
}

/**********************************************************************
**  Function: cleanlyStopWebUiForWiFiFeature
**  Cleanly stop WebUI and AP mode before starting a WiFi feature
**  This prevents WiFi mode conflicts when features need exclusive control
**********************************************************************/
void cleanlyStopWebUiForWiFiFeature() {
    // Only proceed if WebUI is active
    if (!isWebUIActive && !server) { return; }

    // Brief notification (non-blocking)
    Serial.println("Stopping WebUI for WiFi feature...");

    // Stop the WebUI
    if (server) {
        stopWebUi();
        // Give the web server time to fully shut down
        vTaskDelay(pdMS_TO_TICKS(100));
    }

    // Disconnect WiFi AP mode if it's the WebUI's AP
    // Check if we're in AP or APSTA mode (used by WebUI)
    wifi_mode_t currentMode = WiFi.getMode();
    if (currentMode == WIFI_MODE_AP || currentMode == WIFI_MODE_APSTA) {
        wifiDisconnect();
        // Give WiFi time to fully disconnect
        vTaskDelay(pdMS_TO_TICKS(250));
    }

    Serial.println("WebUI stopped, starting WiFi feature...");
}
/**********************************************************************
**  Function: loopOptionsWebUi
**  Display options to launch the WebUI
**********************************************************************/
void loopOptionsWebUi() {
    if (isWebUIActive) {
        bool opt = WiFi.getMode() - 1;
        options = {
            {"Stop WebUI", stopWebUi},
            {"WebUi screen", lambdaHelper(startWebUi, opt)}
        };
        addOptionToMainMenu();
        loopOptions(options);
        return;
    }
    options = {
        {"my Network", lambdaHelper(startWebUi, false)},
        {"AP mode",    lambdaHelper(startWebUi, true) },
    };

    loopOptions(options);
    // On fail installing will run the following line
}

/**********************************************************************
**  Function: humanReadableSize
** Make size of files human readable
** source: https://github.com/CelliesProjects/minimalUploadAuthESP32
**********************************************************************/
String humanReadableSize(uint64_t bytes) {
    if (bytes < 1024) return String(bytes) + " B";
    else if (bytes < (1024 * 1024)) return String(bytes / 1024.0) + " kB";
    else if (bytes < (1024 * 1024 * 1024)) return String(bytes / 1024.0 / 1024.0) + " MB";
    else return String(bytes / 1024.0 / 1024.0 / 1024.0) + " GB";
}

/**********************************************************************
**  Function: listFiles
**  list all of the files, if ishtml=true, return html rather than simple text
**********************************************************************/
String listFiles(FS &fs, const String &folder) {
    // log_i("Listfiles Start");
    String returnText = "pa:" + folder + ":0\n";
    // Serial.println("Listing files stored on SD");

    _webFS = fs;

    File root = fs.open(folder);
    uploadFolder = folder;

    while (true) {
        bool isDir;
        String fullPath = root.getNextFileName(&isDir);
        String nameOnly = fullPath.substring(fullPath.lastIndexOf("/") + 1);
        if (fullPath == "") { break; }
        // Serial.printf("Path: %s (isDir: %d)\n", fullPath.c_str(), isDir);

        if (esp_get_free_heap_size() > (String("Fo:" + nameOnly + ":0\n").length()) + 1024) {
            if (isDir) {
                // Serial.printf("Directory: %s\n", fullPath.c_str());
                returnText += "Fo:" + nameOnly + ":0\n";
            } else {
                // For files, we need to get the size, so we open the file briefly
                // Serial.printf("Opening file for size check: %s\n", fullPath.c_str());
                File file = fs.open(fullPath);
                // Serial.printf("File size: %llu bytes\n", file.size());
                if (file) {
                    returnText += "Fi:" + nameOnly + ":" + humanReadableSize(file.size()) + "\n";
                    file.close();
                }
            }
        } else break;
        delay(1);
    }
    root.close();
    // log_i("ListFiles End");
    return returnText;
}

/**********************************************************************
**  Function: checkUserWebAuth
** used by server->on functions to discern whether a user has the correct
** httpapitoken OR is authenticated by username and password
**********************************************************************/
bool checkUserWebAuth(AsyncWebServerRequest *request, bool onFailureReturnLoginPage = false) {
    if (request->hasHeader("Cookie")) {
        const AsyncWebHeader *cookie = request->getHeader("Cookie");
        String c = cookie->value();
        int idx = c.indexOf("BRUCESESSION=");
        if (idx != -1) {
            int start = idx + 13;
            int end = c.indexOf(';', start);
            if (end == -1) end = c.length();
            String token = c.substring(start, end);
            if (bruceConfig.isValidWebUISession(token)) { return true; }
        }
    }
    if (onFailureReturnLoginPage) {
        serveWebUIFile(request, "login.html", "text/html", true, login_html, login_html_size);
    } else {
        request->send(401, "text/plain", "Unauthorized");
    }
    return false;
}

/**********************************************************************
**  Function: createDirRecursive
** Create folders recursivelly
**********************************************************************/
void createDirRecursive(const String &path, FS fs) {
    String currentPath = "";
    int startIndex = 0;
    // Serial.print("Verifying folder: ");
    // Serial.println(path);

    while (startIndex < path.length()) {
        int endIndex = path.indexOf("/", startIndex);
        if (endIndex == -1) endIndex = path.length();

        currentPath += path.substring(startIndex, endIndex);
        if (currentPath.length() > 0) {
            if (!fs.exists(currentPath)) {
                fs.mkdir(currentPath);
                // Serial.print("Creating folder: ");
                // Serial.println(currentPath);
            }
        }

        if (endIndex < path.length()) { currentPath += "/"; }
        startIndex = endIndex + 1;
    }
}
/**********************************************************************
**  Function: handleUpload
** handles uploads to the filserver
**********************************************************************/
struct WebUploadState {
    FS fs;
    String destination, temporary, password, plaintext, previous;
    size_t received = 0;
    int status = 200;
    bool committed = false;
    WebUploadState(FS storage) : fs(storage) {}
    void restorePrevious() {
        if (!previous.isEmpty() && fs.exists(previous) && !fs.exists(destination) && fs.rename(previous,destination)) previous="";
    }
    ~WebUploadState() { if (!committed) restorePrevious(); if (!temporary.isEmpty()) fs.remove(temporary); }
};

void handleUpload(AsyncWebServerRequest *request, String filename, size_t index,
                  uint8_t *data, size_t len, bool final) {
    if (!checkUserWebAuth(request)) return;
    WebFileGuard storageGuard;
    if (!storageGuard) { request->send(503, "text/plain", "Storage is unavailable"); return; }
    if (index == 0 && !request->_tempObject) {
        // Freeze the destination per request. Browsing in another session must
        // not redirect an upload to another folder or storage device.
        String drive = request->arg("fs");
        FS storage = drive == "SD" ? (FS)SD : drive == "LittleFS" ? (FS)LittleFS : _webFS;
        auto *state = new (std::nothrow) WebUploadState(storage);
        if (!state) return; // The completion handler reports allocation failure.
        request->_tempObject = state;
        request->onDisconnect([request]() {
            WebFileGuard storageGuard;
            request->_tempFile.close();
            delete static_cast<WebUploadState *>(request->_tempObject);
            request->_tempObject = nullptr; // AsyncWebServer otherwise calls free().
        });
        String folder = request->hasArg("folder") ? request->arg("folder") : uploadFolder;
        if (!folder.startsWith("/")) folder = "/" + folder;
        while (folder.endsWith("/") && folder.length()>1) folder.remove(folder.length()-1);
        state->password = request->arg("password");
        if (!state->password.isEmpty()) filename += ".enc";
        state->destination = (folder == "/" ? String("") : folder) + "/" + filename;
        String checked = state->destination + "/";
        if (filename.isEmpty() || checked.indexOf("/../")>=0 || checked.indexOf('\\')>=0) {
            state->status=400; return;
        }
        String directory = state->destination.substring(0,state->destination.lastIndexOf('/'));
        if (!directory.isEmpty()) createDirRecursive(directory,state->fs);
        state->temporary = state->destination + ".upload-" + String(esp_random(),HEX);
        request->_tempFile = state->fs.open(state->temporary,FILE_WRITE);
        if (!request->_tempFile) { state->status=507; return; }
    }
    auto *state = static_cast<WebUploadState *>(request->_tempObject);
    if (!state || state->status != 200) return;
    if (index != state->received || state->committed) { state->status=400; return; }
    if (!state->password.isEmpty() && state->received + len > 120 * 1024) {
        state->status=413; return;
    }
    if (len && !state->password.isEmpty()) {
        if (!state->plaintext.concat((const char*)data,len)) { state->status=503; return; }
    } else if (len && request->_tempFile.write(data,len) != len) { state->status=507; return; }
    state->received += len;
    if (!final) return;
    request->_tempFile.flush();
    request->_tempFile.close();
    size_t expectedSize=state->received;
    if (!state->password.isEmpty()) {
        if (state->plaintext.length()!=state->received) { state->status=507; return; }
        String encrypted=encryptString(state->plaintext,state->password);
        state->plaintext=""; state->password="";
        if (encrypted.isEmpty()) { state->status=500; return; }
        expectedSize=encrypted.length();
        File output=state->fs.open(state->temporary,FILE_WRITE);
        if (!output || output.write((const uint8_t*)encrypted.c_str(),encrypted.length()) != encrypted.length()) {
            output.close(); state->status=507; return;
        }
        output.flush(); output.close();
    }
    File verify=state->fs.open(state->temporary,FILE_READ);
    bool complete=verify && verify.size()==expectedSize;
    verify.close();
    if (!complete) { state->status=507; return; }
    // Keep the previous file until the new one has been written completely.
    state->previous=state->temporary+".previous";
    bool existed=state->fs.exists(state->destination);
    if (existed && !state->fs.rename(state->destination,state->previous)) { state->status=507; return; }
    if (!state->fs.rename(state->temporary,state->destination)) {
        if (existed) state->restorePrevious();
        state->status=507; return;
    }
    if (existed && state->fs.remove(state->previous)) state->previous="";
    state->temporary="";
    state->committed=true;
}

void notFound(AsyncWebServerRequest *request) { request->send(404, "text/plain", "Nothing in here Sharky"); }

/**********************************************************************
**  Function: drawWebUiScreen
**  Draw information on screen of WebUI.
**********************************************************************/
void drawWebUiScreen(bool mode_ap) {
    drawMainBorderWithTitle("WebUI", true);

    String txt;
    if (!mode_ap) txt = WiFi.localIP().toString();
    else txt = WiFi.softAPIP().toString();

    const int padX = 10;
    int currentY = 45;
    const int rowHeight = 19;
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.setTextSize(FP);
    auto row = [&](const String &text) {
        drawUiString(text, padX, currentY, tftWidth - 2 * padX, 2);
        currentY += rowHeight;
    };
    if (mode_ap) row(arFormat("Net: %s", "BruceNet/brucenet"));
    if (mdnsRunning) row(arFormat("Url: %s", "http://bruce.local"));
    row(arFormat("IP: %s", txt.c_str()));
    row(arFormat("Usr: %s", bruceConfig.webUI.user.c_str()));
    row(arFormat("Pwd: %s", bruceConfig.webUI.pwd.c_str()));
    tft.setTextColor(TFT_RED, bruceConfig.bgColor);
    drawUiString("press Esc to stop", padX, tftHeight - AR_LINE_H - 5, tftWidth - 2 * padX, 1);

#if defined(HAS_TOUCH)
    TouchFooter();
#endif
}

/**********************************************************************
**  Function: color565ToWebHex
**  convert 565 color to web hex format for theme purposes
**********************************************************************/
String color565ToWebHex(uint16_t color565) {
    // Extract RGB components from 565
    uint8_t r = (color565 >> 11) & 0x1F;
    uint8_t g = (color565 >> 5) & 0x3F;
    uint8_t b = color565 & 0x1F;

    // Scale up to 8 bits
    r = (r << 3) | (r >> 2);
    g = (g << 2) | (g >> 4);
    b = (b << 3) | (b >> 2);

    char hex[8];
    snprintf(hex, sizeof(hex), "#%02X%02X%02X", r, g, b);
    return String(hex);
}

/**********************************************************************
**  Function: serveWebUIFile
**  serves files for WebUI and checks for custom WebUI files
**********************************************************************/
void serveWebUIFile(AsyncWebServerRequest *request, const String &filename, const char *contentType) {
    serveWebUIFile(request, filename, contentType, false, nullptr, 0);
}
void serveWebUIFile(
    AsyncWebServerRequest *request, const String &filename, const char *contentType, bool gzip,
    const uint8_t *originaFile, uint32_t originalFileSize
) {
    AsyncWebServerResponse *response = nullptr;
    FS *fs = NULL;
    // SD probing may block for seconds when no card is present. Mount once
    // before starting AsyncTCP; requests only inspect the mounted storage.
    if (sdcardMounted && SD.exists("/BruceWebUI/" + filename)) {
        fs = &SD;
    } else if (LittleFS.exists("/BruceWebUI/" + filename)) {
        fs = &LittleFS;
    }
    if (fs) {
        response = request->beginResponse(*fs, "/BruceWebUI/" + filename, contentType);
    } else {
        if (filename == "theme.css") {
            String css = ":root{--color:" + color565ToWebHex(bruceConfig.priColor) +
                         ";--sec-color:" + color565ToWebHex(bruceConfig.secColor) +
                         ";--background:" + color565ToWebHex(bruceConfig.bgColor) + ";}";
            AsyncWebServerResponse *themeResponse = request->beginResponse(200, "text/css", css);
            request->send(themeResponse);
            return;
        }
        response = request->beginResponse(200, String(contentType), originaFile, originalFileSize);
        if (gzip) {
            if (!response->addHeader("Content-Encoding", "gzip")) log_e("Failed to add gzip header");
        }
    }
    request->send(response);
}

/**********************************************************************
**  Function: startMdnsResponder
**  Try to start mDNS only if there is enough internal heap available
**********************************************************************/
static bool startMdnsResponder() {
    RAM_LOG("before MDNS");

    if (!MDNS.begin(host)) {
        RAM_LOG("MDNS failed");
        Serial.printf("Error setting up MDNS responder!\n");
        return false;
    }

    RAM_LOG("after MDNS");
    return true;
}

/**********************************************************************
**  Function: configureWebServer
**  configure web server
**********************************************************************/
void configureWebServer() {
    if (!webFileMutex) webFileMutex = xSemaphoreCreateMutex();
    mdnsRunning = startMdnsResponder();
    DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
    server->onNotFound(notFound);

    // Index
    server->on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (checkUserWebAuth(request, true)) {
            serveWebUIFile(request, "index.html", "text/html", true, index_html, index_html_size);
        }
    });

    // Login
    server->on("/login", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (request->hasParam("username", true) && request->hasParam("password", true)) {
            String username = request->getParam("username", true)->value();
            String password = request->getParam("password", true)->value();

            if (username == bruceConfig.webUI.user && password == bruceConfig.webUI.pwd) {
                String token = generateToken();
                AsyncWebServerResponse *response = request->beginResponse(302);
                response->addHeader("Location", "/");
                response->addHeader("Set-Cookie", "BRUCESESSION=" + token + "; Path=/; HttpOnly");
                request->send(response);
                bruceConfig.addWebUISession(token);
                return;
            }
        }
        AsyncWebServerResponse *response = request->beginResponse(302);
        response->addHeader("Location", "/?failed");
        request->send(response);
    });

    // Logout
    server->on("/logout", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (request->hasHeader("Cookie")) {
            const AsyncWebHeader *cookie = request->getHeader("Cookie");
            String c = cookie->value();
            int idx = c.indexOf("BRUCESESSION=");
            if (idx != -1) {
                int start = idx + 13;
                int end = c.indexOf(';', start);
                if (end == -1) end = c.length();
                String token = c.substring(start, end);
                bruceConfig.removeWebUISession(token);
            }
        }
        AsyncWebServerResponse *response = request->beginResponse(302);
        response->addHeader("Location", "/?loggedout");
        response->addHeader("Set-Cookie", "BRUCESESSION=0; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT");
        request->send(response);
    });

    // Static files
    server->on("/theme.css", HTTP_GET, [](AsyncWebServerRequest *request) {
        serveWebUIFile(request, "theme.css", "text/css");
    });
    server->on("/index.css", HTTP_GET, [](AsyncWebServerRequest *request) {
        serveWebUIFile(request, "index.css", "text/css", true, index_css, index_css_size);
    });
    server->on("/index.js", HTTP_GET, [](AsyncWebServerRequest *request) {
        serveWebUIFile(request, "index.js", "text/javascript", true, index_js, index_js_size);
    });

    // System Info
    server->on("/systeminfo", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (checkUserWebAuth(request)) {
            char response_body[300];
            uint64_t LittleFSTotalBytes = LittleFS.totalBytes();
            uint64_t LittleFSUsedBytes = LittleFS.usedBytes();
            uint64_t SDTotalBytes = SD.totalBytes();
            uint64_t SDUsedBytes = SD.usedBytes();
            snprintf(
                response_body,
                sizeof(response_body),
                "{\"%s\":\"%s\",\"SD\":{\"%s\":\"%s\",\"%s\":\"%s\",\"%s\":\"%s\"},"
                "\"LittleFS\":{\"%s\":\"%s\",\"%s\":\"%s\",\"%s\":\"%s\"}}",
                "BRUCE_VERSION",
                BRUCE_VERSION,
                "free",
                humanReadableSize(SDTotalBytes - SDUsedBytes).c_str(),
                "used",
                humanReadableSize(SDUsedBytes).c_str(),
                "total",
                humanReadableSize(SDTotalBytes).c_str(),
                "free",
                humanReadableSize(LittleFSTotalBytes - LittleFSUsedBytes).c_str(),
                "used",
                humanReadableSize(LittleFSUsedBytes).c_str(),
                "total",
                humanReadableSize(LittleFSTotalBytes).c_str()
            );
            request->send(200, "application/json", response_body);
        }
    });

    // Get Screen
    server->on("/getscreen", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (checkUserWebAuth(request)) {
            const size_t screenBinBufferSize = MAX_LOG_ENTRIES * MAX_LOG_SIZE;
            uint8_t *allocated = psramFound() ? static_cast<uint8_t *>(ps_malloc(screenBinBufferSize)) : nullptr;
            if (!allocated) allocated = static_cast<uint8_t *>(malloc(screenBinBufferSize));
            std::shared_ptr<uint8_t> screenBinBuffer(allocated, free);
            if (!screenBinBuffer) {
                request->send(503, "text/plain", "Insufficient memory for screen buffer");
                return;
            }

            size_t binSize = 0;
            tft.getBinLog(screenBinBuffer.get(), binSize);
            if (binSize > screenBinBufferSize) {
                request->send(500, "text/plain", "Screen buffer overflow");
                return;
            }
            // The response owns the snapshot until completion or disconnect.
            // No persistent buffer is retained after the request ends.
            auto *response = request->beginResponse("application/octet-stream", binSize,
                [screenBinBuffer, binSize](uint8_t *buffer, size_t maximum, size_t index) -> size_t {
                    if (index >= binSize) return 0;
                    const size_t count = std::min(maximum, binSize - index);
                    memcpy(buffer, screenBinBuffer.get() + index, count);
                    return count;
                });
            if (!response) { request->send(503, "text/plain", "Insufficient memory for screen response"); return; }
            request->send(response);
        }
    });

    // Rename file or folder
    server->on("/rename", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        if (!request->hasArg("fileName") || !request->hasArg("filePath")) {
            request->send(400, "text/plain", "Name and path are required"); return;
        }
        const String name = request->arg("fileName"), path = request->arg("filePath");
        if (name.isEmpty() || name.indexOf('/') >= 0 || !validWebPath(path) || !validWebPath("/" + name)) {
            request->send(400, "text/plain", "Invalid file name or path"); return;
        }
        FS *fs = webStorage(request);
        if (!fs) return;
        WebFileGuard storageGuard;
        if (!storageGuard) { request->send(503, "text/plain", "Storage is unavailable"); return; }
        String destination = path.substring(0, path.lastIndexOf('/') + 1) + name;
        if (!fs->exists(path)) { request->send(404, "text/plain", "File not found"); return; }
        if (destination == path) { request->send(200, "text/plain", "Name unchanged"); return; }
        if (fs->exists(destination)) { request->send(409, "text/plain", "Destination already exists"); return; }
        if (!fs->rename(path, destination)) { request->send(507, "text/plain", "Failed to rename file"); return; }
        request->send(200, "text/plain", "File renamed");
    });

    // Route to send a generic command (Tasmota compatible API)
    // https://tasmota.github.io/docs/Commands/#with-web-requests
    server->on("/cm", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) { return; }
        if (request->hasArg("cmnd")) {
            String cmnd = request->arg("cmnd");
            if (cmnd.startsWith("nav ")) {
                String navigation = cmnd.substring(4);
                navigation.trim();
                int separator = navigation.indexOf(' ');
                String direction = separator < 0 ? navigation : navigation.substring(0, separator);
                direction.toLowerCase();
                volatile bool *var = nullptr;
                if (direction == "sel" || direction == "select") var = &SelPress;
                else if (direction == "esc") var = &EscPress;
                else if (direction == "up") var = &UpPress;
                else if (direction == "down") var = &DownPress;
                else if (direction == "next") var = &NextPress;
                else if (direction == "prev") var = &PrevPress;
                else if (direction == "nextpage") var = &NextPagePress;
                else if (direction == "prevpage") var = &PrevPagePress;
                if (!var) { request->send(400, "text/plain", "Invalid navigation direction"); return; }
                int duration = separator < 0 ? 10 : navigation.substring(separator + 1).toInt();
                if (duration < 1 || duration > 2000) { request->send(400, "text/plain", "Invalid press duration"); return; }
                request->send(200, "text/plain", "command " + cmnd + " success");
                const unsigned long started = millis();
                while (millis() - started < static_cast<unsigned long>(duration)) {
                    inputLock();
                    AnyKeyPress = true;
                    SerialCmdPress = true;
                    *var = true;
                    inputUnlock();
                    if (!LongPress) vTaskDelay(pdMS_TO_TICKS(190));
                    else vTaskDelay(pdMS_TO_TICKS(50));
                }
            } else {
                if (parseSerialCommand(cmnd, false)) {
                    request->send(200, "text/plain", "command " + cmnd + " queued");
                } else {
                    request->send(400, "text/plain", "command failed, check the serial log for details");
                }
            }
        } else {
            request->send(400, "text/plain", "http request missing required arg: cmnd");
        }
    });

    // Reboot device
    server->on("/reboot", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        if (!webRebootTaskHandle && xTaskCreate(webRebootTask, "web-reboot", 2048, nullptr, 1,
                                               &webRebootTaskHandle) != pdPASS) {
            request->send(503, "text/plain", "Unable to schedule restart");
            return;
        }
        request->send(202, "text/plain", "Restart scheduled");
        xTaskNotifyGive(webRebootTaskHandle);
    });

    // List files
    server->on("/listfiles", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        String folder = request->hasArg("folder") ? request->arg("folder") : "/";
        if (!validWebPath(folder, true)) { request->send(400, "text/plain", "Invalid folder path"); return; }
        FS *fs = webStorage(request);
        if (!fs) return;
        WebFileGuard storageGuard;
        if (!storageGuard) { request->send(503, "text/plain", "Storage is unavailable"); return; }
        if (request->arg("format") == "json") {
            String response;
            int status;
            if (listFilesJson(*fs, folder, response, status)) request->send(200, "application/json; charset=utf-8", response);
            else request->send(status, "text/plain", "Unable to list folder");
        } else {
            File directory = fs->open(folder, FILE_READ);
            if (!directory || !directory.isDirectory()) { directory.close(); request->send(404, "text/plain", "Folder not found"); return; }
            directory.close();
            request->send(200, "text/plain", listFiles(*fs, folder));
        }
    });

    // Download, create folder and delete
    server->on("/file", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        if (!request->hasArg("name") || !request->hasArg("action")) {
            request->send(400, "text/plain", "Name and action are required"); return;
        }
        const String path = request->arg("name"), action = request->arg("action");
        if (!validWebPath(path)) { request->send(400, "text/plain", "Invalid file path"); return; }
        FS *fs = webStorage(request);
        if (!fs) return;
        WebFileGuard storageGuard;
        if (!storageGuard) { request->send(503, "text/plain", "Storage is unavailable"); return; }
        if (action == "createfile") {
            String recovery;
            int status = saveWebFile(*fs, path, nullptr, 0, true, recovery);
            request->send(status, "text/plain", status == 200 ? "File created" : status == 409 ? "File already exists" : "Failed to create file");
        } else if (action == "create") {
            if (fs->exists(path)) { request->send(409, "text/plain", "Folder already exists"); return; }
            const bool created = fs->mkdir(path);
            request->send(created ? 200 : 507, "text/plain", created ? "Folder created" : "Failed to create folder");
        } else if (!fs->exists(path)) {
            request->send(404, "text/plain", "File not found");
        } else if (action == "download") {
            request->send(*fs, path, "application/octet-stream", true);
        } else if (action == "image") {
            String extension = path.substring(path.lastIndexOf('.') + 1);
            if (extension == "jpg") extension = "jpeg";
            request->send(*fs, path, "image/" + extension);
        } else if (action == "delete") {
            const bool removed = deleteFromSd(*fs, path);
            request->send(removed ? 200 : 507, "text/plain", removed ? "File deleted" : "Failed to delete file");
        } else if (action == "edit") {
            File file = fs->open(path, FILE_READ);
            if (!file || file.isDirectory()) { file.close(); request->send(500, "text/plain", "Failed to read file"); return; }
            String content = file.readString();
            const bool complete = content.length() == file.size();
            file.close();
            request->send(complete ? 200 : 500, "text/plain", complete ? content : String("Failed to read complete file"));
        } else request->send(400, "text/plain", "Invalid action");
    });

    // Edit file
    server->on("/edit", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        if (!request->hasParam("name", true) || !request->hasParam("content", true) || !request->hasParam("fs", true)) {
            request->send(400, "text/plain", "Name, content and storage are required in the request body"); return;
        }
        const String path = request->getParam("name", true)->value();
        const String content = request->getParam("content", true)->value();
        if (!validWebPath(path)) { request->send(400, "text/plain", "Invalid file path"); return; }
        FS *fs = webStorage(request, request->getParam("fs", true)->value());
        if (!fs) return;
        WebFileGuard storageGuard;
        if (!storageGuard) { request->send(503, "text/plain", "Storage is unavailable"); return; }
        String recovery;
        const int status = saveWebFile(*fs, path, reinterpret_cast<const uint8_t *>(content.c_str()), content.length(), false, recovery);
        String response = status == 200 ? "File saved" : "Failed to save complete file";
        if (!recovery.isEmpty()) response += "\nPrevious file preserved at: " + recovery;
        request->send(status, "text/plain; charset=utf-8", response);
    });

    // File upload
    server->on(
        "/upload",
        HTTP_POST,
        [](AsyncWebServerRequest *request) {
            if (!checkUserWebAuth(request)) return;
            WebFileGuard storageGuard;
            auto *state = static_cast<WebUploadState *>(request->_tempObject);
            int status = state ? state->status : 503;
            if (status == 200 && !state->committed) status = 400;
            request->_tempFile.close();
            if (state && !state->committed) state->restorePrevious();
            String message=status == 200 ? "اكتمل رفع الملف" : "تعذر رفع الملف بالكامل";
            if (state && !state->previous.isEmpty() && state->fs.exists(state->previous))
                message += "\nنسخة الملف السابقة محفوظة في: " + state->previous;
            delete state;
            request->_tempObject = nullptr;
            request->send(status, "text/plain; charset=utf-8", message);
        },
        handleUpload
    );

    // Credential changes are body-only POST operations. GET is read-safe.
    server->on("/wifi", HTTP_GET, [](AsyncWebServerRequest *request) {
        if (checkUserWebAuth(request)) request->send(405, "text/plain", "Use POST to change credentials");
    });
    server->on("/wifi", HTTP_POST, [](AsyncWebServerRequest *request) {
        if (!checkUserWebAuth(request)) return;
        if (!request->hasParam("usr", true) || !request->hasParam("pwd", true)) {
            request->send(400, "text/plain", "Username and password are required in the request body"); return;
        }
        String user = request->getParam("usr", true)->value();
        const String password = request->getParam("pwd", true)->value();
        user.trim();
        bool valid = !user.isEmpty() && user.length() <= 64 && !password.isEmpty() && password.length() <= 128;
        for (size_t i = 0; valid && i < user.length(); ++i) valid = static_cast<uint8_t>(user[i]) >= 0x20 && user[i] != 0x7f;
        for (size_t i = 0; valid && i < password.length(); ++i) valid = static_cast<uint8_t>(password[i]) >= 0x20 && password[i] != 0x7f;
        if (!valid) { request->send(400, "text/plain", "Invalid username or password"); return; }
        const auto previous = bruceConfig.webUI;
        bruceConfig.webUI.user = user;
        bruceConfig.webUI.pwd = password;
        if (!bruceConfig.saveFile()) {
            bruceConfig.webUI = previous;
            request->send(507, "text/plain", "Failed to save credentials"); return;
        }
        request->send(200, "text/plain", "Credentials updated");
    });
    server->begin();
    Serial.println("Webserver started");
}

/**********************************************************************
**  Function: startWebUi
**  Start the WebUI
**********************************************************************/
void startWebUi(bool mode_ap) {
    bool keepWifiConnected = false;
    if (!WiFi.isConnected()) {
        if (mode_ap) wifiConnectMenu(WIFI_AP);
        else wifiConnectMenu(WIFI_STA);
    } else {
        keepWifiConnected = true;
    }

    // configure web server

    if (!server) {
        // Clear this vector to free stack memory
        options.clear();

        // Probe removable storage on the caller task, never in asset handlers.
        setupSdCard();

        Serial.println("Configuring Webserver ...");
        if (psramFound()) server = (AsyncWebServer *)ps_malloc(sizeof(AsyncWebServer));
        else server = (AsyncWebServer *)malloc(sizeof(AsyncWebServer));
        if (!server) {
            if (!keepWifiConnected) wifiDisconnect();
            displayError("Not enough memory", true);
            return;
        }

        new (server) AsyncWebServer(default_webserverporthttp);

        configureWebServer();

        isWebUIActive = true;
    }
    tft.setLogging();
    drawWebUiScreen(mode_ap);

    while (!check(EscPress)) {
        // nothing here, just to hold the screen until the server is on.
        vTaskDelay(pdMS_TO_TICKS(70));
    }

    bool closeServer = false;

    options.clear();
    options.emplace_back("Run in background", []() {});
    options.emplace_back("Exit", [&closeServer]() { closeServer = true; });

    loopOptions(options);

    if (closeServer) {
        stopWebUi();
        vTaskDelay(pdMS_TO_TICKS(100));
        if (!keepWifiConnected) { wifiDisconnect(); }
    }
}
