"""Apply bounded, repeatable fixes to the dependency used by this build."""
from pathlib import Path
Import("env")
root = Path(env.subst("$PROJECT_DIR"))
driver = root / '.pio' / 'libdeps' / env.subst('$PIOENV') / 'SmartRC-CC1101-Driver-Lib' / 'ELECHOUSE_CC1101_SRC_DRV.cpp'
text = driver.read_text(encoding='utf-8')
marker = '// NMK: acquire the shared SPI transaction before selecting the radio.'
if marker not in text:
    old = '''  //End transaction to ensure openin a new session with the right SPISettings
  digitalWrite(SS_PIN, HIGH);
  cc_spi->endTransaction();
  if(_begin_end_logic) cc_spi->end();
  if(_begin_end_logic) cc_spi->begin(SCK_PIN,MISO_PIN,MOSI_PIN,SS_PIN);
  digitalWrite(SS_PIN, LOW);
  cc_spi->beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));'''
    new = '''  // NMK: acquire the shared SPI transaction before selecting the radio.
  // Ending it here could release a mutex owned by the display task and assert.
  if(_begin_end_logic) cc_spi->begin(SCK_PIN,MISO_PIN,MOSI_PIN,SS_PIN);
  cc_spi->beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(SS_PIN, LOW);'''
    end_old = '''  cc_spi->endTransaction();
  digitalWrite(SS_PIN, HIGH);
  if(_begin_end_logic) cc_spi->end();'''
    end_new = '''  digitalWrite(SS_PIN, HIGH);
  cc_spi->endTransaction();
  if(_begin_end_logic) cc_spi->end();'''
    if text.count(old) != 1 or text.count(end_old) != 1:
        raise RuntimeError('CC1101 source differs; review shared-SPI patch before building')
    driver.write_text(text.replace(old,new).replace(end_old,end_new),encoding='utf-8')
print('[NMK] CC1101 shared-SPI ownership fix verified')

