/**
 * @file gps_tracker.cpp
 * @author Rennan Cockles (https://github.com/rennancockles)
 * @brief GPS tracker
 * @version 0.1
 * @date 2024-11-20
 */

#include "gps_tracker.h"
#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/sd_functions.h"
#include "current_year.h"

#define MAX_WAIT 5000

GPSTracker::GPSTracker() { setup(); }

GPSTracker::~GPSTracker() {
    add_final_file_data();
    if (gpsConnected) end();
    ioExpander.turnPinOnOff(IO_EXP_GPS, LOW);
#ifdef USE_BOOST
    hal_pmic_disable_otg();
#endif
}

void GPSTracker::setup() {
    ioExpander.turnPinOnOff(IO_EXP_GPS, HIGH);
#ifdef USE_BOOST /// ENABLE 5V OUTPUT
    hal_pmic_enable_otg();
#endif
    display_banner();
    padprintln("Initializing...");

    if (!begin_gps()) return;

    return loop();
}

bool GPSTracker::begin_gps() {
    releasePins();
    pinMode(bruceConfigPins.gps_bus.rx, INPUT);
    GPSserial.begin(
        bruceConfigPins.gpsBaudrate, SERIAL_8N1, bruceConfigPins.gps_bus.rx, bruceConfigPins.gps_bus.tx
    );

    int count = 0;
    padprintln("Waiting for GPS data");
    while (GPSserial.available() <= 0) {
        if (check(EscPress)) {
            end();
            return false;
        }
        displayTextLine("Waiting GPS: " + String(count) + "s");
        count++;
        vTaskDelay(1000 / portTICK_PERIOD_MS);
    }

    gpsConnected = true;
    return true;
}

void GPSTracker::end() {
    GPSserial.end();
    restorePins();

    returnToMenu = true;
    gpsConnected = false;
}

void GPSTracker::loop() {
    int count = 0;
    returnToMenu = false;
    while (1) {
        display_banner();

        if (check(EscPress) || returnToMenu) return end();

        if (GPSserial.available() > 0) {
            count = 0;
            while (GPSserial.available() > 0) gps.encode(GPSserial.read());

            if (gps.location.isUpdated()) {
                padprintln("GPS location updated");
                set_position();
                add_coord();
            } else {
                padprintln("GPS location not updated");
                dump_gps_data();

                if (filename == "" && gps.date.year() >= CURRENT_YEAR && gps.date.year() < CURRENT_YEAR + 5)
                    create_filename();
            }
        } else {
            if (count > 5) {
                displayError("GPS not Found!");
                return end();
            }
            padprintln("No GPS data available");
            count++;
        }

        int tmp = millis();
        while (millis() - tmp < MAX_WAIT && !gps.location.isUpdated()) {
            if (check(EscPress) || returnToMenu) return end();
            vTaskDelay(pdMS_TO_TICKS(1));
        }
        vTaskDelay(pdMS_TO_TICKS(1));
    }
}

void GPSTracker::set_position() {
    double lat = gps.location.lat();
    double lng = gps.location.lng();

    if (initial_position_set) distance += gps.distanceBetween(cur_lat, cur_lng, lat, lng);
    else initial_position_set = true;

    cur_lat = lat;
    cur_lng = lng;
}

void GPSTracker::display_banner() {
    drawMainBorderWithTitle("GPS Tracker");
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    if (gpsCoordCount > 0) {
        drawUiString(arFormat("File: %s", filename.substring(0, filename.length() - 4).c_str()),
                     BORDER_PAD_X, 36, tftWidth - 2 * BORDER_PAD_X, 2);
        drawUiString(arFormat("Points: %d | Distance: %.2f km", gpsCoordCount, distance / 1000),
                     BORDER_PAD_X, 56, tftWidth - 2 * BORDER_PAD_X, 2);
    }
    tft.setCursor(BORDER_PAD_X, 76);
}

