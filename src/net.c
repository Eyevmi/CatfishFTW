#define _POSIX_C_SOURCE 200809L
#include "protocol.h"
#include <netdb.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <sys/socket.h>

int receive_line(int client, char *line, size_t capacity)
{
    size_t used = 0;
    for (;;) {
        char ch;
        ssize_t count = recv(client, &ch, 1, 0);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return (int)count;

        if (ch == '\n' && used < capacity) {
            line[used] = '\0';
            return 1;
        }
        if (ch == '\0' || used + 1 >= capacity) {
            errno = ch == '\0' ? EINVAL : EMSGSIZE;
            return -1;
        }
        line[used++] = ch;
    }
}

int send_bytes(int client, const void *data, size_t left)
{
    const char *text = data;
    while (left > 0) {
        ssize_t count = send(client, text, left, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR)
            continue;
        if (count <= 0)
            return -1;
        text += count;
        left -= (size_t)count;
    }
    return 0;
}
int send_text(int fd, const char *text)
{
    return send_bytes(fd, text, strlen(text));
}

int read_bytes(int fd, void *data, size_t len)
{
    char *p = data;
    while (len > 0) {
        ssize_t n = recv(fd, p, len, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return -1;
        p += n;
        len -= (size_t)n;
    }
    return 0;
}

int parse_uint(const char *s, uint64_t max, uint64_t *out)
{
    uint64_t n = 0;
    if (!s || !*s) return 0;
    for (; *s; ++s) {
        if (*s < '0' || *s > '9') return 0;
        unsigned d = (unsigned)(*s - '0');
        if (d > max || n > (max - d) / 10) return 0;
        n = 10 * n + d;
    }
    *out = n;
    return 1;
}

int connect_host(const char *host, const char *port)
{
    struct addrinfo hints = {0}, *list;
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(host, port, &hints, &list) != 0) return -1;

    int fd = -1;
    for (struct addrinfo *it = list; it; it = it->ai_next) {
        fd = socket(it->ai_family, it->ai_socktype, it->ai_protocol);
        if (fd < 0) continue;
        if (connect(fd, it->ai_addr, it->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(list);
    return fd;
}
