#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>

#define APP_VERSION "1.0.1"
#define DEFAULT_IP "127.0.0.1"
#define DEFAULT_PORT 53133
#define MIN_BOARD_SIZE 3
#define MAX_BOARD_SIZE 32
#define MAX_BOARD_CELLS (MAX_BOARD_SIZE * MAX_BOARD_SIZE)
#define MAX_PROTOCOL_LINE (MAX_BOARD_CELLS + 128)

/* Հրամանի անունը չի պարունակում '\n'։ Այն ավելացնում է միայն net_queuef()-ը։ */
#define CMD_CONFIG "CONFIG"
#define CMD_MOVE "MOVE"
#define CMD_REMATCH "REMATCH"
#define CMD_QUIT "QUIT"
#define MSG_WELCOME "WELCOME"
#define MSG_SETTINGS "SETTINGS"
#define MSG_CONFIGURED "CONFIGURED"
#define MSG_WAIT "WAIT"
#define MSG_START "START"
#define MSG_STATE "STATE"
#define MSG_END "END"
#define MSG_ERROR "ERROR"

/* Ստուգվում է նաև բառի սահմանը. օրինակ՝ MOVEMENT-ը MOVE հրաման չէ։ */
const char *protocol_arguments(const char *line, const char *keyword);
bool protocol_parse_ints(const char *text, int *values, size_t count);
bool protocol_valid_rules(int n, int k);

#endif
