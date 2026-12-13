#if !defined(LITE_VERSION) && !defined(DISABLE_INTERPRETER)
#include "interpreter.h"
#include "core/display.h"
#include "core/utils.h"

static void js_log_func(void *opaque, const void *buf, size_t buf_len) { fwrite(buf, 1, buf_len, stdout); }

extern "C" {
#include "mqjs_stdlib.h"
}

#include "display_js.h"
#include "globals_js.h"
#include "i2c_js.h"
#include "ble_js.h"
#include "rfid_js.h"
#include "uart_js.h"

char *script = NULL;
size_t scriptSize = 0;
char *scriptDirpath = NULL;
char *scriptName = NULL;

static String scriptFilepath() {
    String path(scriptDirpath);
    if (!path.endsWith("/")) path += "/";
    return path + String(scriptName);
}

TaskHandle_t interpreterTaskHandler = NULL;
static portMUX_TYPE interpreterMutex = portMUX_INITIALIZER_UNLOCKED;
static bool interpreterOwned = false;

static bool claimInterpreter() {
    portENTER_CRITICAL(&interpreterMutex);
    bool available = !interpreterOwned;
    if (available) interpreterOwned = true;
    portEXIT_CRITICAL(&interpreterMutex);
    return available;
}

static void releaseInterpreter() {
    free(script);
    free(scriptDirpath);
    free(scriptName);
    script = scriptDirpath = scriptName = NULL;
    scriptSize = 0;
    portENTER_CRITICAL(&interpreterMutex);
    interpreter_state = -1;
    interpreterTaskHandler = NULL;
    interpreterOwned = false;
    portEXIT_CRITICAL(&interpreterMutex);
}

static int js_interrupt_handler(JSContext *ctx, void *opaque) {
    (void)ctx;
    (void)opaque;
    return interpreter_state < 0 || (interpreter_state == 2 && check(EscPress));
}

static void stopInterpreterTask() {
    releaseInterpreter();
    vTaskDelete(NULL);
}

static void releaseInterpreterResources(JSContext *ctx) {
    js_timers_deinit(ctx);
    JS_FreeContext(ctx);
    // Finalizers must run while their external resources are still valid.
    // These hooks release only resources acquired by this interpreter.
    ble_js_release();
    rfid_js_release();
    uart_js_release();
    i2c_js_release(); // frees i2c_bus pins or restores the borrowed sys_i2c clock
}

