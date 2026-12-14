# أرشيف فحص النصوص غير المعرّبة — v5

**هذا الفحص تاريخي، قبل إصلاحات repair3. لا يمثل قائمة الفجوات الحالية ولا نسبة اكتمال التعريب.** احتُفظ به لتوثيق نقطة البداية؛ أصلحت التعديلات اللاحقة نصوصًا كثيرة مذكورة أدناه.

مولّد بـ `nmk-arabic/tools/find_untranslated.py`. يشمل أسماء أجهزة وبروتوكولات تبقى بالإنجليزي عمدًا، ونصوص شاشات كانت تحتاج ربطًا. البحث يعتمد على أنماط محددة ولا يغطي جميع النصوص الديناميكية أو السكربتات؛ كل نتيجة تحتاج مراجعة بشرية. راجع [الحالة الحالية وحدود التحقق](../docs/VALIDATION.md) و[طريقة مراجعة الترجمات](tools/README.md).

## src/core/i2c_finder.cpp (1)
Checking I2C addresses ...\n\n

## src/core/menu_items/BleMenu.cpp (1)
Ninebot

## src/core/menu_items/IRMenu.cpp (1)
TV-B-Gone

## src/core/menu_items/NRF24.cpp (1)
MouseJack

## src/core/menu_items/OthersMenu.cpp (4)
Megalodon | iButton | BadUSB | USB U2F

## src/core/menu_items/RFIDMenu.cpp (3)
Amiibolink | Chameleon | PN532 UART

## src/core/menu_items/RFMenu.cpp (1)
ProtoPirate

## src/core/menu_items/WifiMenu.cpp (9)
ReverseShell | SOCKS4 Proxy | TelNET | SSH | SDR | Wireguard | Responder | Brucegotchi | WiFite

## src/core/sd_functions.cpp (2)
CRC32 | MD5

