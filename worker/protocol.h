#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stddef.h>
#include <stdint.h>

#define LINE_CAP 4096
#define ID_CAP 64
#define OUTPUT_CAP (16u * 1024u * 1024u)

int receive_line(int fd, char *line, size_t cap);
int send_text(int fd, const char *text);
int send_bytes(int fd, const void *data, size_t len);
int read_bytes(int fd, void *data, size_t len);
int parse_uint(const char *text, uint64_t max, uint64_t *out);
int connect_host(const char *host, const char *port);

#endif