# NMK: each CC1101 operation owns a complete non-recursive SPI transaction.
# Init must not wrap Reset/register helpers in a second transaction.
transaction_patches = (('bool ELECHOUSE_CC1101::Reset (void)\n{\n  SpiStart();\n\tdigitalWrite(SS_PIN, LOW);\n\tdelay(1);\n\tdigitalWrite(SS_PIN, HIGH);\n\tdelay(1);\n\tdigitalWrite(SS_PIN, LOW);\n  if(!checkMISO()) return false;\n  cc_spi->transfer(CC1101_SRES);\n  if(!checkMISO()) return false;\n\tdigitalWrite(SS_PIN, HIGH);\n  return true;\n}', 'bool ELECHOUSE_CC1101::Reset (void)\n{\n  SpiStart();\n\tdigitalWrite(SS_PIN, LOW);\n\tdelay(1);\n\tdigitalWrite(SS_PIN, HIGH);\n\tdelay(1);\n\tdigitalWrite(SS_PIN, LOW);\n  if(!checkMISO()) { SpiEnd(); return false; }\n  cc_spi->transfer(CC1101_SRES);\n  if(!checkMISO()) { SpiEnd(); return false; }\n  SpiEnd();\n  return true;\n}'), ('bool ELECHOUSE_CC1101::Init(void)\n{\n  // check if SPI Pins are set\n  setSpi();\n  pinMode(SS_PIN, OUTPUT);\n  // If there were no different SPI Instance, use This lib instance\n  if(cc_spi==nullptr || _begin_end_logic) {\n    DEBUG_CC1101("CC1101: Null pointer SPI instance or Begin/end");\n    _begin_end_logic=true;\n    cc_spi=&_cc_spi;\n    cc_spi->begin(SCK_PIN,MISO_PIN,MOSI_PIN,SS_PIN);\n    delay(1);\n  } else { DEBUG_CC1101("CC1101: Using other instance"); }\n\n  SpiStart();                   //Start SPI Transaction\n  digitalWrite(SS_PIN, HIGH);\n  if(!Reset()) return false;                      //CC1101 reset\n  RegConfigSettings();          //CC1101 register config\n  SpiEnd();                     //Stops SPI Transaction\n  return true;\n}', 'bool ELECHOUSE_CC1101::Init(void)\n{\n  // check if SPI Pins are set\n  setSpi();\n  pinMode(SS_PIN, OUTPUT);\n  // If there were no different SPI Instance, use This lib instance\n  if(cc_spi==nullptr || _begin_end_logic) {\n    DEBUG_CC1101("CC1101: Null pointer SPI instance or Begin/end");\n    _begin_end_logic=true;\n    cc_spi=&_cc_spi;\n    cc_spi->begin(SCK_PIN,MISO_PIN,MOSI_PIN,SS_PIN);\n    delay(1);\n  } else { DEBUG_CC1101("CC1101: Using other instance"); }\n\n  // Reset and register operations each own a complete SPI transaction.\n  digitalWrite(SS_PIN, HIGH);\n  if(!Reset()) return false;                      //CC1101 reset\n  RegConfigSettings();          //CC1101 register config\n  return true;\n}'), ('bool ELECHOUSE_CC1101::SpiWriteReg(byte addr, byte value)\n{\n  SpiStart();\n  if(!checkMISO()) return false;\n  cc_spi->transfer(addr);\n  cc_spi->transfer(value);\n  SpiEnd();\n  DEBUG_CC1101("Write reg addr: 0x" + String(addr,HEX) + "=0x" + String(value,HEX));\n  return true;\n}', 'bool ELECHOUSE_CC1101::SpiWriteReg(byte addr, byte value)\n{\n  SpiStart();\n  if(!checkMISO()) { SpiEnd(); return false; }\n  cc_spi->transfer(addr);\n  cc_spi->transfer(value);\n  SpiEnd();\n  DEBUG_CC1101("Write reg addr: 0x" + String(addr,HEX) + "=0x" + String(value,HEX));\n  return true;\n}'), ('bool ELECHOUSE_CC1101::SpiWriteBurstReg(byte addr, byte *buffer, byte num)\n{\n  byte i, temp;\n  SpiStart();\n  temp = addr | WRITE_BURST;\n  if(!checkMISO()) return false;\n  DEBUG_CC11012("\\nWrite burst addr: 0x" + String(temp,HEX) + "=");\n  cc_spi->transfer(temp);\n  for (i = 0; i < num; i++)\n  {\n  cc_spi->transfer(buffer[i]);\n  DEBUG_CC11012(" 0x" + String(buffer[i],HEX));\n  }\n  DEBUG_CC1101()\n  SpiEnd();\n  return true;\n}', 'bool ELECHOUSE_CC1101::SpiWriteBurstReg(byte addr, byte *buffer, byte num)\n{\n  byte i, temp;\n  SpiStart();\n  temp = addr | WRITE_BURST;\n  if(!checkMISO()) { SpiEnd(); return false; }\n  DEBUG_CC11012("\\nWrite burst addr: 0x" + String(temp,HEX) + "=");\n  cc_spi->transfer(temp);\n  for (i = 0; i < num; i++)\n  {\n  cc_spi->transfer(buffer[i]);\n  DEBUG_CC11012(" 0x" + String(buffer[i],HEX));\n  }\n  DEBUG_CC1101()\n  SpiEnd();\n  return true;\n}'), ('bool ELECHOUSE_CC1101::SpiStrobe(byte strobe)\n{\n  SpiStart();\n  if(!checkMISO()) return false;\n  cc_spi->transfer(strobe);\n  SpiEnd();\n  DEBUG_CC1101("Write Strobe: 0x" + String(strobe,HEX));\n  return true;\n}', 'bool ELECHOUSE_CC1101::SpiStrobe(byte strobe)\n{\n  SpiStart();\n  if(!checkMISO()) { SpiEnd(); return false; }\n  cc_spi->transfer(strobe);\n  SpiEnd();\n  DEBUG_CC1101("Write Strobe: 0x" + String(strobe,HEX));\n  return true;\n}'), ('byte ELECHOUSE_CC1101::SpiReadReg(byte addr)\n{\n  byte temp, value;\n  SpiStart();\n  temp = addr| READ_SINGLE;\n  if(!checkMISO()) return 0x00;\n  cc_spi->transfer(temp);\n  value=cc_spi->transfer(0);\n  SpiEnd();\n  DEBUG_CC1101("Reading addr: 0x" + String(addr,HEX) + " = 0x" + String(value,HEX));\n  return value;\n}', 'byte ELECHOUSE_CC1101::SpiReadReg(byte addr)\n{\n  byte temp, value;\n  SpiStart();\n  temp = addr| READ_SINGLE;\n  if(!checkMISO()) { SpiEnd(); return 0x00; }\n  cc_spi->transfer(temp);\n  value=cc_spi->transfer(0);\n  SpiEnd();\n  DEBUG_CC1101("Reading addr: 0x" + String(addr,HEX) + " = 0x" + String(value,HEX));\n  return value;\n}'), ('bool ELECHOUSE_CC1101::SpiReadBurstReg(byte addr, byte *buffer, byte num)\n{\n  byte i,temp;\n  SpiStart();\n  temp = addr | READ_BURST;\n  if(!checkMISO()) return false;\n  DEBUG_CC11012("\\nReading addr: 0x" + String(temp,HEX) + " = ");\n  cc_spi->transfer(temp);\n  for(i=0;i<num;i++)\n  {\n  buffer[i]=cc_spi->transfer(0);\n  DEBUG_CC11012(" " + String(buffer[i],HEX));\n  }\n  DEBUG_CC1101()\n  SpiEnd();\n  return true;\n}', 'bool ELECHOUSE_CC1101::SpiReadBurstReg(byte addr, byte *buffer, byte num)\n{\n  byte i,temp;\n  SpiStart();\n  temp = addr | READ_BURST;\n  if(!checkMISO()) { SpiEnd(); return false; }\n  DEBUG_CC11012("\\nReading addr: 0x" + String(temp,HEX) + " = ");\n  cc_spi->transfer(temp);\n  for(i=0;i<num;i++)\n  {\n  buffer[i]=cc_spi->transfer(0);\n  DEBUG_CC11012(" " + String(buffer[i],HEX));\n  }\n  DEBUG_CC1101()\n  SpiEnd();\n  return true;\n}'), ('byte ELECHOUSE_CC1101::SpiReadStatus(byte addr)\n{\n  byte value,temp;\n  SpiStart();\n  temp = addr | READ_BURST;\n  if(!checkMISO()) return 0x00;\n  cc_spi->transfer(temp);\n  value=cc_spi->transfer(0);\n  SpiEnd();\n  DEBUG_CC1101("Reading Reg addr: 0x" + String(addr,HEX) + " = 0x" + String(value,HEX));\n  return value;\n}', 'byte ELECHOUSE_CC1101::SpiReadStatus(byte addr)\n{\n  byte value,temp;\n  SpiStart();\n  temp = addr | READ_BURST;\n  if(!checkMISO()) { SpiEnd(); return 0x00; }\n  cc_spi->transfer(temp);\n  value=cc_spi->transfer(0);\n  SpiEnd();\n  DEBUG_CC1101("Reading Reg addr: 0x" + String(addr,HEX) + " = 0x" + String(value,HEX));\n  return value;\n}'))
transaction_text = driver.read_text(encoding='utf-8')
for transaction_old, transaction_new in transaction_patches:
    if transaction_text.count(transaction_old) == 1 and transaction_new not in transaction_text:
        transaction_text = transaction_text.replace(transaction_old, transaction_new)
    elif transaction_text.count(transaction_new) != 1 or transaction_old in transaction_text:
        raise RuntimeError('CC1101 transaction scope differs; review Init/Reset/failure cleanup before building')
