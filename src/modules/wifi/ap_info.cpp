#include "ap_info.h"

#include "core/display.h"
#include "core/mykeyboard.h"
#include "core/net_utils.h"
#include "core/scrollableTextArea.h"
#include "esp_wifi.h"
#include "lwip/etharp.h"
#include <WiFi.h>
#include <globals.h>

String autoMode2String(wifi_auth_mode_t authMode) {
    switch (authMode) {
        case WIFI_AUTH_OPEN: return "OPEN";
        case WIFI_AUTH_WEP: return "WEP";
        case WIFI_AUTH_WPA_PSK: return "WPA_PSK";
        case WIFI_AUTH_WPA2_PSK: return "WPA2_PSK";
        case WIFI_AUTH_WPA_WPA2_PSK: return "WPA_WPA2_PSK";
        case WIFI_AUTH_ENTERPRISE: return "WPA2_ENTERPRISE";
        case WIFI_AUTH_WPA3_PSK: return "WPA3_PSK";
        case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2_WPA3_PSK";
        case WIFI_AUTH_WAPI_PSK: return "WAPI_PSK";
        case WIFI_AUTH_WPA3_ENT_192: return "WPA3_ENT_192";
        default: return "UNKNOWN";
    }
}

String cypherType2String(wifi_cipher_type_t cipherType) {
    switch (cipherType) {
        case WIFI_CIPHER_TYPE_NONE: return "NONE";
        case WIFI_CIPHER_TYPE_WEP40: return "WEP40";
        case WIFI_CIPHER_TYPE_WEP104: return "WEP104";
        case WIFI_CIPHER_TYPE_TKIP: return "TKIP";
        case WIFI_CIPHER_TYPE_CCMP: return "CCMP";
        case WIFI_CIPHER_TYPE_TKIP_CCMP: return "TKIP_CCMP";
        case WIFI_CIPHER_TYPE_AES_CMAC128: return "AES_CMAC128";
        case WIFI_CIPHER_TYPE_SMS4: return "SMS4";
        case WIFI_CIPHER_TYPE_GCMP: return "GCMP";
        case WIFI_CIPHER_TYPE_GCMP256: return "GCMP256";
        case WIFI_CIPHER_TYPE_AES_GMAC128: return "AES_GMAC128";
        case WIFI_CIPHER_TYPE_AES_GMAC256: return "AES_GMAC256";
        case WIFI_CIPHER_TYPE_UNKNOWN:
        default: return "UNKNOWN";
    }
}

String phyModes2String(wifi_ap_record_t record) {
    String modes;
    if (record.phy_11b || record.phy_11g || record.phy_11g || record.phy_11n) modes = "11";
    if (record.phy_11b) modes += "b/";
    if (record.phy_11g) modes += "g/";
    if (record.phy_11n) modes += "n/";
    if (record.phy_lr) modes += "low/";
    if (!modes.isEmpty()) modes[modes.length() - 1] = ' ';

    if (record.ftm_responder || record.ftm_initiator) {
        modes += "FTM: ";
        if (record.ftm_responder) modes += "RESP ";
        if (record.ftm_initiator) modes += "INIT ";
    }

    return modes.isEmpty() ? "None" : modes;
}

String getChannelWidth(wifi_second_chan_t secondChannel) {
    switch (secondChannel) {
        case WIFI_SECOND_CHAN_NONE: return "HT20";   // 20 MHz channel width (no secondary channel)
        case WIFI_SECOND_CHAN_ABOVE: return "HT40+"; // 40 MHz channel width with secondary channel above
        case WIFI_SECOND_CHAN_BELOW: return "HT40-"; // 40 MHz channel width with secondary channel below
        default: return "Unknown";
    }
}

void fillInfo(ScrollableTextArea &area) {
    wifi_ap_record_t ap_info;
    esp_err_t res;
    if ((res = esp_wifi_sta_get_ap_info(&ap_info)) != ESP_OK) {
        String err;
        switch (res) {
            case ESP_ERR_WIFI_CONN: err = "iface is not initialized"; break;
            case ESP_ERR_WIFI_NOT_CONNECT: err = "station disconnected"; break;
            default: err = arFormat("failed with %d", (int)res); break;
        }

        area.addUiLine(err);
        return; // displayAPInfo shows the error once; never read an uninitialized AP record.
    }

    const auto mac = MAC(ap_info.bssid);

    displayTextLine("Gathering...");

    // in promiscius mode also Rx/Tx can be gathered
    // organized in the most to least usable
    area.addLine(arFormat("SSID: %s", (char *)ap_info.ssid));
    area.addLine(arFormat("PSK: %s", bruceConfig.getWifiPassword((char *)ap_info.ssid).c_str()));
    area.addUiLine("Internet: " + arTr(internetConnection() ? "avail" : "unavail"));
    area.addLine(arFormat("Modes: %s", phyModes2String(ap_info).c_str()));
    area.addLine(arFormat("Signal strength: %ddB", (int)ap_info.rssi));
    // AP might not have assigned IP and gateway ip might differ from an ap ip
    area.addLine(arFormat("Gateway: %s", WiFi.gatewayIP().toString().c_str()));
    area.addLine(arFormat("My IP: %s", WiFi.localIP().toString().c_str()));
    area.addLine(arFormat("Channel: %d %s", ap_info.primary, getChannelWidth(ap_info.second).c_str()));
    area.addLine(arFormat("BSSID: %s", mac.c_str())); // sometimes MAC != BSSID (but we ignore that case)
    area.addLine(arFormat("Manufacturer: %s", getManufacturer(mac).c_str()));
    area.addUiLine(
        arFormat("Auth mode: %s WPA: %s", autoMode2String(ap_info.authmode).c_str(), arTr(ap_info.wps ? "enbld" : "dsbld").c_str())
    );
    area.addUiLine(
        arFormat("Cypher uni: %s multi: %s", cypherType2String(ap_info.pairwise_cipher).c_str(), cypherType2String(ap_info.group_cipher).c_str())
    );
    area.addLine(arFormat("Antenna: %d", (int)ap_info.ant));
}

void displayAPInfo() {
    ScrollableTextArea area = ScrollableTextArea("AP INFO");
    fillInfo(area);
    area.show();
}