void interpreterHandler(void *pvParameters) {
    printMemoryUsage("init interpreter");
    if (script == NULL) {
        stopInterpreterTask();
        return;
    }

    while (interpreter_state != 2) {
        if (interpreter_state < 0) {
            stopInterpreterTask();
            return;
        }
        vTaskDelay(pdMS_TO_TICKS(50));
    }

    tft.fillScreen(TFT_BLACK);
#if defined(HAS_TOUCH)
    // Script drawing uses tftHeight, which excludes the reserved touch footer.
    // Restore its navigation labels after clearing the physical display.
    TouchFooter(TFT_WHITE);
#endif
    tft.setTextSize(FM);
    tft.setTextColor(TFT_WHITE);
    bool psramAvailable = psramFound();

    size_t max_alloc = psramAvailable ? ESP.getMaxAllocPsram() : ESP.getMaxAllocHeap();
    size_t mem_size;
    if (max_alloc < 150000) {
        mem_size = (max_alloc / 2 < 65536) ? (max_alloc > 8192 ? max_alloc - 8192 : 0) : 65536;
    } else if (psramAvailable && max_alloc > 1000000) {
        // PSRAM available with plenty of space: allocate up to 512KB for large scripts
        mem_size = (max_alloc > 4000000) ? 512000 : 256000;
    } else {
        mem_size = 100000;
    }
    log_d(
        "JS engine memory: %zu bytes (max_alloc: %zu, psram: %s)",
        mem_size,
        max_alloc,
        psramAvailable ? "yes" : "no"
    );
    if (mem_size < 2000) {
        print_errorMessage(arTr("Failed to allocate memory for JS engine, try restarting the device").c_str());
        stopInterpreterTask();
        return;
    }

    uint8_t *mem_buf = psramAvailable ? (uint8_t *)ps_malloc(mem_size) : (uint8_t *)malloc(mem_size);
    if (mem_buf == NULL) {
        print_errorMessage(arTr("Failed to allocate memory for JS engine, try restarting the device").c_str());
        stopInterpreterTask();
        return;
    }

    JSContext *ctx = JS_NewContext(mem_buf, mem_size, &js_stdlib);
    if (ctx == NULL) {
        free(mem_buf);
        print_errorMessage(arTr("Failed to create JS context").c_str());
        stopInterpreterTask();
        return;
    }
    JS_SetLogFunc(ctx, js_log_func);
    JS_SetInterruptHandler(ctx, js_interrupt_handler);

    log_d("Script length: %zu\n", scriptSize);

    // JS_LoadBytecode requires no atoms to have been defined in RAM yet, so bytecode
    // must be loaded before any global variables/functions are registered below.
    bool isBytecode = JS_IsBytecode((const uint8_t *)script, scriptSize);
    JSValue val = JS_UNDEFINED;
    if (isBytecode) {
        if (JS_RelocateBytecode(ctx, (uint8_t *)script, scriptSize) != 0) {
            print_errorMessage(arTr("Invalid or incompatible bytecode file").c_str());
        } else {
            val = JS_LoadBytecode(ctx, (const uint8_t *)script);
        }
    }

    js_timers_init(ctx);

    // Set global variables
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(
        ctx, global, "__filepath", JS_NewString(ctx, scriptFilepath().c_str())
    );
    JS_SetPropertyStr(ctx, global, "__dirpath", JS_NewString(ctx, scriptDirpath));
    JS_SetPropertyStr(ctx, global, "BRUCE_VERSION", JS_NewString(ctx, BRUCE_VERSION));
    JS_SetPropertyStr(ctx, global, "BRUCE_PRICOLOR", JS_NewInt32(ctx, bruceConfig.priColor));
    JS_SetPropertyStr(ctx, global, "BRUCE_SECCOLOR", JS_NewInt32(ctx, bruceConfig.secColor));
    JS_SetPropertyStr(ctx, global, "BRUCE_BGCOLOR", JS_NewInt32(ctx, bruceConfig.bgColor));

    JS_SetPropertyStr(ctx, global, "HIGH", JS_NewInt32(ctx, HIGH));
    JS_SetPropertyStr(ctx, global, "LOW", JS_NewInt32(ctx, LOW));
    JS_SetPropertyStr(ctx, global, "INPUT", JS_NewInt32(ctx, INPUT));
    JS_SetPropertyStr(ctx, global, "OUTPUT", JS_NewInt32(ctx, OUTPUT));
    JS_SetPropertyStr(ctx, global, "PULLUP", JS_NewInt32(ctx, PULLUP));
    JS_SetPropertyStr(ctx, global, "INPUT_PULLUP", JS_NewInt32(ctx, INPUT_PULLUP));
    JS_SetPropertyStr(ctx, global, "PULLDOWN", JS_NewInt32(ctx, PULLDOWN));
    JS_SetPropertyStr(ctx, global, "INPUT_PULLDOWN", JS_NewInt32(ctx, INPUT_PULLDOWN));

    printMemoryUsage("context created");

    if (isBytecode) {
        if (!JS_IsException(val)) { val = JS_Run(ctx, val); }
    } else {
        val = JS_Eval(ctx, (const char *)script, scriptSize, scriptName, 0);
    }

    run_timers(ctx);

    LongPress = false;
    if (JS_IsException(val)) { js_fatal_error_handler(ctx); }

    // Clean up.
    releaseInterpreterResources(ctx);
    free(mem_buf);

    printMemoryUsage("deinit interpreter");

    stopInterpreterTask();
    return;
}