if driver.read_text(encoding='utf-8') != transaction_text:
    driver.write_text(transaction_text, encoding='utf-8')
print('[NMK] CC1101 Init/Reset and SPI failure cleanup verified')

# These libraries used the same external class name for different scan filters.
# Give each callback internal linkage and verify the v1/v2 virtual signature.
libdeps = root / '.pio' / 'libdeps' / env.subst('$PIOENV')
callback_patches = []
for library, filename, callback, device_name in (
    ('ESP Chameleon Ultra', 'chameleonUltra.cpp', 'NmkChameleonScanCallbacks', 'ChameleonUltra'),
    ('ESP Amiibolink', 'amiibolink.cpp', 'NmkAmiibolinkScanCallbacks', 'amiibolink'),
):
    old_class = '''class scanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
    void onResult(NimBLEAdvertisedDevice* advertisedDevice) {
        if (advertisedDevice->getName() == "%s") {
            NimBLEDevice::getScan()->stop();
        }
    }
};''' % device_name
    new_class = '''namespace {
class %s : public NimBLEAdvertisedDeviceCallbacks {
#ifdef NIMBLE_V2_PLUS
    void onResult(const NimBLEAdvertisedDevice* advertisedDevice) override {
#else
    void onResult(NimBLEAdvertisedDevice* advertisedDevice) override {
#endif
        if (advertisedDevice->getName() == "%s") {
            NimBLEDevice::getScan()->stop();
        }
    }
};
} // namespace''' % (callback, device_name)
    sites = (
        ('pScan->setScanCallbacks(new scanCallbacks());',
         'pScan->setScanCallbacks(new %s());' % callback),
        ('pScan->setAdvertisedDeviceCallbacks(new scanCallbacks());',
         'pScan->setAdvertisedDeviceCallbacks(new %s());' % callback),
    )
    callback_patches.append((library, filename, callback, old_class, new_class, sites))