void GPSTracker::dump_gps_data() {
    if (!date_time_updated && (!gps.date.isUpdated() || !gps.time.isUpdated())) {
        drawUiString("Waiting for valid GPS data", BORDER_PAD_X, 98, tftWidth - 2 * BORDER_PAD_X, 2);
        return;
    }
    date_time_updated = true;
    drawUiString(arFormat("Date: %02d-%02d-%02d", gps.date.year(), gps.date.month(), gps.date.day()),
                 BORDER_PAD_X, 98, tftWidth - 2 * BORDER_PAD_X, 2);
    drawUiString(arFormat("Time: %02d:%02d:%02d", gps.time.hour(), gps.time.minute(), gps.time.second()),
                 BORDER_PAD_X, 118, tftWidth - 2 * BORDER_PAD_X, 2);
    drawUiString(arFormat("Sat: %lu | HDOP: %.2f", (unsigned long)gps.satellites.value(), gps.hdop.hdop()),
                 BORDER_PAD_X, 138, tftWidth - 2 * BORDER_PAD_X, 2);
}

void GPSTracker::create_filename() {
    char timestamp[20];
    sprintf(
        timestamp,
        "%02d%02d%02d_%02d%02d%02d",
        gps.date.year() % 100,
        gps.date.month() % 100,
        gps.date.day() % 100,
        gps.time.hour() % 100,
        gps.time.minute() % 100,
        gps.time.second() % 100
    );
    filename = String(timestamp) + "_gps_tracker.gpx";
}

bool GPSTracker::add_initial_file_data(File file) {
    static const char header[] =
        "<?xml version=\"1.0\" encoding=\"ISO-8859-1\" standalone=\"yes\"?>\r\n"
        "<?xml-stylesheet type=\"text/xsl\" href=\"details.xsl\"?>\r\n"
        "<gpx\r\n"
        "  version=\"1.1\"\r\n"
        "  creator=\"Bruce Firmware\"\r\n"
        "  xmlns=\"http://www.topografix.com/GPX/1/1\"\r\n"
        "  xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"\r\n"
        "  xsi:schemaLocation=\"http://www.topografix.com/GPX/1/1 http://www.topografix.com/GPX/1/1/gpx.xsd\"\r\n"
        ">\r\n"
        "  <metadata>\r\n"
        "    <name>Bruce GPS Tracker</name>\r\n"
        "    <desc>GPS Tracker using Bruce Firmware</desc>\r\n"
        "    <link href=\"https://bruce.computer\">\r\n"
        "      <text>Bruce Website</text>\r\n"
        "    </link>\r\n"
        "  </metadata>\r\n"
        "  <trk>\r\n"
        "    <name>Bruce Route</name>\r\n"
        "    <desc>GPS route captured by Bruce firmware</desc>\r\n"
        "    <trkseg>\r\n";
    return file.write(reinterpret_cast<const uint8_t *>(header), sizeof(header) - 1) == sizeof(header) - 1;
}

void GPSTracker::add_final_file_data() {
    // A failed write may have left a partial record; retain it for recovery, not as a complete GPX.
    if (storageWriteFailed) return;
    FS *fs;
    if (!getFsStorage(fs)) return;
    if (filename == "" || !(*fs).exists("/BruceGPS/" + filename)) return;

    File file = (*fs).open("/BruceGPS/" + filename, FILE_APPEND);

    static const char footer[] = "    </trkseg>\r\n  </trk>\r\n</gpx>\r\n";
    if (!file || file.write(reinterpret_cast<const uint8_t *>(footer), sizeof(footer) - 1) != sizeof(footer) - 1) {
        storageWriteFailed = true;
        displayError("GPS save failed", true);
    }

    file.close();
}

