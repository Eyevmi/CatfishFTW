#include "protocol.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

struct verb {
    const char *cli, *wire;
    int fetch;
};

static const struct verb verbs[] = {
    {"submit", NULL, 0}, {"status", "STATUS", 0},
    {"cancel", "CANCEL", 0}, {"fetch", "FETCH", 1}
};

static int diag(int rc, const char *s)
{
    fprintf(stderr, "%s\n", s);
    return rc;
}

static const struct verb *pick(const char *s)
{
    for (size_t i = 0; i < sizeof verbs / sizeof *verbs; ++i)
        if (strcmp(s, verbs[i].cli) == 0) return verbs + i;
    return NULL;
}

static int submission(char *line, int ac, char **av)
{
    uint64_t ttl, rank = 0;
    const char *cmd = av[4];

    if (ac != 6 && ac != 7) return -1;
    if (!*cmd || strpbrk(cmd, "\r\n")) return -1;
    if (!parse_uint(av[5], INT_MAX, &ttl) || !ttl) return -1;
    if (ac == 7 && !parse_uint(av[6], 9, &rank)) return -1;
    return snprintf(line, LINE_CAP, "SUBMIT %u %u %s\n",
                    (unsigned)ttl, (unsigned)rank, cmd);
}

static int request(char *line, const struct verb *v, int ac, char **av)
{
    if (!v->wire) return submission(line, ac, av);
    const char *key = av[4];
    if (ac != 5 || !*key || strlen(key) >= ID_CAP || strpbrk(key, " \t\r\n"))
        return -1;
    return snprintf(line, LINE_CAP, "%s %s\n", v->wire, key);
}

static int drain(int fd, uint64_t left)
{
    char buf[8192];
    for (; left; ) {
        size_t n = left < sizeof buf ? (size_t)left : sizeof buf;
        if (read_bytes(fd, buf, n) != 0) return diag(3, "Incomplete output");
        if (fwrite(buf, 1, n, stdout) != n) return diag(1, "Cannot write output");
        left -= n;
    }
    return fflush(stdout) == 0 ? 0 : diag(1, "Cannot write output");
}

static int exchange(int fd, const char *line, int raw)
{
    char ans[LINE_CAP];
    uint64_t left;
    if (send_text(fd, line) != 0 || receive_line(fd, ans, sizeof ans) != 1)
        return diag(3, "Connection lost or incomplete reply");
    if (strncmp(ans, "ERR ", 4) == 0)
        return diag(strcmp(ans + 4, "UNKNOWN") == 0 ? 2 : 1, ans + 4);
    if (!raw) return puts(ans) == EOF || fflush(stdout) != 0 ? 1 : 0;
    if (strncmp(ans, "DATA ", 5) || !parse_uint(ans + 5, OUTPUT_CAP, &left))
        return diag(3, "Invalid fetch reply");
    return drain(fd, left);
}

int main(int ac, char **av)
{
    char line[LINE_CAP];
    uint64_t port;
    if (ac < 5 || !parse_uint(av[2], 65535, &port) || !port)
        return diag(1, "Usage: client HOST PORT submit COMMAND TIMEOUT [PRIORITY] | status ID | cancel ID | fetch ID");

    const struct verb *v = pick(av[3]);
    int n = v ? request(line, v, ac, av) : -1;
    if (n < 0)
        return diag(1, v && !v->wire ? "Expected one command line, a positive timeout, and priority 0–9"
                                    : "Expected status, cancel or fetch followed by a job ID");
    if ((size_t)n >= sizeof line) return diag(1, "Request is too long");

    int fd = connect_host(av[1], av[2]);
    if (fd < 0) return diag(3, "Cannot connect to server");
    int rc = exchange(fd, line, v->fetch);
    close(fd);
    return rc;
}
