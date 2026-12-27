#pragma once

#include <ArduinoJson.h>
#include <stddef.h>

namespace KilroyESP {
constexpr size_t maxIdBytes = 31;
constexpr size_t outputCapacity = 1536;
constexpr size_t documentCapacity = 8192;
enum class Operation { Display, Text, Status, Help, Sensor, Ack, Unknown };
enum class ParseResult { Ignored, Addressed };
enum class Outcome { Success, Failure, Acknowledged, AckRejected, OutputError };

struct Command {
    Operation operation{Operation::Unknown};
    char *argument{};
    bool local{};
    const char *error{};
};

// Command argument pointers refer to the modified input buffer.
ParseResult parse(char *text, const char *deviceId, Command &command);
bool validId(const char *id);

class Capabilities {
public:
    virtual ~Capabilities() = default;
    virtual bool display(JsonObjectConst screen, const char *&error);
    virtual bool text(const char *message, const char *&error);
    virtual bool sensor(const char *name, JsonDocument &reading, const char *&error);
    virtual bool status(JsonDocument &state, const char *&error) = 0;
    virtual bool acknowledge(const char *eventId, const char *&error);
};

// Produces /wa /ww.esp.results (or local /ww.esp.results) after execution.
// Ack commands never produce results, including when rejected.
Outcome execute(const Command &command, const char *deviceId, Capabilities &capabilities,
                char *output, size_t capacity, const char *&error);
bool expandTask(char *output, size_t capacity, const char *task, const char *deviceId,
                const char *ip, const char *settingsUrl, const char *&error);
}
