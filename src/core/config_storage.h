#pragma once
#include <ArduinoJson.h>
#include <FS.h>

// Read-only recovery: committed file first, then a previous commit or fully written temporary file.
bool readConfigJson(FS &fs, const char *path, JsonDocument &document);
// A failed write keeps the previous committed file recoverable. Never logs document contents.
bool writeConfigJsonAtomic(FS &fs, const char *path, const JsonDocument &document);
