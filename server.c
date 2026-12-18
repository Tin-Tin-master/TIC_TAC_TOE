#define _POSIX_C_SOURCE 200809L
#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static ClientConnection clients[MAX_CLIENTS];
static GameRoom *rooms[MAX_ROOMS];
static volatile sig_atomic_t stopping;

static void stop_server(int signal_number) {
    (void)signal_number;
    stopping = 1;
}

static ClientConnection *client_by_fd(int fd) {
    if (fd < 0) return NULL;
    for (int i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].net.fd == fd) return &clients[i];
    return NULL;
}

static void broadcastf(GameRoom *room, const char *format, ...) {
    char message[MAX_PROTOCOL_LINE + 1];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(message, sizeof(message), format, arguments);
    va_end(arguments);
    int descriptors[2] = {room->fd_x, room->fd_o};
    for (int i = 0; i < 2; ++i) {
        ClientConnection *client = client_by_fd(descriptors[i]);
        if (!client) continue;
        if (length < 0 || (size_t)length >= sizeof(message))
            client->net.failed = true;
        else
            (void)net_queuef(&client->net, "%s", message);
    }
}

static void send_state(GameRoom *room) {
    broadcastf(room, "%s %s %c", MSG_STATE, room->game->board,
               room->game->game_over ? '-' : room->game->current_turn);
}

static void maybe_start(GameRoom *room) {
    /* CONFIG-ը կարող է հասնել երկրորդ միացումից առաջ կամ հետո։ */
    if (room->active || room->fd_x < 0 || room->fd_o < 0 ||
        !room->game->configured) return;
    room->active = true;
    broadcastf(room, "%s", MSG_START);
    send_state(room);
}

static GameRoom *available_room(void) {
    /* Նախ լրացնում ենք արդեն սպասող խաղացողի սենյակը։ */
    for (int i = 0; i < MAX_ROOMS; ++i)
        if (rooms[i]->fd_x >= 0 && rooms[i]->fd_o < 0) return rooms[i];
    for (int i = 0; i < MAX_ROOMS; ++i)
        if (rooms[i]->fd_x < 0 && rooms[i]->fd_o < 0) return rooms[i];
    return NULL;
}

static void disconnect_client(ClientConnection *client) {
    int fd = client->net.fd;
    if (fd < 0) return;
    int room_id = client->room_id;
    printf("Disconnected fd=%d room=%d\n", fd, room_id);
    close(fd);
    net_init(&client->net, -1);
    client->room_id = -1;
    client->role = '-';
    if (room_id < 0 || room_id >= MAX_ROOMS) return;

    GameRoom *room = rooms[room_id];
    /* Հին կապը իրավունք չունի մաքրել արդեն ուրիշներին պատկանող սենյակը։ */
    if (room->fd_x != fd && room->fd_o != fd) return;
    int opponent_fd = room->fd_x == fd ? room->fd_o : room->fd_x;
    ClientConnection *opponent = client_by_fd(opponent_fd);
    reset_room(room);
    if (!opponent || opponent->net.failed || opponent->room_id != room_id) return;

    /* Մնացած խաղացողը դառնում է նոր զույգի X-ը և կրկին հաստատում է CONFIG-ը։ */
    room->fd_x = opponent_fd;
    opponent->role = 'X';
    (void)net_queuef(&opponent->net, "%s OPPONENT_LEFT", MSG_END);
    (void)net_queuef(&opponent->net, "%s X", MSG_WELCOME);
    (void)net_queuef(&opponent->net, "%s %d %d", MSG_SETTINGS,
                     room->game->n, room->game->k);
    (void)net_queuef(&opponent->net, "%s", MSG_WAIT);
}

