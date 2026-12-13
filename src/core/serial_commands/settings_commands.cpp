#include "settings_commands.h"
#include <globals.h>
#include <driver/gpio.h>
#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace {
bool secretSetting(const String &name) {
    return name == "webUI" || name == "webUISessions" || name == "wifi" || name == "wifiAp" ||
           name == "wigleBasicToken" || name == "wdgwarsApiKey" || name == "qrCodes";
}
bool integerValue(const String &text, long &value, long minimum, long maximum, int base = 10) {
    if (!text.length()) return false;
    char *end = nullptr;
    errno = 0;
    value = strtol(text.c_str(), &end, base);
    return errno == 0 && end && *end == '\0' && value >= minimum && value <= maximum;
}
bool floatValue(const String &text, float &value, float minimum, float maximum) {
    char *end = nullptr;
    errno = 0;
    value = strtof(text.c_str(), &end);
    return text.length() && errno == 0 && end && *end == '\0' && std::isfinite(value) &&
           value >= minimum && value <= maximum;
}
uint32_t invalidValue() {
    serialDevice->println("Invalid or unsupported setting value; nothing saved");
    return false;
}
uint32_t saved(bool success) {
    serialDevice->println(success ? "Setting saved" : "Could not persist setting; previous file retained");
    return success;
}
}