callback_patches.append((
    'ESP PN32BLE', 'pn532_ble.cpp', 'NmkPN532BleScanCallbacks',
    '''class scanCallbacks : public NimBLEScanCallbacks
{
    void onResult(const NimBLEAdvertisedDevice *advertisedDevice)
    {
        if (advertisedDevice->getName().find("PN532") != std::string::npos &&
            advertisedDevice->getName().find("BLE") != std::string::npos)
        {
            NimBLEDevice::getScan()->stop();
        }
    }
};''',
    '''namespace {
class NmkPN532BleScanCallbacks : public NimBLEScanCallbacks
{
    void onResult(const NimBLEAdvertisedDevice *advertisedDevice) override
    {
        if (advertisedDevice->getName().find("PN532") != std::string::npos &&
            advertisedDevice->getName().find("BLE") != std::string::npos)
        {
            NimBLEDevice::getScan()->stop();
        }
    }
};
} // namespace''',
    (('pScan->setScanCallbacks(new scanCallbacks(), false);',
      'pScan->setScanCallbacks(new NmkPN532BleScanCallbacks(), false);'),),
))

# Validate every preimage before changing any of the callback source files.
import sys
if str(root) not in sys.path:
    sys.path.insert(0, str(root))
from repair_rfid_lifecycle import canonical_callback_source, apply_rfid_lifecycle
callback_updates = []
for library, filename, callback, old_class, new_class, sites in callback_patches:
    path = libdeps / library / 'src' / filename
    source = path.read_text(encoding='utf-8')
    checked_source = canonical_callback_source(source, callback)
    expected_names = 1 + len(sites)
    if (source.count(old_class) == 1 and source.count('scanCallbacks') == expected_names
            and callback not in source and all(source.count(old) == 1 for old, _ in sites)):
        patched = source.replace(old_class, new_class)
        for old, new in sites:
            patched = patched.replace(old, new)
        callback_updates.append((path, patched))
    elif (checked_source.count(new_class) == 1 and 'scanCallbacks' not in checked_source
          and checked_source.count(callback) == expected_names
          and all(checked_source.count(new) == 1 for _, new in sites)):
        continue
    else:
        raise RuntimeError('%s callback source differs; review callback patch before building' % library)
