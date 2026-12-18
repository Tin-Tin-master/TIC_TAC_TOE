#ifndef SERVER_H
#define SERVER_H

#include "game_logic.h"
#include "net_io.h"

#define MAX_ROOMS 10
#define MAX_CLIENTS (MAX_ROOMS * 2)

typedef struct {
    NetPeer net;
    int room_id;
    char role;
} ClientConnection;

#endif