bool startInterpreterTask() {
    if (interpreterTaskHandler != NULL) {
        log_w("Interpreter task already running");
        return false;
    }

    BaseType_t created = xTaskCreateUniversal(
        interpreterHandler,          // Task function
        "interpreterHandler",        // Task Name
        INTERPRETER_TASK_STACK_SIZE, // Stack size
        NULL,                        // Task parameters
        2,                           // Task priority (0 to 3), loopTask has priority 2.
        &interpreterTaskHandler,     // Task handle
        ARDUINO_RUNNING_CORE         // run on core the same core as loop task
    );
    if (created != pdPASS) {
        releaseInterpreter();
        return false;
    }
    return true;
}

void run_bjs_script() {
    String filename;
    FS *fs = nullptr;
    setupSdCard();
    if (sdcardMounted) {
        options = {
            {"SD Card",  [&]() { fs = &SD; }      },
            {"LittleFS", [&]() { fs = &LittleFS; }},
        };
        loopOptions(options);
    } else fs = &LittleFS;
    if (fs == nullptr) return;
    filename = loopSD(*fs, true, "BJS|JS|BIN");
    vTaskDelay(pdMS_TO_TICKS(200));
    if (filename == "") { return; }
    run_bjs_script_headless(*fs, filename);
}

bool run_bjs_script_headless(char *code) {
    // This overload takes ownership of the allocated buffer, even if already busy.
    if (code == NULL) return false;
    if (!claimInterpreter()) {
        free(code);
        return false;
    }
    script = code;
    scriptSize = strlen(code);
    scriptDirpath = strdup("/scripts");
    scriptName = strdup("index.js");
    if (!scriptDirpath || !scriptName) {
        releaseInterpreter();
        return false;
    }

    returnToMenu = true;
    interpreter_state = 1;
    return startInterpreterTask();
}

bool run_bjs_script_headless(FS &fs, const String &filename) {
    if (!claimInterpreter()) return false;
    script = readBigFile(&fs, filename, true, &scriptSize);
    if (script == NULL) {
        releaseInterpreter();
        return false;
    }

    int slash = filename.lastIndexOf('/');
    if (slash < 0) {
        scriptDirpath = strdup("/");
        scriptName = strdup(filename.c_str());
    } else {
        scriptName = strdup(filename.c_str() + slash + 1);
        scriptDirpath = strndup(filename.c_str(), slash == 0 ? 1 : slash);
    }
    if (!scriptDirpath || !scriptName) {
        releaseInterpreter();
        return false;
    }
    returnToMenu = true;
    interpreter_state = 1;
    return startInterpreterTask();
}