static void handle_command(ClientConnection *client, const char *line) {
    if (line[0] == '\0') return;
    if (client->room_id < 0 || client->room_id >= MAX_ROOMS) {
        client->net.failed = true;
        return;
    }
    GameRoom *room = rooms[client->room_id];
    GameState *game = room->game;
    bool owns_slot = (client->role == 'X' && room->fd_x == client->net.fd) ||
                     (client->role == 'O' && room->fd_o == client->net.fd);
    if (!owns_slot) { client->net.failed = true; return; }

    const char *arguments = protocol_arguments(line, CMD_CONFIG);
    if (arguments) {
        int values[2];
        if (client->role != 'X') {
            (void)net_queuef(&client->net, "ERROR NOT CONFIGURATOR");
        } else if (room->active) {
            (void)net_queuef(&client->net, "ERROR GAME ALREADY STARTED");
        } else if (!protocol_parse_ints(arguments, values, 2) ||
                   !protocol_valid_rules(values[0], values[1])) {
            (void)net_queuef(&client->net, "ERROR INVALID CONFIG");
        } else {
            GameState *replacement = create_game(values[0], values[1]);
            if (!replacement) {
                (void)net_queuef(&client->net, "ERROR OUT OF MEMORY");
                return;
            }
            /* Նախ ստեղծում ենք նորը, հետո միայն ազատում գործող դաշտը։ */
            replacement->configured = true;
            room->game = replacement;
            free_game(game);
            broadcastf(room, "%s %d %d", MSG_CONFIGURED, values[0], values[1]);
            maybe_start(room);
        }
        return;
    }

    arguments = protocol_arguments(line, CMD_MOVE);
    if (arguments) {
        int index;
        if (!protocol_parse_ints(arguments, &index, 1)) {
            (void)net_queuef(&client->net, "ERROR INVALID MOVE");
        } else if (!room->active || !game->configured) {
            (void)net_queuef(&client->net, "ERROR NOT STARTED");
        } else if (game->game_over) {
            (void)net_queuef(&client->net, "ERROR GAME OVER");
        } else if (game->current_turn != client->role) {
            (void)net_queuef(&client->net, "ERROR NOT YOUR TURN");
        } else if (index < 0 || index >= game->n * game->n) {
            (void)net_queuef(&client->net, "ERROR INVALID MOVE");
        } else if (game->board[index] != '.') {
            (void)net_queuef(&client->net, "ERROR OCCUPIED");
        } else if (make_move(game, index, client->role)) {
            (void)net_queuef(&client->net, "OK MOVE");
            /* Server-ն է դաշտի միակ աղբյուրը. երկու կողմն էլ ստանում են նույն STATE-ը։ */
            send_state(room);
            if (game->game_over) {
                if (game->winner == '-') broadcastf(room, "%s DRAW", MSG_END);
                else broadcastf(room, "%s WIN %c", MSG_END, game->winner);
            }
        } else {
            (void)net_queuef(&client->net, "ERROR INVALID MOVE");
        }
        return;
    }

    arguments = protocol_arguments(line, CMD_REMATCH);
    if (arguments) {
        if (*arguments != '\0') {
            (void)net_queuef(&client->net, "ERROR INVALID COMMAND");
        } else if (!room->active || !game->game_over) {
            (void)net_queuef(&client->net, "ERROR REMATCH NOT AVAILABLE");
        } else {
            bool *requested = client->role == 'X' ? &room->rematch_x : &room->rematch_o;
            if (*requested) {
                (void)net_queuef(&client->net, "REMATCH WAIT");
                return;
            }
            *requested = true;
            if (room->rematch_x && room->rematch_o) {
                reset_game(game);
                room->rematch_x = room->rematch_o = false;
                broadcastf(room, "%s", MSG_START);
                send_state(room);
            } else {
                (void)net_queuef(&client->net, "REMATCH WAIT");
                int other_fd = client->role == 'X' ? room->fd_o : room->fd_x;
                ClientConnection *other = client_by_fd(other_fd);
                if (other) (void)net_queuef(&other->net, "REMATCH ASK");
            }
        }
        return;
    }

    if (strcmp(line, CMD_QUIT) == 0) client->net.failed = true;
    else (void)net_queuef(&client->net, "ERROR UNKNOWN COMMAND");
}

static void accept_clients(int listener) {
    /* Սահմանափակ քանակով accept, որպեսզի առկա խաղերն էլ սպասարկվեն։ */
    for (int attempt = 0; attempt < MAX_CLIENTS; ++attempt) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0) {
            if (errno == EINTR) { --attempt; continue; }
            if (errno != EAGAIN && errno != EWOULDBLOCK) perror("accept");
            return;
        }
        if (!net_set_nonblocking(fd)) { close(fd); continue; }
        GameRoom *room = available_room();
        ClientConnection *slot = NULL;
        for (int i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].net.fd < 0) { slot = &clients[i]; break; }
        if (!room || !slot) {
            /* Մերժված կապի ծանուցումը best-effort է. խաղային հերթ չի հատկացվում։ */
            const char message[] = "ERROR SERVER FULL\n";
            (void)send(fd, message, sizeof(message) - 1, 0);
            close(fd);
            continue;
        }
        net_init(&slot->net, fd);
        slot->room_id = room->room_id;
        slot->role = room->fd_x < 0 ? 'X' : 'O';
        if (slot->role == 'X') room->fd_x = fd;
        else room->fd_o = fd;
        (void)net_queuef(&slot->net, "%s %c", MSG_WELCOME, slot->role);
        (void)net_queuef(&slot->net, "%s %d %d", MSG_SETTINGS, room->game->n, room->game->k);
        if (room->fd_o < 0 || !room->game->configured)
            broadcastf(room, "%s", MSG_WAIT);
        maybe_start(room);
        printf("Connected fd=%d room=%d role=%c\n", fd, room->room_id, slot->role);
    }
}

