#include "KilroyESP.h"

#include <ctype.h>
#include <string.h>
#include <strings.h>

namespace KilroyESP {
namespace {
char *skipSpace(char *text) {
    while (*text && isspace(static_cast<unsigned char>(*text))) ++text;
    return text;
}

char *token(char *&text) {
    text = skipSpace(text);
    char *start = text;
    while (*text && !isspace(static_cast<unsigned char>(*text))) ++text;
    if (*text) *text++ = '\0';
    return start;
}

bool localSuffix(char *text, Command &command) {
    char *suffix = token(text);
    if (!*suffix) return true;
    if (strcasecmp(suffix, "local") != 0 || *skipSpace(text)) return false;
    command.local = true;
    return true;
}

bool result(char *output, size_t capacity, const char *id, bool ok,
            const char *message, bool local) {
    StaticJsonDocument<256> doc;
    doc["id"] = id;
    doc["status"] = ok ? "OK" : "ERR";
    doc["msg"] = message;
    const char *prefix = local ? "/ww.esp.results " : "/wa /ww.esp.results ";
    size_t prefixLength = strlen(prefix);
    if (!output || doc.overflowed() || prefixLength + measureJson(doc) >= capacity) return false;
    memcpy(output, prefix, prefixLength);
    return serializeJson(doc, output + prefixLength, capacity - prefixLength) > 0;
}
}

bool validId(const char *id) {
    if (!id || !*id || strlen(id) > maxIdBytes) return false;
    for (; *id; ++id) {
        if (!((*id >= 'a' && *id <= 'z') || (*id >= 'A' && *id <= 'Z') ||
              (*id >= '0' && *id <= '9') || *id == '_' || *id == '-')) return false;
    }
    return true;
}

ParseResult parse(char *text, const char *deviceId, Command &command) {
    command = Command{};
    if (!text || !validId(deviceId)) return ParseResult::Ignored;
    char *name = token(text);
    if (strcmp(name, "/wa") == 0) name = token(text);
    if (strncmp(name, "/ww.esp.", 8) != 0 || strcmp(name, "/ww.esp.results") == 0)
        return ParseResult::Ignored;

    char *target = token(text);
    bool help = strcmp(name, "/ww.esp.help") == 0;
    if (help && (!*target || strcasecmp(target, "local") == 0)) {
        command.operation = Operation::Help;
        command.local = *target != '\0';
        if (*skipSpace(text)) command.error = "Unexpected help arguments";
        return ParseResult::Addressed;
    }
    if (strcasecmp(target, deviceId) != 0) return ParseResult::Ignored;

    if (strcmp(name, "/ww.esp.display") == 0) command.operation = Operation::Display;
    else if (strcmp(name, "/ww.esp.text") == 0) command.operation = Operation::Text;
    else if (strcmp(name, "/ww.esp.status") == 0) command.operation = Operation::Status;
    else if (help) command.operation = Operation::Help;
    else if (strcmp(name, "/ww.esp.sensor") == 0) command.operation = Operation::Sensor;
    else if (strcmp(name, "/ww.esp.ack") == 0) command.operation = Operation::Ack;
    else command.error = "Unknown ESP command";

    if (command.operation == Operation::Text) {
        command.argument = skipSpace(text);
        if (strncmp(command.argument, "--local", 7) == 0 &&
            (!command.argument[7] || isspace(static_cast<unsigned char>(command.argument[7])))) {
            command.local = true;
            command.argument = skipSpace(command.argument + 7);
        }
        if (!*command.argument) command.error = "Text command requires a message";
        return ParseResult::Addressed;
    }
    if (command.operation == Operation::Display) {
        command.argument = skipSpace(text);
        if (*command.argument != '{') {
            command.error = "Display requires a JSON object";
            return ParseResult::Addressed;
        }
        size_t depth = 0;
        bool quoted = false, escaped = false;
        for (char *p = command.argument; *p; ++p) {
            if (quoted) {
                if (escaped) escaped = false;
                else if (*p == '\\') escaped = true;
                else if (*p == '"') quoted = false;
            } else if (*p == '"') quoted = true;
            else if (*p == '{') ++depth;
            else if (*p == '}' && --depth == 0) {
                char *suffix = p + 1;
                if (*suffix && !isspace(static_cast<unsigned char>(*suffix))) {
                    command.error = "Unexpected display suffix";
                } else {
                    if (*suffix) *suffix++ = '\0';
                    if (!localSuffix(suffix, command)) command.error = "Unexpected display arguments";
                }
                return ParseResult::Addressed;
            }
        }
        command.error = "Incomplete display JSON";
        return ParseResult::Addressed;
    }
    if (command.operation == Operation::Sensor || command.operation == Operation::Ack) {
        command.argument = token(text);
        if (!*command.argument) command.error = "Missing sensor name or event ID";
    }
    if (!localSuffix(text, command)) command.error = "Unexpected command arguments";
    return ParseResult::Addressed;
}

bool Capabilities::display(JsonObjectConst, const char *&error) {
    error = "Display is not supported";
    return false;
}
bool Capabilities::text(const char *, const char *&error) {
    error = "Text display is not supported";
    return false;
}
bool Capabilities::sensor(const char *, JsonDocument &, const char *&error) {
    error = "Sensor is not available";
    return false;
}
bool Capabilities::acknowledge(const char *, const char *&error) {
    error = "No matching pending event";
    return false;
}

Outcome execute(const Command &command, const char *deviceId, Capabilities &capabilities,
                char *output, size_t capacity, const char *&error) {
    if (output && capacity) output[0] = '\0';
    error = command.error;
    bool ok = false;
    const char *message = nullptr;
    char data[1024]{};
    if (!error) {
        if (command.operation == Operation::Ack) {
            ok = capabilities.acknowledge(command.argument, error);
            if (!ok && !error) error = "Event acknowledgement failed";
            return ok ? Outcome::Acknowledged : Outcome::AckRejected;
        }
        if (command.operation == Operation::Display) {
            DynamicJsonDocument doc(documentCapacity);
            DeserializationError jsonError = deserializeJson(doc, command.argument);
            if (jsonError) error = jsonError.c_str();
            else {
                ok = capabilities.display(doc.as<JsonObjectConst>(), error);
                message = "Display updated";
            }
        } else if (command.operation == Operation::Text) {
            ok = capabilities.text(command.argument, error);
            message = "Text displayed";
        } else if (command.operation == Operation::Status || command.operation == Operation::Sensor) {
            DynamicJsonDocument doc(2048);
            ok = command.operation == Operation::Status ? capabilities.status(doc, error)
                : capabilities.sensor(command.argument, doc, error);
            if (ok) {
                if (doc.overflowed() || measureJson(doc) >= sizeof(data)) {
                    ok = false;
                    error = "Device data exceeds result buffer";
                } else {
                    serializeJson(doc, data, sizeof(data));
                    message = data;
                }
            }
        } else if (command.operation == Operation::Help) {
            ok = true;
            message = "/ww.esp.display <id> <screen-json> [local]; /ww.esp.text <id> [--local] <text>; "
                      "/ww.esp.status <id> [local]; "
                      "/ww.esp.sensor <id> <name> [local]; /ww.esp.ack <id> <event-id> [local]; "
                      "/ww.esp.help [id] [local]. Results: {id,status:OK|ERR,msg}. "
                      "Display and sensors depend on device capabilities. "
                      "Display draw opcode clearScreen clears to black, preserving buttons; "
                      "check status clear_screen for support. Ack never replies.";
        }
    }
    if (!ok && !error) error = "ESP command failed";
    if (command.operation == Operation::Ack) return Outcome::AckRejected;
    if (!result(output, capacity, deviceId, ok, ok ? message : error, command.local)) {
        error = "Cannot encode ESP result";
        if (result(output, capacity, deviceId, false, error, command.local)) return Outcome::Failure;
        return Outcome::OutputError;
    }
    return ok ? Outcome::Success : Outcome::Failure;
}

bool expandTask(char *output, size_t capacity, const char *task, const char *deviceId,
                const char *ip, const char *settingsUrl, const char *&error) {
    error = nullptr;
    if (!output || !capacity || !task || !deviceId || !ip || !settingsUrl) {
        error = "Invalid button template arguments";
        return false;
    }
    size_t used = 0;
    output[0] = '\0';
    while (*task) {
        const char *value = task;
        size_t length = 1;
        if (strncmp(task, "{{", 2) == 0) {
            const char *end = strstr(task + 2, "}}");
            if (!end) {
                error = "Unclosed button template token";
                return false;
            }
            size_t tokenLength = static_cast<size_t>(end - task - 2);
            if (tokenLength == 2 && strncmp(task + 2, "id", 2) == 0) value = deviceId;
            else if (tokenLength == 2 && strncmp(task + 2, "ip", 2) == 0) value = ip;
            else if (tokenLength == 12 && strncmp(task + 2, "settings_url", 12) == 0) value = settingsUrl;
            else {
                error = "Unknown button template token";
                return false;
            }
            length = strlen(value);
            task = end + 2;
        } else {
            ++task;
        }
        if (length >= capacity - used) {
            error = "Expanded button task exceeds buffer";
            return false;
        }
        memcpy(output + used, value, length);
        used += length;
        output[used] = '\0';
    }
    return true;
}
}
