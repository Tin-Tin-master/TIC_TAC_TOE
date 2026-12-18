#ifndef NET_IO_H
#define NET_IO_H

#include "protocol.h"

#include <stdbool.h>
#include <stddef.h>
#include <sys/types.h>

#define NET_INPUT_CAPACITY 4096
#define NET_OUTPUT_CAPACITY 65536

typedef struct {
    int fd;
    char input[NET_INPUT_CAPACITY];
    size_t input_length;
    char output[NET_OUTPUT_CAPACITY];
    size_t output_begin;
    size_t output_end;
    bool failed;
} NetPeer;

void net_init(NetPeer *peer, int fd);
bool net_set_nonblocking(int fd);
/* Հաղորդագրությունն առանց '\n'-ի ավելացնում է ելքային հերթին։ */
bool net_queuef(NetPeer *peer, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
bool net_flush(NetPeer *peer);
bool net_has_output(const NetPeer *peer);
/* >0՝ ստացված բայթեր, 0՝ կապը փակվել է, -1՝ սխալ, -2՝ դեռ տվյալ չկա։ */
ssize_t net_receive(NetPeer *peer);
/* 1՝ ամբողջական տող, 0՝ սպասում ենք շարունակությանը, -1՝ սխալ տող։ */
int net_next_line(NetPeer *peer, char *line, size_t capacity);
int net_connect_ipv4(const char *ip, int port);

#endif