void GPSTracker::add_coord() {
    if (storageWriteFailed) {
        returnToMenu = true;
        return;
    }
    FS *fs;
    if (!getFsStorage(fs)) {
        padprintln("Storage setup error");
        returnToMenu = true;
        return;
    }

    if (filename == "") create_filename();

    if (!(*fs).exists("/BruceGPS")) (*fs).mkdir("/BruceGPS");

    bool is_new_file = false;
    if (!(*fs).exists("/BruceGPS/" + filename)) is_new_file = true;
    File file = (*fs).open("/BruceGPS/" + filename, is_new_file ? FILE_WRITE : FILE_APPEND);

    if (!file) {
        padprintln("Failed to open file for writing");
        returnToMenu = true;
        return;
    }

    char record[384];
    int length = snprintf(
        record, sizeof(record),
        "      <trkpt lat=\"%f\" lon=\"%f\">\n"
        "        <sym>Waypoint</sym>\r\n"
        "        <ele>%f</ele>\n"
        "        <hdop>%f</hdop>\n"
        "        <sat>%lu</sat>\n"
        "      </trkpt>\r\n",
        gps.location.lat(), gps.location.lng(), gps.altitude.meters(), gps.hdop.hdop(),
        static_cast<unsigned long>(gps.satellites.value())
    );
    bool saved = length > 0 && static_cast<size_t>(length) < sizeof(record);
    if (saved && is_new_file) saved = add_initial_file_data(file);
    if (saved) saved = file.write(reinterpret_cast<const uint8_t *>(record), length) == static_cast<size_t>(length);
    if (!saved) {
        storageWriteFailed = true;
        returnToMenu = true;
        file.close();
        displayError("GPS save failed", true);
        return;
    }

    gpsCoordCount++;

    file.close();

    drawUiString(arFormat("Latitude: %.6f", gps.location.lat()), BORDER_PAD_X, 98, tftWidth - 2 * BORDER_PAD_X, 2);
    drawUiString(arFormat("Longitude: %.6f", gps.location.lng()), BORDER_PAD_X, 118, tftWidth - 2 * BORDER_PAD_X, 2);
}

void GPSTracker::releasePins() {
    rxPinReleased = false;
    if (bruceConfigPins.CC1101_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
        bruceConfigPins.NRF24_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
#if !defined(LITE_VERSION)
        bruceConfigPins.W5500_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
        bruceConfigPins.LoRa_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
#endif
        bruceConfigPins.SDCARD_bus.checkConflict(bruceConfigPins.gps_bus.rx)) {
        // T-Embed CC1101 and T-Display S3 Touch ties this pin to the NRF24 CS; switch it to input so the GPS
        // UART can drive it.
        pinMode(bruceConfigPins.gps_bus.rx, INPUT);
        rxPinReleased = true;
    }
}

void GPSTracker::restorePins() {
    if (rxPinReleased) {
        if (bruceConfigPins.CC1101_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
            bruceConfigPins.NRF24_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
#if !defined(LITE_VERSION)
            bruceConfigPins.W5500_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
            bruceConfigPins.LoRa_bus.checkConflict(bruceConfigPins.gps_bus.rx) ||
#endif
            bruceConfigPins.SDCARD_bus.checkConflict(bruceConfigPins.gps_bus.rx)) {
            // Restore the original board state after leaving the GPS app s
            // o the radio/other peripherals behave as expected
            pinMode(bruceConfigPins.gps_bus.rx, OUTPUT);
            if (bruceConfigPins.gps_bus.rx == bruceConfigPins.CC1101_bus.cs ||
                bruceConfigPins.gps_bus.rx == bruceConfigPins.NRF24_bus.cs ||
#if !defined(LITE_VERSION)
                bruceConfigPins.gps_bus.rx == bruceConfigPins.W5500_bus.cs ||
                bruceConfigPins.gps_bus.rx == bruceConfigPins.W5500_bus.cs ||
#endif
                bruceConfigPins.gps_bus.rx == bruceConfigPins.SDCARD_bus.cs) {
                // If it is conflicting to an SPI CS pin, keep it HIGH
                digitalWrite(bruceConfigPins.gps_bus.rx, HIGH);
            } else {
                // If it is conflicting with any other SPI pin, keep it LOW
                // Avoids CC1101 Jamming and nRF24 radio to keep enabled
                digitalWrite(bruceConfigPins.gps_bus.rx, LOW);
            }
        }
        rxPinReleased = false;
    }
}