static void read_commands(ClientConnection *client) {
    /* Յուրաքանչյուր poll շրջանի համար սահմանափակում ենք ընթերցման աշխատանքը։ */
    for (int batch = 0; batch < 16; ++batch) {
        ssize_t count = net_receive(&client->net);
        if (count == -2) return;
        if (count <= 0) { client->net.failed = true; return; }
        char line[MAX_PROTOCOL_LINE + 1];
        int result;
        while ((result = net_next_line(&client->net, line, sizeof(line))) == 1) {
            handle_command(client, line);
            if (client->net.failed) return;
        }
        if (result < 0) { client->net.failed = true; return; }
    }
}

static void usage(const char *program) {
    printf("Usage: %s [--port 53133] [--bind 0.0.0.0]\n", program);
}

int main(int argc, char **argv) {
    int port = DEFAULT_PORT;
    const char *bind_ip = "0.0.0.0";
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--help") == 0) { usage(argv[0]); return 0; }
        if (strcmp(argv[i], "--version") == 0) { puts("Tic Tac Toe server " APP_VERSION); return 0; }
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            if (!protocol_parse_ints(argv[++i], &port, 1) || port < 1 || port > 65535) {
                fprintf(stderr, "Invalid port.\n"); return 1;
            }
        } else if (strcmp(argv[i], "--bind") == 0 && i + 1 < argc) {
            bind_ip = argv[++i];
        } else { usage(argv[0]); return 1; }
    }
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, bind_ip, &address.sin_addr) != 1) {
        fprintf(stderr, "Invalid bind IPv4 address.\n"); return 1;
    }
    (void)signal(SIGPIPE, SIG_IGN);
    struct sigaction action = {0};
    action.sa_handler = stop_server;
    sigemptyset(&action.sa_mask);
    (void)sigaction(SIGINT, &action, NULL);
    (void)sigaction(SIGTERM, &action, NULL);
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0) { perror("socket"); return 1; }
    int reuse = 1;
    if (setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0 ||
        !net_set_nonblocking(listener) ||
        bind(listener, (struct sockaddr *)&address, sizeof(address)) < 0 ||
        listen(listener, MAX_CLIENTS) < 0) {
        perror("server setup"); close(listener); return 1;
    }
    int exit_code = 0;
    for (int i = 0; i < MAX_CLIENTS; ++i) {
        net_init(&clients[i].net, -1);
        clients[i].room_id = -1;
        clients[i].role = '-';
    }
    for (int i = 0; i < MAX_ROOMS; ++i) {
        rooms[i] = create_room(i);
        if (!rooms[i]) { fprintf(stderr, "Out of memory.\n"); exit_code = 1; goto cleanup; }
    }
    (void)setvbuf(stdout, NULL, _IOLBF, 0);
    printf("Tic Tac Toe server v%s listening on %s:%d (%d rooms)\n", APP_VERSION, bind_ip, port, MAX_ROOMS);

    while (!stopping) {
        for (int i = 0; i < MAX_CLIENTS; ++i)
            if (clients[i].net.failed) disconnect_client(&clients[i]);
        struct pollfd events[MAX_CLIENTS + 1];
        int indices[MAX_CLIENTS + 1];
        nfds_t count = 1;
        events[0] = (struct pollfd){.fd = listener, .events = POLLIN};
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (clients[i].net.fd < 0) continue;
            indices[count] = i;
            events[count++] = (struct pollfd){.fd = clients[i].net.fd,
                .events = (short)(POLLIN | (net_has_output(&clients[i].net) ? POLLOUT : 0))};
        }
        /* Մի thread-ը սպասարկում է բոլոր կապերը. writable ենք սպասում միայն հերթի առկայությամբ։ */
        int ready = poll(events, count, 1000);
        if (ready < 0) {
            if (errno == EINTR) continue;
            perror("poll"); exit_code = 1; break;
        }
        for (nfds_t i = 1; i < count; ++i) {
            ClientConnection *client = &clients[indices[i]];
            if (events[i].revents & POLLIN) read_commands(client);
            if (events[i].revents & (POLLERR | POLLNVAL | POLLHUP)) client->net.failed = true;
            if (!client->net.failed && net_has_output(&client->net))
                (void)net_flush(&client->net);
            if (client->net.failed) disconnect_client(client);
        }
        if (events[0].revents & POLLIN) accept_clients(listener);
    }
cleanup:
    for (int i = 0; i < MAX_CLIENTS; ++i)
        if (clients[i].net.fd >= 0) close(clients[i].net.fd);
    for (int i = 0; i < MAX_ROOMS; ++i) free_room(rooms[i]);
    close(listener);
    return exit_code;
}