# The PN532 BLE transport prepends a six-byte ACK to a normal response.
# It must not checksum an incomplete frame or copy beyond CmdResponse buffers.
frame_replacements = (
    ('''bool PN532_BLE::isCompleteFrame(uint8_t *pData, size_t length)
{
    if (length < 10)
    {
        return false;
    }

    uint8_t len = pData[9];
    uint8_t lcs = pData[10];

    Serial.print("Length: ");
    Serial.println(length);

    Serial.print("Data Length: ");
    Serial.println(len);

    if (len + 13 < length)
    {
        Serial.println("Invalid length");
        return false;
    }

    if ((len + lcs) & 0xFF != 0x00)
    {
        Serial.println("Length checksum failed");
        pn532bleBuffer.clear();
        return false;
    }

    uint8_t dcsValue = pData[length - 2];

    uint8_t calculatedDcs = dcs(pData + 11, len);
    if (calculatedDcs != dcsValue)
    {
        Serial.println("Invalid data checksum");
        return false;
    }

    return true;
}''',
     '''bool PN532_BLE::isCompleteFrame(uint8_t *pData, size_t length)
{
    if (!pData || length < 11) return false;
    if (length > sizeof(cmdResponse.raw))
    {
        pn532bleBuffer.clear();
        return false;
    }

    const size_t len = pData[9];
    const uint8_t lcs = pData[10];
    const size_t frameLength = len + 13;
    if (len < 2 || len - 2 > sizeof(cmdResponse.data) ||
        frameLength > sizeof(cmdResponse.raw) || ((len + lcs) & 0xFF) != 0)
    {
        pn532bleBuffer.clear();
        return false;
    }
    if (length < frameLength) return false; // Preserve a valid partial response.
    if (length != frameLength || dcs(pData + 11, len) != pData[frameLength - 2])
    {
        pn532bleBuffer.clear();
        return false;
    }
    return true;
}'''),
    ('''    // add data to buffer
    pn532bleBuffer.insert(pn532bleBuffer.end(), pData, pData + length);''',
     '''    // Bound reassembly before allocating or copying any notification bytes.
    if (!pData || length == 0) return;
    if (length > sizeof(cmdResponse.raw) ||
        pn532bleBuffer.size() > sizeof(cmdResponse.raw) - length)
    {
        pn532bleBuffer.clear();
        return;
    }
    pn532bleBuffer.insert(pn532bleBuffer.end(), pData, pData + length);'''),
    ('''    PN532_BLE::CmdResponse rsp;
    memcpy(rsp.raw, pn532bleBuffer.data(), pn532bleBuffer.size());''',
     '''    PN532_BLE::CmdResponse rsp{};
    memcpy(rsp.raw, pn532bleBuffer.data(), pn532bleBuffer.size());'''),
)
frame_path = libdeps / 'ESP PN32BLE' / 'src' / 'pn532_ble.cpp'
frame_source = next((source for path, source in callback_updates if path == frame_path),
                    frame_path.read_text(encoding='utf-8'))
if all(frame_source.count(old) == 1 and new not in frame_source for old, new in frame_replacements):
    for old, new in frame_replacements:
        frame_source = frame_source.replace(old, new)
    callback_updates = [(path, source) for path, source in callback_updates if path != frame_path]
    callback_updates.append((frame_path, frame_source))
