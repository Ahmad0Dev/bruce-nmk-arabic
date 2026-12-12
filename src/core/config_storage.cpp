#include "config_storage.h"
#include <freertos/semphr.h>

namespace {
SemaphoreHandle_t storageMutex() {
    static StaticSemaphore_t storage;
    static SemaphoreHandle_t handle = xSemaphoreCreateMutexStatic(&storage);
    return handle;
}
struct StorageLock {
    StorageLock() { xSemaphoreTake(storageMutex(), portMAX_DELAY); }
    ~StorageLock() { xSemaphoreGive(storageMutex()); }
};

bool readDocument(FS &fs, const String &path, JsonDocument &document) {
    document.clear();
    File file = fs.open(path, FILE_READ);
    if (!file || file.isDirectory()) return false;
    DeserializationError error = deserializeJson(document, file);
    file.close();
    if (error || !document.is<JsonObject>()) {
        document.clear();
        return false;
    }
    return true;
}
}

bool readConfigJson(FS &fs, const char *path, JsonDocument &document) {
    StorageLock lock;
    const String target(path);
    if (readDocument(fs, target, document)) return true;
    if (readDocument(fs, target + ".bak", document)) return true;
    return readDocument(fs, target + ".tmp", document);
}

bool writeConfigJsonAtomic(FS &fs, const char *path, const JsonDocument &document) {
    StorageLock lock;
    if (!document.is<JsonObjectConst>() || document.overflowed()) return false;
    const String target(path), temporary = target + ".tmp", backup = target + ".bak";
    JsonDocument verified;
    const bool targetValid = readDocument(fs, target, verified);
    bool backupValid = readDocument(fs, backup, verified);
    // A completed .tmp may be the only surviving commit. Preserve it before opening a new .tmp.
    if (!targetValid && !backupValid && readDocument(fs, temporary, verified)) {
        if (fs.exists(backup) && !fs.remove(backup)) return false;
        if (!fs.rename(temporary, backup)) return false;
        backupValid = true;
    }
    verified.clear();
    const size_t expected = measureJsonPretty(document);
    File file = fs.open(temporary, FILE_WRITE);
    if (!file) return false;
    const size_t written = serializeJsonPretty(document, file);
    file.flush();
    const size_t stored = file.size();
    file.close();
    if (written != expected || stored != expected) {
        fs.remove(temporary);
        return false;
    }
    if (!readDocument(fs, temporary, verified)) {
        fs.remove(temporary);
        return false;
    }

    // LittleFS replaces an existing target atomically. Some removable filesystems refuse replacement.
    if (fs.rename(temporary, target)) {
        fs.remove(backup);
        return true;
    }
    if (fs.exists(target)) {
        if (targetValid) {
            if (fs.exists(backup) && !fs.remove(backup)) return false;
            if (!fs.rename(target, backup)) return false;
            backupValid = true;
        } else {
            // Never replace a valid recovery backup with a corrupt primary file.
            if (!fs.remove(target)) return false;
        }
    }
    if (fs.rename(temporary, target)) {
        fs.remove(backup);
        return true;
    }
    // If restoration also fails, readConfigJson can still recover the previous .bak at next boot.
    if (backupValid && !fs.exists(target)) fs.rename(backup, target);
    // Keep the verified temporary file if recovery/commit was interrupted again.
    return false;
}
