#pragma once

#include <ArduinoJson.h>
#include <stdint.h>

inline bool buildMessage(char *buffer, size_t capacity, const char *node,
                         const char *text, int64_t timestamp) {
    if (!buffer || capacity == 0 || !node || !*node || !text || !*text || timestamp <= 0)
        return false;
    StaticJsonDocument<512> doc;
    doc["from"] = node;
    JsonObject arg = doc.createNestedArray("args").createNestedObject();
    arg["username"] = node;
    arg["text"] = text;
    arg["type"] = "text/plain";
    arg["timestamp"] = timestamp;
    if (doc.overflowed() || measureJson(doc) >= capacity) return false;
    return serializeJson(doc, buffer, capacity) > 0;
}