uint32_t settingsCallback(cmd *c) {
    Command cmd(c);
    String name = cmd.getArgument("setting_name").getValue();
    String value = cmd.getArgument("setting_value").getValue();
    name.trim();
    value.trim();

    JsonDocument document = bruceConfig.toJson();
    JsonObject settings = document.as<JsonObject>();
    JsonDocument pins;
    bruceConfigPins.toJson(pins.to<JsonObject>());
    for (JsonPair profile : pins.as<JsonObject>()) {
        if (!profile.value().is<JsonObject>()) continue;
        for (JsonPair field : profile.value().as<JsonObject>()) settings[field.key()] = field.value();
    }

    // Read requests are resolved before any setter; omitted values never become pin zero.
    if (!value.length()) {
        if (name.length() && settings[name].isNull()) {
            serialDevice->println("Invalid field name: " + name);
            return false;
        }
        String output;
        if (!name.length()) {
            for (const char *secret : {"webUI", "webUISessions", "wifi", "wifiAp", "wigleBasicToken",
                                       "wdgwarsApiKey", "qrCodes"}) settings[secret] = "[redacted]";
            serializeJsonPretty(document, output);
        } else {
            output = name + " = ";
            if (secretSetting(name)) output += "[redacted]";
            else {
                // ArduinoJson 7 clears String destinations before serializing.
                // Keep the CLI field prefix outside that destination.
                String encoded;
                serializeJson(settings[name], encoded);
                output += encoded;
            }
        }
        serialDevice->println(output);
        return true;
    }
    if (settings[name].isNull()) {
        serialDevice->println("Invalid field name: " + name);
        return false;
    }

    long number = 0;
    float decimal = 0;
    bool pinField = true;
    if (name == "bleName") {
        if (value.length() > 29) return invalidValue();
        bruceConfigPins.setBleName(value);
    } else if (name == "irTx" || name == "irRx" || name == "rfTx" || name == "rfRx") {
        if (!integerValue(value, number, -1, GPIO_NUM_MAX - 1) ||
            (number != -1 && !GPIO_IS_VALID_GPIO(number))) return invalidValue();
        if (name == "irTx") bruceConfigPins.setIrTxPin(number);
        else if (name == "irRx") bruceConfigPins.setIrRxPin(number);
        else if (name == "rfTx") bruceConfigPins.setRfTxPin(number);
        else bruceConfigPins.setRfRxPin(number);
    } else if (name == "irTxRepeats") {
        if (!integerValue(value, number, 0, 255)) return invalidValue();
        bruceConfigPins.setIrTxRepeats(number);
    } else if (name == "rot") {
        if (!integerValue(value, number, 0, 3)) return invalidValue();
        bruceConfigPins.setRotation(number);
    } else if (name == "rfModule") {
        if (!integerValue(value, number, M5_RF_MODULE, CC1101_SPI_MODULE)) return invalidValue();
        bruceConfigPins.setRfModule(static_cast<RFModules>(number));
    } else if (name == "rfidModule") {
        if (!integerValue(value, number, M5_RFID2_MODULE, ST25R3916_I2C_MODULE)) return invalidValue();
#if defined(LITE_VERSION)
        if (number == ST25R3916_SPI_MODULE || number == ST25R3916_I2C_MODULE) return invalidValue();
#endif
        bruceConfigPins.setRfidModule(static_cast<RFIDModules>(number));
    } else if (name == "rfFreq") {
        if (!floatValue(value, decimal, 1, 1000)) return invalidValue();
        bruceConfigPins.setRfFreq(decimal);
    } else if (name == "rfFxdFreq") {
        if (!integerValue(value, number, 0, 1)) return invalidValue();
        bruceConfigPins.setRfFxdFreq(number);
    } else if (name == "rfScanRange") {
        if (!integerValue(value, number, 0, 3)) return invalidValue();
        bruceConfigPins.setRfScanRange(number);
    } else pinField = false;
    if (pinField) return saved(bruceConfigPins.lastSaveSucceeded());

    struct IntegerSetting { const char *name; int *field; long minimum; long maximum; };
    const IntegerSetting integers[] = {
        {"dimmerSet", &bruceConfig.dimmerSet, 0, 60}, {"bright", &bruceConfig.bright, 0, 100},
        {"soundEnabled", &bruceConfig.soundEnabled, 0, 1}, {"arabicUI", &bruceConfig.arabicUI, 0, 1},
        {"soundVolume", &bruceConfig.soundVolume, 0, 100}, {"wifiAtStartup", &bruceConfig.wifiAtStartup, 0, 1},
        {"instantBoot", &bruceConfig.instantBoot, 0, 1}, {"devMode", &bruceConfig.devMode, 0, 1},
        {"mainMenuStyle", &bruceConfig.mainMenuStyle, MAIN_MENU_CAROUSEL, MAIN_MENU_GRID},
        {"colorInverted", &bruceConfig.colorInverted, 0, 1},
#ifdef HAS_RGB_LED
        {"ledBright", &bruceConfig.ledBright, 0, 100}, {"ledBlinkEnabled", &bruceConfig.ledBlinkEnabled, 0, 1},
#endif
    };
    for (const auto &setting : integers) {
        if (name != setting.name) continue;
        if (!integerValue(value, number, setting.minimum, setting.maximum)) return invalidValue();
        *setting.field = number;
        return saved(bruceConfig.saveFile());
    }
    if (name == "tmz") {
        if (!floatValue(value, decimal, -12, 14)) return invalidValue();
        bruceConfig.setTmz(decimal);
    } else if (name == "dst" || name == "clock24hr" || name == "automaticTimeUpdateViaNTP" ||
               name == "TerminalLog") {
        if (!integerValue(value, number, 0, 1)) return invalidValue();
        if (name == "dst") bruceConfig.setDST(number);
        else if (name == "clock24hr") bruceConfig.setClock24Hr(number);
        else if (name == "automaticTimeUpdateViaNTP") bruceConfig.setAutomaticTimeUpdateViaNTP(number);
        else bruceConfig.setTerminalLog(number);
    } else if (name == "priColor" || name == "secColor" || name == "bgColor") {
        int base = value.startsWith("0x") || value.startsWith("0X") ? 16 : 10;
        for (size_t i = 0; i < value.length(); ++i)
            if ((value[i] >= 'a' && value[i] <= 'f') || (value[i] >= 'A' && value[i] <= 'F')) base = 16;
        if (!integerValue(value, number, 0, 65535, base)) return invalidValue();
        uint16_t color = number;
        if (name == "priColor") bruceConfig.setUiColor(color);
        else if (name == "secColor") bruceConfig.setUiColor(bruceConfig.priColor, &color);
        else bruceConfig.setUiColor(bruceConfig.priColor, nullptr, &color);
    } else if (name == "keyboardLang") {
        if (value != "QWERTY" && value != "AZERTY" && value != "QWERTZ" && value != "ARABIC")
            return invalidValue();
        bruceConfig.keyboardLang = value;
        bruceConfig.saveFile();
    } else if (name == "themeFile" || name == "themeOnSd") {
        int storage = bruceConfig.theme.fs ? bruceConfig.theme.fs : 1;
        String path = bruceConfig.themePath;
        if (name == "themeOnSd") {
            if (!integerValue(value, number, 0, 2)) return invalidValue();
            storage = number;
        } else path = value;
        if (storage == 0) {
            bruceConfig.removeTheme();
            bruceConfig.themePath = "";
            bruceConfig.theme.fs = 0;
        } else {
            FS *fs = storage == 1 ? static_cast<FS *>(&LittleFS) :
                     sdcardMounted ? static_cast<FS *>(&SD) : nullptr;
            if (!fs || !path.startsWith("/") || !bruceConfig.openThemeFile(fs, path, true))
                return invalidValue();
            bruceConfig.themePath = path;
            bruceConfig.theme.fs = storage;
        }
        bruceConfig.saveFile();
    } else if (name == "webUI" || name == "wifiAp" || name == "wifi") {
        int comma = value.indexOf(',');
        if (comma <= 0) return invalidValue();
        const String first = value.substring(0, comma), second = value.substring(comma + 1);
        if (name == "webUI") {
            if (!second.length()) return invalidValue();
            bruceConfig.setWebUICreds(first, second);
        } else if (name == "wifiAp") bruceConfig.setWifiApCreds(first, second);
        else bruceConfig.addWifiCredential(first, second);
    } else if (name == "wigleBasicToken") bruceConfig.setWigleBasicToken(value);
    else if (name == "wdgwarsApiKey") bruceConfig.setWdgwarsApiKey(value);
    else if (name == "disabledMenus") bruceConfig.addDisabledMenu(value);
    else {
        serialDevice->println("Setting is read-only or not supported by this command: " + name);
        return false;
    }
    return saved(bruceConfig.lastSaveSucceeded());
}

uint32_t factoryResetCallback(cmd *c) {
    bruceConfigPins.factoryReset();
    bruceConfig.factoryReset();
    return true;
}

void createSettingsCommands(SimpleCLI *cli) {
    cli->addCommand("factory_reset", factoryResetCallback);
    Command cmd = cli->addCommand("set/tings", settingsCallback);
    cmd.addPosArg("setting_name", "");
    cmd.addPosArg("setting_value", "");
}