## src/core/settings.cpp (77)
M5 RF433T/R | CC1101 | M5 RFID2 | PN532 I2C G33 | PN532 I2C G36 | PN532 on I2C | PN532 on SPI | RC522 on SPI | ST25R3916 SPI | ST25R3916 I2C | CC1101 M5 Cap | UTC-12 (Baker Island, Howland Island) | UTC-11 (Niue, Pago Pago) | UTC-10 (Honolulu, Papeete) | UTC-9 (Anchorage, Gambell) | UTC-9.5 (Marquesas Islands) | UTC-8 (Los Angeles, Vancouver, Tijuana) | UTC-7 (Denver, Phoenix, Edmonton) | UTC-6 (Mexico City, Chicago, Tegucigalpa) | UTC-5 (New York, Toronto, Lima) | UTC-4 (Caracas, Santiago, La Paz) | UTC-3 (Brasilia, Sao Paulo, Montevideo) | UTC-2 (South Georgia, Mid-Atlantic) | UTC-1 (Azores, Cape Verde) | UTC+0 (London, Lisbon, Casablanca) | UTC+0.5 (Tehran) | UTC+1 (Berlin, Paris, Rome) | UTC+2 (Cairo, Athens, Johannesburg) | UTC+3 (Moscow, Riyadh, Nairobi) | UTC+3.5 (Tehran) | UTC+4 (Dubai, Baku, Muscat) | UTC+4.5 (Kabul) | UTC+5 (Islamabad, Karachi, Tashkent) | UTC+5.5 (New Delhi, Mumbai, Colombo) | UTC+5.75 (Kathmandu) | UTC+6 (Dhaka, Almaty, Omsk) | UTC+6.5 (Yangon, Cocos Islands) | UTC+7 (Bangkok, Jakarta, Hanoi) | UTC+8 (Beijing, Singapore, Perth) | UTC+8.75 (Eucla) | UTC+9 (Tokyo, Seoul, Pyongyang) | UTC+9.5 (Adelaide, Darwin) | UTC+10 (Sydney, Melbourne, Vladivostok) | UTC+10.5 (Lord Howe Island) | UTC+11 (Solomon Islands, Nouméa) | UTC+12 (Auckland, Fiji, Kamchatka) | UTC+12.75 (Chatham Islands) | UTC+13 (Tonga, Phoenix Islands) | UTC+14 (Kiritimati) | 9600 bps | 19200 bps | 38400 bps | 57600 bps | 115200 bps | Default MAC ( | SCK = | MISO= | MOSI= | CS  = | CE/GDO0= | NC/GDO2= | RX =  | TX =  | SDA =  | SCL =  | BCLK= | WCLK= | DOUT= | MCLK= | Type= | CLK/BCLK= | WS  = | DATA= | PDM | I2S MSB | I2S Philips | BLE API OFF

## src/core/theme.cpp (19)
wifi | ble | ethernet | rf | rfid | fm | ir | files | gps | nrf | interpreter | clock | others | connect | config | boot_img | boot_sound | lora | wire

## src/modules/NRF24/nrf_jammer.cpp (6)
USB          | Zigbee       | NRF JAMMER | STATUS :  | MODE :  | HOP  : 

## src/modules/NRF24/nrf_mousejack.cpp (39)
ENTER | RETURN | ESCAPE | ESC | BACKSPACE | TAB | SPACE | CAPSLOCK | DELETE | INSERT | HOME | END | PAGEUP | PAGEDOWN | UP | UPARROW | DOWN | DOWNARROW | LEFT | LEFTARROW | RIGHT | RIGHTARROW | PRINTSCREEN | SCROLLLOCK | PAUSE | BREAK | CTRL | CONTROL | SHIFT | ALT | GUI | WINDOWS | COMMAND | MENU | APP | DuckyScript | MOUSEJACK SCAN | INJECTING | DUCKYSCRIPT

## src/modules/NRF24/nrf_spectrum.cpp (1)
;

    uint8_t rpdValues[CHANNELS] = {0};
    digitalWrite(bruceConfigPins.NRF24_bus.io0, LOW);

    for (int i = 0; i < CHANNELS; i++) {
        NRFradio.setChannel(i);
        NRFradio.startListening();
        delayMicroseconds(128);
        NRFradio.stopListening();

        int rpd = NRFradio.testRPD() ? 1 : 0;
        channel[i] = (channel[i] * 3 + rpd * NRF_FULL_SCALE) / 4;
        rpdValues[i] = channel[i];
    }

    digitalWrite(bruceConfigPins.NRF24_bus.io0, HIGH);

    if (web) {
        for (int i = 0; i < CHANNELS; i++) {
            if (i > 0) result += 

## src/modules/badusb_ble/ducky_typer.cpp (89)
CTRL-ALT | CTRL-SHIFT | CTRL-GUI | CTRL-ESCAPE | ALT-SHIFT | ALT-GUI | GUI-SHIFT | GUI-SPACE | CTRL-ALT-SHIFT | CTRL-ALT-GUI | ALT-SHIFT-GUI | CTRL-SHIFT-GUI | SYSREQ | REM | STRING | STRINGLN | DELAY | DEFAULTDELAY | DEFAULT_DELAY | STRING_DELAY | STRINGDELAY | DEFAULT_STRING_DELAY | DEFAULTSTRINGDELAY | REPEAT | WAIT_FOR_BUTTON_PRESS | ALTCHAR | ALTSTRING | ALTCODE | BACKSPACE | DELETE | ALT | CTRL | CONTROL | GUI | WINDOWS | SHIFT | ESCAPE | ESC | TAB | ENTER | DOWNARROW | DOWN | LEFTARROW | LEFT | RIGHTARROW | RIGHT | UPARROW | UP | BREAK | PAUSE | CAPSLOCK | END | HOME | INSERT | NUMLOCK | PAGEUP | PAGEDOWN | PRINTSCREEN | SCROLLOCK | MENU | APP | SPACE | FN | GLOBE | Ctrl | Shift | Alt | Right Ctrl | Right Shift | Right Alt | Right GUI | Fn | KP / | KP * | KP - | KP + | KP Enter | KP 0 | KP 1 | KP 2 | KP 3 | KP 4 | KP 5 | KP 6 | KP 7 | KP 8 | KP 9 | KP . | Key delay is below 50ms. You may experience issues with missing keys.

## src/modules/ble/BLE_Suite.cpp (19)
00:1E:DF | AppleSpoof | SecurityBypass | ConnectionParam | WindowsBypass | BootProtocol | StateConfusion | AndroidJustWorks | Preconnection | AddressSpoof | ServiceHijack | a92ee202-5501-4e6b-90fb-79a8c1f2e5a8 | WHISPERPAIR EXPLOIT | b4b40101-b4b4-4a8f-9deb-bc87b8e0a8f5 | b4b40201-b4b4-4a8f-9deb-bc87b8e0a8f5 | 00002a43-0000-1000-8000-00805f9b34fb | BLE SNIFFER | CAPTURED PACKETS | PACKET DETAILS

## src/modules/ble/ble_ninebot.cpp (5)
Ninebot Max 2G / G30 | Ninebot F2 | Ninebot Generic 1 | Ninebot Generic 2 | Ninebot Generic 3

## src/modules/ble/ble_sniffer.cpp (3)
BLE SNIFFER | CAPTURED PACKETS | PACKET DETAILS

## src/modules/ble/ble_spam.cpp (40)
AirPods Pro | AirPods Pro 2nd Gen | AirPods Pro 2nd Gen USB-C | AirPods 4 ANC | AirPods 4 | AirPods Max USB-C | Beats Powerbeats Pro 2 | Beats Solo 3 | AirPods Max | Beats Flex | AirTag | Hermes AirTag | AirPods | AirPods 2nd Gen | AirPods 3rd Gen | Powerbeats 3 | Powerbeats Pro | Beats Solo Pro | Beats Studio Buds | Beats X | Beats Studio 3 | Beats Studio Pro | Beats Fit Pro | Beats Studio Buds+ | Beats Solo 4 | Beats Solo Buds | Powerbeats Fit | Apple TV Setup | Apple Vision Pro | Apple TV Connecting | Apple TV Audio Sync | Setup New Apple TV | HomePod Setup | HomeKit Apple TV | Pair Apple TV | Pixel Fast Pair | Generic Swift Pair | NeverGonnaGiveYoUp | Galaxy Buds | UUID:

## src/modules/ethernet/ARPSpoofer.cpp (2)
/BrucePCAP/ARP_session_ | GTW:

## src/modules/gps/wardriving.cpp (1)
 Alert: 

## src/modules/gps/wdgwars.cpp (1)
Set API key in bruce.conf\nGet it at wdgwars.pl

## src/modules/ir/ir_jammer.cpp (10)
BASIC | TIMING:  | MARK:  | SPACE:  | MIN:  | MAX:  | SPEED:  | STATUS:  | FREQ:  | MODE: 

## src/modules/ir/ir_read.cpp (3)
Protocol:  | RAW Data Captured: | File \"

## src/modules/lora/LoRaRF.cpp (2)
SX1276 | SX1262

## src/modules/others/clicker.cpp (1)
LEFT

## src/modules/others/ibutton.cpp (3)
iButton | UID:  | CRC OK

## src/modules/others/qrcode_menu.cpp (1)
PIX

## src/modules/others/tururururu.cpp (8)
Pirata | pr3y | IncursioHack | r3ck | github.com/bmorcelli | github.com/pr3y | github.com/IncursioHack | github.com/rennancockles

## src/modules/others/u2f.cpp (1)
FIDO HID registration failed. Restart device.

## src/modules/pwnagotchi/mood.cpp (1)
Zzzz...

## src/modules/pwnagotchi/spam.cpp (1)
NOPWND!■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■\n■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■■

## src/modules/rf/protocols/rf_encoder.cpp (10)
Linear | Clemsa | Mastercode | CAME | Nice_12bit | Ansonic | GateTX | Holtek | Holtek_12bit | PhoenixV2

## src/modules/rf/protocols/rf_keeloq.cpp (18)
Rossi | Pecinin | Peccinin | FAAC_RC,XT | Aprimatic | NICE_Smilo | Merlin | Monarch | Dea_Mio | Centurion | MagicXor1 | MagicSer1 | MagicSer2 | MagicSer3 | AERF | Erreka | Pujol | SimpleJCM

## src/modules/rf/protocols/rf_presets.cpp (12)
Ook270Async | Ook650Async | 2FSKDev238Async | 2FSKDev476Async | MSK99_97KbAsync | GFSK9_99KbAsync | FuriHalSubGhzPresetOok270Async | FuriHalSubGhzPresetOok650Async | FuriHalSubGhzPreset2FSKDev238Async | FuriHalSubGhzPreset2FSKDev476Async | FuriHalSubGhzPresetMSK99_97KbAsync | FuriHalSubGhzPresetGFSK9_99KbAsync

## src/modules/rf/protocols/rf_protocol_engine.cpp (1)
TE

## src/modules/rf/protocols/rf_registry.cpp (46)
Princeton | NICE_FLO | Nice_12bit | Linear | Clemsa | Mastercode | CAME | Ansonic | GateTX | Holtek | Holtek_12bit | Holtek_HT12 | PhoenixV2 | RcSwitch_1 | RcSwitch_2 | RcSwitch_3 | RcSwitch_4 | RcSwitch_5 | RcSwitch_6 | RcSwitch_7 | RcSwitch_8 | RcSwitch_9 | RcSwitch_10 | RcSwitch_11 | RcSwitch_12 | StarLine | Kia V3 | Kia V4 | KIA/HYU V3 | KIA/HYU V4 | Suzuki | Suzuki V0 | Honda V0 | Mitsu V0 | Mitsu v0 | Mitsubishi V0 | Mitsubishi v0 | Land Rover V0 | VW | Nice FLO | Nice 12bit | Holtek 12bit | Holtec 12bit | Holtek_HT12X | Phoenix_V2 | hormann

## src/modules/rf/protocols/rf_registry_ext.cpp (39)
FAAC_SLH | PowerSmart | Intertechno_V3 | Marantec | SMC5326 | Honeywell_WDB | Linear_Delta3 | SecPlus_v1 | SecPlus_v2 | Somfy_Telis | Somfy_Keytis | Hormann_HSM | CAME_Twee | CAME_Atomo | Nice_Flor_S | IDO | Nero_Radio | Nero_Sketch | Bett | Feron | Roger | Elplast | Schrader_TPMS | Ford_TPMS | Renault_TPMS | Citroen_TPMS | Toyota_TPMS | Doitrand | Magellan | Dooya | Legrand | Chamb_Code | Marantec24 | Hollarm | Hay21 | GangQi | Dickert_MAHS | Revers_RB2 | MegaCode

## src/modules/rf/rf_bruteforce.cpp (1)
Protocol: 

## src/modules/rf/rf_jammer.cpp (3)
ASK/OOK | RF JAMMER MODE | RF JAMMER

## src/modules/rf/rf_protopirate.cpp (2)
Ook650Async | AM650

## src/modules/rf/rf_scan.cpp (1)
PulseLenghts: 

## src/modules/rf/rf_send.cpp (2)
Protocol: KeeLoq | Protocol: 

## src/modules/rf/rf_utils.cpp (2)
300-348 MHz | Wrong freq, set to 433.92

## src/modules/rfid/PN532KillerTools.cpp (8)
MFC1K | NTAG | ISO15693 | MFKey32v2 | MFKey64 | TCP: | Scanning ISO14443... | Scanning ISO15693...

## src/modules/rfid/amiibo.cpp (3)
AMIIBOLINK | AMIIBO UPLOAD | SET UID MODE

## src/modules/rfid/apdu.cpp (1)
http://www.

## src/modules/rfid/chameleon.cpp (20)
UID:  | CHAMELEON | FULL SCAN MODE | LF READ MODE | LF SCAN MODE | LF CLONE MODE | LF CUSTOM UID MODE | LF EMULATION MODE | LF SAVE MODE | LF LOAD MODE | HF READ MODE | HF SCAN MODE | HF CLONE MODE | HF WRITE MODE | HF CUSTOM UID MODE | HF EMULATION MODE | HF SAVE MODE | HF LOAD MODE | ATQA:  | SAK: 

## src/modules/rfid/emv_reader.cpp (1)
Not an ISO14443-4 card

## src/modules/rfid/pn532ble.cpp (33)
Scan ISO14443A | Scan ISO15693 | Scan EM4100 | Read ISO15693 | Read EM4100 | Write ISO15693 | Save ISO15693 dump | Load ISO15693 | [h] - Scan ISO14443A | [H] - Scan ISO15693 | [l] - Scan EM4100 | [i] - Read ISO15693 | HF 14a Scan | Not ISO14443A Tag | UID:   | ATQA:  | SAK:   | Gen1A:  | Gen3:   | Gen4:   | HF 15 Scan | Not ISO15693 Tag | DSFID:  | AFI:    | ICRef:  | UID:  | ID:   | HF MFC Dump | HF MFU Dump | HF MFU Write Dump | HF 14A Write Dump | HF 15 Dump | HF 15 Write Dump

## src/modules/rfid/rfid125.cpp (5)
SAK:  |             CLONE MODE |             ERASE MODE |        WRITE DATA MODE |        WRITE NDEF MODE

## src/modules/rfid/srix_tool.cpp (11)
;
        result +=  | SRIX TOOL | Chip: PN5 | FW:  | READ TAG MODE | WRITE TAG MODE | READ UID MODE | PN532 INFO | Waiting for tag | UID:  | DEBUG MODE ACTIVE

## src/modules/rfid/tag_o_matic.cpp (22)
https://www. | http://www. | https:// | http:// | tel: | mailto: | ;
            result +=  | SAK:  | UID:  | TAG-O-MATIC | SCAN MODE | CHECK MODE | CLONE MODE | CUSTOM UID MODE | ERASE MODE | WRITE DATA MODE | WRITE NDEF MODE | EMULATE MODE | EMULATE NDEF MODE | ATQA:  | IDm:  | PMm: 

## src/modules/wifi/deauther.cpp (6)
00:24:FE | 00:0F:FE | 00:1B:FC | 00:1C:BE | AP:  | CH:

## src/modules/wifi/evil_portal.cpp (3)
EVIL PORTAL | Victims:  | Attempt: 

## src/modules/wifi/karma_attack.cpp (35)
500ms | 1000ms | 2000ms | 3000ms | SELECT TEMPLATE | KARMA SETUP | LOAD FROM | BROWSE SD | SELECTED | BROWSE LITTLEFS | PCAP:  | Total: | Uniq: | Act: | Queue: | Beac: | Karma: | HS: | PMKID: | Ch: | MAC: | ENHANCED KARMA ATK | MODERN KARMA ATTACK | ADVANCED STATS | Total:  | Karma:  | Active:  | PMKID:  | SSID DATABASE | BROADCAST STATS | KARMA STATS | Responses:  | Clone Atks:  | Vulnerable:  | Act Portal: 

## src/modules/wifi/netcut.cpp (6)
GW:  | NETCUT ACTIVE | IP:   | MAC:  | VIP:  | Gateway MAC not found!\nAttack may fail.

## src/modules/wifi/responder.cpp (1)
RESPONDER

## src/modules/wifi/sdr.cpp (11)
CH  | +19.5 dBm | +17 dBm | +13 dBm | +10 dBm | +4 dBm | 80 MS/s | 40 MS/s | 16 MS/s | SDR | 100-6000 MHz only

## src/modules/wifi/socks4_proxy.cpp (1)
SOCKS4 PROXY

## src/modules/wifi/tcp_utils.cpp (3)
LISTEN TCP | Listening on: | TCP CLIENT

## src/modules/wifi/wifi_atks.cpp (9)
Mom Use This One\n | 01 Never gonna give you up\n | BSSID:  |         EAPOL MSG 1:  |         EAPOL MSG 2:  |         EAPOL MSG 3:  |         EAPOL MSG 4:  | EAPOL MSG: | Deauth sent: 

## src/modules/wifi/wifite.cpp (1)
WiFite

## src/modules/wire/jtag_scan.cpp (8)
TCK:  | TMS:  | TDI:  | TDO:  | JTAG IDCODE | IDCODE:  | TCK: | TDI:

## src/modules/wire/sump_server.cpp (1)
RX 

Total untranslated: 682
