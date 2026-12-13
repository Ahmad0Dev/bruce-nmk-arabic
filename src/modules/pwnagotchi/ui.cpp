/*
Thanks to thoses developers for their projects:
* @7h30th3r0n3 : https://github.com/7h30th3r0n3/Evil-M5Core2 and https://github.com/7h30th3r0n3/PwnGridSpam
* @viniciusbo : https://github.com/viniciusbo/m5-palnagotchi
* @sduenasg : https://github.com/sduenasg/pio_palnagotchi

Thanks to @bmorcelli for his help doing a better code.
*/
#if !defined(LITE_VERSION)
#include "ui.h"
#include "../wifi/sniffer.h"

#define ROW_SIZE 40
#define PADDING 10

int32_t display_w;
int32_t display_h;
int32_t canvas_h;
int32_t canvas_center_x;
int32_t canvas_top_h;
int32_t canvas_bot_h;
int32_t canvas_peers_menu_h;
int32_t canvas_peers_menu_w;

uint8_t menu_current_cmd = 0;
uint8_t menu_current_opt = 0;

void initUi() {
    tft.setTextSize(FP);
    tft.fillScreen(bruceConfig.bgColor);
    tft.setTextColor(bruceConfig.priColor);

    display_w = tftWidth;
    display_h = tftHeight;
    canvas_h = display_h * .8;
    canvas_center_x = display_w / 2;
    canvas_top_h = 42;
    canvas_bot_h = display_h - 22;
    canvas_peers_menu_h = display_h * .8;
    canvas_peers_menu_w = display_w * .8;
}

String getRssiBars(signed int rssi) {
    String rssi_bars = "";

    if (rssi != -1000) {
        if (rssi >= -67) {
            rssi_bars = "[####]";
        } else if (rssi >= -70) {
            rssi_bars = "[### ]";
        } else if (rssi >= -80) {
            rssi_bars = "[##  ]";
        } else {
            rssi_bars = "[#   ]";
        }
    }

    return rssi_bars;
}

void drawTime() {
    unsigned long elapsed = millis() / 1000;
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.fillRect(0, 22, display_w, 19, bruceConfig.bgColor);
    drawUiString(arFormat("Battery %d%% | Up %02lu:%02lu:%02lu", getBattery(), elapsed / 3600,
                          (elapsed / 60) % 60, elapsed % 60), 3, 22, display_w - 6, 1);
}

void drawFooterData(uint8_t friends_run, uint8_t friends_tot, const String &last_friend_name, signed int rssi) {
    tft.fillRect(0, canvas_bot_h, display_w, 22, bruceConfig.bgColor);
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    String stats = arFormat("Friends: %u (%u)", (unsigned)friends_run, (unsigned)friends_tot);
    if (friends_run > 0) stats += " [" + last_friend_name + "] " + getRssiBars(rssi);
    drawUiString(stats, 3, canvas_bot_h + 2, display_w - 6, 2);
}

void updateUi(bool show_toolbars) {
    uint8_t mood_id = getCurrentMoodId();
    String mood_face = getCurrentMoodFace();
    String mood_phrase = getCurrentMoodPhrase();
    bool mood_broken = isCurrentMoodBroken();

    // Draw header and footer
    if (show_toolbars) {
        drawTopCanvas();
        if (tftHeight > 150) drawTime();
        drawFooterData(
            getPwngridRunTotalPeers(),
            getPwngridTotalPeers(),
            getPwngridLastFriendName(),
            getPwngridClosestRssi()
        );
    }

    // Draw mood
    drawMood(mood_face, mood_phrase, mood_broken);

#if defined(HAS_TOUCH)
    TouchFooter();
#endif
}

void drawTopCanvas() {
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.fillRect(0, 0, display_w, canvas_top_h, bruceConfig.bgColor);
    drawUiString(arFormat("Channel %02d | Handshakes %d", ch, num_HS), 3, 2, display_w - 6, 1);
    tft.drawLine(0, canvas_top_h - 1, display_w, canvas_top_h - 1, bruceConfig.priColor);
}

void drawBottomCanvas() {
    // prepare canvas
    tft.setTextSize(FP);
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
    tft.setTextDatum(TR_DATUM);
    // draw screen
    tft.drawPixel(0, 0, 0);
    tft.fillRect(0, canvas_bot_h, display_w, canvas_bot_h + 10, bruceConfig.bgColor);
    drawUiString("NOT AI", 3, canvas_bot_h + 2, display_w - 6, 0);
    tft.drawLine(0, canvas_bot_h, display_w, canvas_bot_h, bruceConfig.priColor);
}

void drawMood(const String &face, const String &phrase, bool broken) {
    // prepare canvas
    tft.setTextColor(bruceConfig.priColor, bruceConfig.bgColor);
#if defined(STACKCHAN)
    tft.setTextSize(FG + 2); // StackChan: the drawn face is the robot's face — go bigger
#else
    tft.setTextSize(FG + 1);
#endif
    tft.setTextDatum(MC_DATUM);
    // draw screen
    tft.drawPixel(0, 0, 0);
    tft.fillRect(0, canvas_top_h + 1, display_w, canvas_bot_h - canvas_top_h - 1, bruceConfig.bgColor);
    tft.drawCentreString(face, canvas_center_x, canvas_top_h + 6, SMOOTH_FONT);
    // prepare canvas
    tft.setTextDatum(BC_DATUM);
    tft.setTextSize(FP);
    // draw screen
    tft.drawPixel(0, 0, 0);
    drawUiString(phrase, 3, canvas_bot_h - 30, display_w - 6, 1);
}
#endif
