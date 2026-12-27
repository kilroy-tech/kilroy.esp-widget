#pragma once

#include <stddef.h>

template <typename Emit>
bool wrapWords(const char *text, size_t columns, Emit emit) {
    if (!text || columns == 0) return false;
    while (*text) {
        const char *end = text;
        const char *space = nullptr;
        while (*end && *end != '\n' && *end != '\r' &&
               static_cast<size_t>(end - text) < columns) {
            if (*end == ' ' || *end == '\t') space = end;
            ++end;
        }
        if (*end && *end != '\n' && *end != '\r' &&
            *end != ' ' && *end != '\t' && space) end = space;
        emit(text, static_cast<size_t>(end - text));
        text = end;
        if (*text == '\r' || *text == '\n') {
            if (*text++ == '\r' && *text == '\n') ++text;
        } else {
            while (*text == ' ' || *text == '\t') ++text;
        }
    }
    return true;
}
