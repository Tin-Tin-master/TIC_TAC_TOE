#include "protocol.h"

#include <errno.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static bool is_space(char ch) {
    return ch == ' ' || ch == '\t';
}

const char *protocol_arguments(const char *line, const char *keyword) {
    size_t length = strlen(keyword);
    if (strncmp(line, keyword, length) != 0) return NULL;
    if (line[length] != '\0' && !is_space(line[length])) return NULL;
    line += length;
    while (is_space(*line)) ++line;
    return line;
}

bool protocol_parse_ints(const char *text, int *values, size_t count) {
    if (!text || !values) return false;
    for (size_t i = 0; i < count; ++i) {
        while (is_space(*text)) ++text;
        /* strtol()-ի արդյունքը int դարձնելուց առաջ ստուգում ենք սահմանները։ */
        if (*text == '\0') return false;
        const char *digits = text;
        if (*digits == '+' || *digits == '-') ++digits;
        if (*digits < '0' || *digits > '9') return false;
        errno = 0;
        char *end;
        long value = strtol(text, &end, 10);
        if (end == text || errno == ERANGE || value < INT_MIN || value > INT_MAX)
            return false;
        if (*end != '\0' && !is_space(*end)) return false;
        values[i] = (int)value;
        text = end;
    }
    while (is_space(*text)) ++text;
    return *text == '\0'; /* Ավելորդ պարամետրերը նույնպես սխալ են։ */
}

bool protocol_valid_rules(int n, int k) {
    return n >= MIN_BOARD_SIZE && n <= MAX_BOARD_SIZE &&
           k >= MIN_BOARD_SIZE && k <= n;
}
