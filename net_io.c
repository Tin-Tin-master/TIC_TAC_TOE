#define _POSIX_C_SOURCE 200809L
#include "net_io.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

void net_init(NetPeer *peer, int fd) {
    memset(peer, 0, sizeof(*peer));
    peer->fd = fd;
}

bool net_set_nonblocking(int fd) {
    int flags = fcntl(fd, F_GETFL, 0);
    return flags != -1 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) != -1;
}

bool net_has_output(const NetPeer *peer) {
    return peer->output_begin < peer->output_end;
}

bool net_queuef(NetPeer *peer, const char *format, ...) {
    if (peer->fd < 0 || peer->failed) return false;
    char line[MAX_PROTOCOL_LINE + 2];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(line, sizeof(line), format, arguments);
    va_end(arguments);
    if (length < 0 || length > MAX_PROTOCOL_LINE ||
        memchr(line, '\n', (size_t)length) || memchr(line, '\r', (size_t)length) ||
        memchr(line, '\0', (size_t)length)) {
        peer->failed = true;
        return false;
    }
    size_t pending = peer->output_end - peer->output_begin;
    size_t needed = (size_t)length + 1;
    if (pending + needed > sizeof(peer->output)) {
        /* Դանդաղ client-ը չի կարող անսահման հիշողություն զբաղեցնել։ */
        peer->failed = true;
        return false;
    }
    if (peer->output_end + needed > sizeof(peer->output)) {
        memmove(peer->output, peer->output + peer->output_begin, pending);
        peer->output_begin = 0;
        peer->output_end = pending;
    }
    memcpy(peer->output + peer->output_end, line, (size_t)length);
    peer->output_end += (size_t)length;
    peer->output[peer->output_end++] = '\n';
    return true;
}

bool net_flush(NetPeer *peer) {
    while (net_has_output(peer)) {
        ssize_t sent = send(peer->fd, peer->output + peer->output_begin,
                            peer->output_end - peer->output_begin, 0);
        if (sent > 0) {
            peer->output_begin += (size_t)sent;
        } else if (sent < 0 && errno == EINTR) {
            continue;
        } else if (sent < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
            return true; /* Չուղարկված մասը պահվում է մինչև հաջորդ POLLOUT-ը։ */
        } else {
            peer->failed = true;
            return false;
        }
    }
    peer->output_begin = peer->output_end = 0;
    return true;
}

ssize_t net_receive(NetPeer *peer) {
    if (peer->input_length == sizeof(peer->input)) return -1;
    ssize_t received;
    do {
        received = recv(peer->fd, peer->input + peer->input_length,
                        sizeof(peer->input) - peer->input_length, 0);
    } while (received < 0 && errno == EINTR);
    if (received > 0) peer->input_length += (size_t)received;
    if (received < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) return -2;
    return received;
}

int net_next_line(NetPeer *peer, char *line, size_t capacity) {
    /* TCP-ի մեկ recv()-ը կարող է բերել կես տող կամ մի քանի տող։ */
    char *newline = memchr(peer->input, '\n', peer->input_length);
    if (!newline) return peer->input_length > MAX_PROTOCOL_LINE + 1 ? -1 : 0;
    size_t raw_length = (size_t)(newline - peer->input);
    size_t length = raw_length;
    if (length > 0 && peer->input[length - 1] == '\r') --length;
    if (length > MAX_PROTOCOL_LINE || length >= capacity ||
        memchr(peer->input, '\0', length) || memchr(peer->input, '\r', length))
        return -1;
    memcpy(line, peer->input, length);
    line[length] = '\0';
    size_t consumed = raw_length + 1;
    peer->input_length -= consumed;
    memmove(peer->input, peer->input + consumed, peer->input_length);
    return 1;
}

int net_connect_ipv4(const char *ip, int port) {
    struct sockaddr_in address = {0};
    address.sin_family = AF_INET;
    address.sin_port = htons((unsigned short)port);
    if (inet_pton(AF_INET, ip, &address.sin_addr) != 1) {
        errno = EINVAL;
        return -1;
    }
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    if (!net_set_nonblocking(fd)) goto fail;
    if (connect(fd, (struct sockaddr *)&address, sizeof(address)) == 0) return fd;
    if (errno != EINPROGRESS) goto fail;
    struct pollfd event = {.fd = fd, .events = POLLOUT};
    int ready;
    do { ready = poll(&event, 1, 5000); } while (ready < 0 && errno == EINTR);
    if (ready <= 0) {
        if (ready == 0) errno = ETIMEDOUT;
        goto fail;
    }
    int error = 0;
    socklen_t size = sizeof(error);
    if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &error, &size) < 0) goto fail;
    if (error != 0) { errno = error; goto fail; }
    return fd;
fail: {
    int saved_errno = errno;
    close(fd);
    errno = saved_errno;
    return -1;
}
}