elif not all(frame_source.count(new) == 1 and old not in frame_source for old, new in frame_replacements):
    raise RuntimeError('PN532 BLE frame source differs; review bounds patch before building')

for path, patched in callback_updates:
    path.write_text(patched, encoding='utf-8')
print('[NMK] BLE scan callback linkage and virtual signatures verified (3 libraries)')
print('[NMK] PN532 BLE frame and reassembly bounds verified')

# NMK: keep firmware text codecs independent of the C++ stream/locale runtime.
import json
uart_path = libdeps / 'ESP PN532 UART' / 'src' / 'TagTechnology.cpp'
uart_text = uart_path.read_text(encoding='utf-8')
uart_old = "    std::ostringstream hexStream;\n    for (const auto &byte : *data)\n    {\n        hexStream << std::uppercase << std::setw(2) << std::setfill('0') << std::hex << static_cast<int>(byte);\n    }\n    return hexStream.str();"
uart_new = '    // NMK: exact two-digit uppercase hex, without C++ stream locale tables.\n    static const char digits[] = "0123456789ABCDEF";\n    std::string output;\n    output.reserve(data->size() * 2);\n    for (uint8_t byte : *data) {\n        output.push_back(digits[byte >> 4]);\n        output.push_back(digits[byte & 15]);\n    }\n    return output;'
if uart_text.count(uart_old) == 1 and uart_new not in uart_text:
    uart_text = uart_text.replace(uart_old, uart_new)
elif uart_text.count(uart_new) != 1 or uart_old in uart_text:
    raise RuntimeError('PN532 UART hex formatter differs; inspect before patching')
uart_text = uart_text.replace('#include <sstream>\n', '').replace('#include <iomanip>\n', '')
if uart_path.read_text(encoding='utf-8') != uart_text:
    uart_path.write_text(uart_text, encoding='utf-8')

# This dependency ships desktop self-tests in src/. Keep the library itself,
# but do not link its test main/std::cout into an embedded firmware image.
ber_manifest = libdeps / 'BER-TLV' / 'library.json'
ber_data = json.loads(ber_manifest.read_text(encoding='utf-8'))
ber_build = ber_data.setdefault('build', {})
ber_filter = ber_build.get('srcFilter', ['+<*>'])
if isinstance(ber_filter, str): ber_filter = [ber_filter]
if '-<tests.cpp>' not in ber_filter: ber_filter.append('-<tests.cpp>')
ber_build['srcFilter'] = ber_filter
ber_json = json.dumps(ber_data, indent=2) + '\n'
if ber_manifest.read_text(encoding='utf-8') != ber_json:
    ber_manifest.write_text(ber_json, encoding='utf-8')
print('[NMK] UART hex formatter and embedded-only BER-TLV source filter verified')

# The bundled Arduino sdkconfig defines INTERNAL before NimBLE sees the board's
# supported EXTERNAL host allocator option. Give an explicit external selection
# precedence, otherwise exp_nimble_mem.c silently uses internal/DMA-capable RAM.
# This changes only NimBLE host pools, not controller buffers or the DMA guard.
nimconfig = libdeps / 'NimBLE-Arduino' / 'src' / 'nimconfig.h'
nimtext = nimconfig.read_text(encoding='utf-8')
nimold = '''#ifndef CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL
#define CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL 1
#endif'''
nimnew = '''// NMK: respect an explicit PSRAM host allocator over Arduino sdkconfig.
#if defined(CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL) && CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_EXTERNAL
#undef CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL
#else
#define CONFIG_BT_NIMBLE_MEM_ALLOC_MODE_INTERNAL 1
#endif'''
if nimnew not in nimtext:
    if nimtext.count(nimold) != 1:
        raise RuntimeError('NimBLE allocator configuration changed; review before building')
    nimconfig.write_text(nimtext.replace(nimold, nimnew), encoding='utf-8')
print('[NMK] NimBLE explicit host allocator precedence verified')

apply_rfid_lifecycle(libdeps)