namespace {
const char *const scriptRoots[] = {"/scripts", "/BruceScripts", "/BruceJS"};

bool scriptDirectoryExists(FS &fs, const String &path) {
    File directory = fs.open(path, FILE_READ);
    const bool valid = directory && directory.isDirectory();
    directory.close();
    return valid;
}

bool chooseScript(FS &fs, const String &path, bool saveStartupScript) {
    if (!saveStartupScript) return run_bjs_script_headless(fs, path);
    const String previousApp = bruceConfig.startupApp;
    const String previousFile = bruceConfig.startupAppJSInterpreterFile;
    const int previousStorage = bruceConfig.startupAppJSInterpreterStorage;
    bruceConfig.startupApp = "JS Interpreter";
    bruceConfig.startupAppJSInterpreterFile = path;
    bruceConfig.startupAppJSInterpreterStorage = (&fs == &SD) ? 2 : 1;
    if (!bruceConfig.saveFile()) {
        bruceConfig.startupApp = previousApp;
        bruceConfig.startupAppJSInterpreterFile = previousFile;
        bruceConfig.startupAppJSInterpreterStorage = previousStorage;
        displayError("Failed to save startup script", true);
        return false;
    }
    returnToMenu = true;
    return true;
}

void browseScripts(FS &fs, const String &rootPath, bool saveStartupScript, int rememberedIndex) {
    struct Frame { String path; int index; };
    std::vector<Frame> frames = {{rootPath, rememberedIndex}};
    while (!frames.empty() && !returnToMenu) {
        if (&fs == &SD && !sdcardMounted) return;
        const String folder = frames.back().path;
        File root = fs.open(folder, FILE_READ);
        if (!root || !root.isDirectory()) {
            displayError("Directory not found", true);
            return;
        }
        String nextFolder;
        bool finished = false;
        bool back = false;
        std::vector<Option> entries;
        for (;;) {
            bool isDirectory = false;
            String fullPath = root.getNextFileName(&isDirectory);
            if (fullPath.isEmpty()) break;
            String name = fullPath.substring(fullPath.lastIndexOf('/') + 1);
            if (name.startsWith(".")) continue;
            if (isDirectory) {
                entries.push_back({"[ " + name + " ]", [&, fullPath]() { nextFolder = fullPath; }});
            } else {
                int dot = name.lastIndexOf('.');
                String extension = dot >= 0 ? name.substring(dot + 1) : "";
                extension.toUpperCase();
                if (extension != "JS" && extension != "BJS" && extension != "BIN") continue;
                entries.push_back({name.substring(0, dot), [&, fullPath]() {
                                       finished = chooseScript(fs, fullPath, saveStartupScript);
                                   }});
            }
        }
        root.close();
        std::sort(entries.begin(), entries.end(), [](const Option &a, const Option &b) {
            const bool aFolder = a.label.startsWith("[ "), bFolder = b.label.startsWith("[ ");
            if (aFolder != bFolder) return aFolder;
            return strcasecmp(a.label.c_str(), b.label.c_str()) < 0;
        });
        entries.push_back({"< Back", [&]() { back = true; }});
        const String title = String(&fs == &SD ? "SD " : "LittleFS ") + folder;
        const int chosen = loopOptions(entries, MENU_TYPE_SUBMENU, title.c_str(), frames.back().index);
        if (finished || returnToMenu) return;
        if (chosen < 0 || back) {
            frames.pop_back();
        } else {
            frames.back().index = chosen;
            if (!nextFolder.isEmpty()) frames.push_back({nextFolder, 0});
        }
    }
}
}

String getScriptsFolder(FS *&fs) {
    fs = nullptr;
    // Compatibility helper; interactive menus enumerate every root below.
    for (const char *root : scriptRoots) {
        if (sdcardMounted && scriptDirectoryExists(SD, root)) {
            fs = &SD;
            return root;
        }
        if (scriptDirectoryExists(LittleFS, root)) {
            fs = &LittleFS;
            return root;
        }
    }
    return "";
}

std::vector<Option>
getScriptsOptionsList(const String &currentPath, bool saveStartupScript, int rememberedIndex) {
    std::vector<Option> result;
#if !defined(LITE_VERSION) && !defined(DISABLE_INTERPRETER)
    auto addRoot = [&](FS *fs, const String &folder) {
        if (!scriptDirectoryExists(*fs, folder)) return;
        const String label = String("[ ") + (fs == &SD ? "SD " : "LittleFS ") + folder + " ]";
        result.push_back({label, [=]() { browseScripts(*fs, folder, saveStartupScript, rememberedIndex); }});
    };
    if (!currentPath.isEmpty()) {
        // Legacy callers also get explicit source choices when both stores contain the same path.
        addRoot(&LittleFS, currentPath);
        if (sdcardMounted) addRoot(&SD, currentPath);
    } else {
        for (const char *root : scriptRoots) {
            addRoot(&LittleFS, root);
            if (sdcardMounted) addRoot(&SD, root);
        }
    }
#endif
    return result;
}

#endif
