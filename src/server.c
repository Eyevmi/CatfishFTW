#define _POSIX_C_SOURCE 200809L
#include "net.h"
#include "protocol.h"
#include "recovery.h"

#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <sys/time.h>

static job_store_t jobs;
static pthread_mutex_t gate = PTHREAD_MUTEX_INITIALIZER;
static atomic_int clients;
static const char *prefix = "CAT";
static const char *journal = "jobs.log";

static FILE *events;

static void event(const char *format, ...)
{
    va_list args;
    flockfile(events);
    fprintf(events, "time=%jd ", (intmax_t)time(NULL));
    va_start(args, format);
    vfprintf(events, format, args);
    va_end(args);
    funlockfile(events);
}

static char *word(char **rest)
{
    char *s = *rest;
    if (!s || !*s) return NULL;
    char *p = strchr(s, ' ');
    if (p) *p++ = '\0';
    *rest = p;
    return s;
}

static int id_format(char *dst, uint64_t n)
{
    return snprintf(dst, ID_CAP, "%s-%" PRIu64, prefix, n);
}

static int id_parse(const char *id, uint64_t *n)
{
    size_t k = strlen(prefix);
    return id && !strncmp(id, prefix, k) && id[k] == '-' &&
           parse_uint(id + k + 1, UINT64_MAX, n) && *n > 0;
}

static void error_reply(int fd, const char *msg)
{
    char line[96];
    snprintf(line, sizeof line, "ERR %s\n", msg);
    send_text(fd, line);
}

static void submit(int fd, char *rest)
{
    uint64_t ttl, rank, seq;
    if (!parse_uint(word(&rest), INT_MAX, &ttl) || !ttl ||
        !parse_uint(word(&rest), 9, &rank) || !rest || !*rest ||
        strpbrk(rest, "\r\n") || strlen(rest) > LINE_CAP - 160) {
        error_reply(fd, "BAD_REQUEST");
        return;
    }
    pthread_mutex_lock(&gate);
    int rc = job_submit(&jobs, rest, (int)ttl, (int)rank, &seq);
    pthread_mutex_unlock(&gate);

    if (rc != 0) {
        error_reply(fd, "SUBMIT_FAILED");
        return;
    }
    char line[ID_CAP + 2];
    int n = id_format(line, seq);
    line[n] = '\n';
    line[n + 1] = '\0';
    send_text(fd, line);
    printf("SUBMIT %.*s\n", n, line);
    event("id=%.*s event=submitted\n", n, line);
}

static const char *cancel(int fd, const char *id, uint64_t seq)
{
    bool stop;
    int peer;
    char line[96];
    if (job_cancel(&jobs, seq, &stop, &peer) != 0) return "CANCEL_FAILED";
    if (stop) {
        snprintf(line, sizeof line, "STOP %s\n", id);
        if (peer < 0 || send_text(peer, line) != 0) {
            if (peer >= 0) shutdown(peer, SHUT_RDWR);
            return "WORKER_UNAVAILABLE";
        }
    }
    snprintf(line, sizeof line, "%s %s\n", id,
             stop ? "CANCEL_REQUESTED" : "CANCELLED");
    send_text(fd, line);
    return NULL;
}

static const char *fetch(int fd, uint64_t seq, job_state_t state)
{
    void *buf = NULL;
    size_t len = 0;
    if (recovery_load_output(seq, &buf, &len) != 0 && state != JOB_CANCELLED)
        return "OUTPUT_UNAVAILABLE";

    char line[48];
    snprintf(line, sizeof line, "DATA %zu\n", len);
    if (send_text(fd, line) == 0 && len) send_bytes(fd, buf, len);
    free(buf);
    return NULL;
}

static void job_request(int fd, const char *op, const char *id)
{
    uint64_t seq;
    job_state_t state;
    char note[64], line[160], key[ID_CAP];
    const char *err = NULL;
    if (!id_parse(id, &seq)) {
        error_reply(fd, "UNKNOWN");
        return;
    }
    id_format(key, seq);
    if (strcmp(op, "CANCEL") == 0) {
        pthread_mutex_lock(&gate);
        if (job_get_status(&jobs, seq, &state, note, sizeof note) != 0)
            err = "UNKNOWN";
        else if (state == JOB_QUEUED || state == JOB_RUNNING)
            err = cancel(fd, key, seq);
        else
            err = "ALREADY_FINISHED";
        pthread_mutex_unlock(&gate);
    } else if (job_get_status(&jobs, seq, &state, note, sizeof note) != 0) {
        err = "UNKNOWN";
    } else if (strcmp(op, "STATUS") == 0) {
        const char *tag = state == JOB_QUEUED ? "QUEUED" :
                          state == JOB_RUNNING ? "RUNNING" : note;
        snprintf(line, sizeof line, "%s %s\n", key, tag);
        send_text(fd, line);
    } else if (state == JOB_QUEUED || state == JOB_RUNNING) {
        err = "NOT_FINISHED";
    } else {
        err = fetch(fd, seq, state);
    }
    if (err) error_reply(fd, err);
}

static int owns_attempt(uint64_t seq, int worker, uint32_t attempt)
{
    for (size_t i = 0; i < jobs.job_count; ++i) {
        job_t *j = &jobs.jobs[i];
        if (j->seq_num == seq)
            return j->state == JOB_RUNNING && j->assigned_worker_id == worker &&
                   j->attempt == attempt;
    }
    return 0;
}

static int result(int fd, int worker, char *tail)
{
    const char *id = word(&tail);
    const char *turn = word(&tail), *tag = word(&tail), *raw = word(&tail);
    uint64_t seq, attempt, code, len;
    char note[64];
    job_state_t state = JOB_KILLED;

    if (!id_parse(id, &seq) || !parse_uint(turn, UINT32_MAX, &attempt) ||
        !attempt || !tag || !parse_uint(raw, 255, &code) ||
        !parse_uint(tail, OUTPUT_CAP, &len)) return -1;
    if (strcmp(tag, "DONE") == 0) {
        state = JOB_DONE;
        snprintf(note, sizeof note, "DONE %u", (unsigned)code);
    } else if (strcmp(tag, "SIGNAL") == 0 && code) {
        snprintf(note, sizeof note, "KILLED SIGNAL %u", (unsigned)code);
    } else if (strcmp(tag, "TIMEOUT") == 0 && !code) {
        strcpy(note, "KILLED TIMEOUT");
    } else if (strcmp(tag, "CANCELLED") == 0 && !code) {
        state = JOB_CANCELLED;
        strcpy(note, "CANCELLED");
    } else {
        return -1;
    }

    void *buf = len ? malloc((size_t)len) : NULL;
    if ((len && !buf) || read_bytes(fd, buf, (size_t)len) != 0) {
        free(buf);
        return -1;
    }

    const char *reply = NULL;
    /* Write output before publishing a finished status. */
    pthread_mutex_lock(&gate);
    if (!owns_attempt(seq, worker, (uint32_t)attempt)) {
        reply = "ERR STALE\n";
    } else if (recovery_save_output(seq, buf, (size_t)len) == 0 &&
               job_complete(&jobs, seq, worker, (uint32_t)attempt,
                            state, (int)code, note) == 0) {
        event("id=%s event=result_saved\n", id);
        reply = "OK\n";
    }
    pthread_mutex_unlock(&gate);
    free(buf);
    return reply ? send_text(fd, reply) : -1;
}

static int wait_ack(int fd, const char *id, uint32_t attempt)
{
    char got[96], expected[96];
    struct timeval limit = {2, 0}, none = {0, 0};
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit) != 0)
        return -1;
    snprintf(expected, sizeof expected, "OK %s %" PRIu32, id, attempt);
    int n = receive_line(fd, got, sizeof got);
    int saved = errno;
    if (setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &none, sizeof none) != 0)
        return -1;
    if (n == 1 && strcmp(got, expected) == 0) return 0;
    if (n < 0 && (saved == EAGAIN || saved == EWOULDBLOCK)) return 1;
    return -1;
}

static int pull(int fd, int worker)
{
    job_t j;
    int peer;
    event("worker=%d event=pull_received\n", worker);

    /* Serialize socket writes with CANCEL, not the wait for an ACK. */
    pthread_mutex_lock(&gate);
    int rc = job_dispatch_to(&jobs, worker, &j, &peer);
    if (rc == ERR_NOT_FOUND || rc == ERR_NO_WORKERS) {
        rc = send_text(fd, "NO_JOB\n");
        pthread_mutex_unlock(&gate);
        return rc;
    }
    if (rc != 0) {
        pthread_mutex_unlock(&gate);
        error_reply(fd, "DISPATCH_FAILED");
        return -1;
    }
    char line[LINE_CAP], id[ID_CAP];
    id_format(id, j.seq_num);
    event("worker=%d id=%s attempt=%" PRIu32 " event=job_reserved\n",
            worker, id, j.attempt);
    int n = snprintf(line, sizeof line, "JOB %s %" PRIu32 " %d %s\n",
                     id, j.attempt, j.timeout_sec, j.command);
    free(j.command);
    rc = n < 0 || (size_t)n >= sizeof line ? -1 : send_text(peer, line);
    pthread_mutex_unlock(&gate);

    if (rc == 0) {
        event("worker=%d id=%s attempt=%" PRIu32 " event=job_sent\n",
                worker, id, j.attempt);
        rc = wait_ack(fd, id, j.attempt);
        event("worker=%d id=%s attempt=%" PRIu32 " event=%s\n",
                worker, id, j.attempt, rc == 0 ? "ack_received" :
                rc == 1 ? "ack_timeout" : "ack_missing_or_invalid");
    } else {
        event("worker=%d id=%s attempt=%" PRIu32 " event=send_failed\n",
                worker, id, j.attempt);
    }
    return rc;
}

static void worker_session(int fd, char *arg)
{
    uint64_t slots;
    if (!parse_uint(arg, 64, &slots) || !slots) {
        error_reply(fd, "BAD_SLOTS");
        return;
    }
    int worker;
    pthread_mutex_lock(&gate);
    int rc = worker_register(&jobs, fd, (int)slots, &worker);
    pthread_mutex_unlock(&gate);
    if (rc != 0) {
        error_reply(fd, "REGISTER_FAILED");
        return;
    }

    char line[LINE_CAP];
    if (send_text(fd, "OK\n") == 0) {
        while (receive_line(fd, line, sizeof line) == 1) {
            if (strcmp(line, "PULL") == 0) {
                if (pull(fd, worker) != 0) break;
                continue;
            }
            if (strncmp(line, "RESULT ", 7) || result(fd, worker, line + 7) != 0)
                break;
        }
    }
    pthread_mutex_lock(&gate);
    worker_disconnect(&jobs, worker);
    pthread_mutex_unlock(&gate);
    event("worker=%d event=disconnected\n", worker);
}

static void route_request(int fd, char *tail)
{
    const char *op = word(&tail);
    if (!op) {
        error_reply(fd, "BAD_REQUEST");
    } else if (strcmp(op, "SUBMIT") == 0) {
        submit(fd, tail);
    } else if (strcmp(op, "WORKER") == 0) {
        worker_session(fd, tail);
    } else if (strcmp(op, "STATUS") == 0 || strcmp(op, "CANCEL") == 0 ||
               strcmp(op, "FETCH") == 0) {
        job_request(fd, op, tail);
    } else {
        error_reply(fd, "BAD_REQUEST");
    }
}

static void *serve(void *arg)
{
    int fd = (int)(intptr_t)arg;
    struct timeval limit = {1, 0};
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    char request[LINE_CAP];
    if (receive_line(fd, request, sizeof request) == 1)
        route_request(fd, request);
    close(fd);
    atomic_fetch_sub(&clients, 1);
    return NULL;
}

static int listen_on(int port, bool lan)
{
    if (lan) return server_listen(port);
    int fd = socket(AF_INET, SOCK_STREAM, 0), yes = 1;
    if (fd < 0) return -1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes);
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((uint16_t)port);
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(fd, (struct sockaddr *)&addr, sizeof addr) < 0 || listen(fd, 64) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

int main(int argc, char **argv)
{
    uint64_t port = 5000;
    const char *env = getenv("CATFISH_TEAM");
    if (env) prefix = env;
    if (argc > 2 || (argc == 2 && (!parse_uint(argv[1], 65535, &port) || !port)) ||
        !*prefix || strlen(prefix) > 16 || strspn(prefix, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789") != strlen(prefix)) {
        fprintf(stderr, "Usage: CATFISH_TEAM=TEAM ./server [PORT]\n");
        return 1;
    }
    if (job_store_init(&jobs) != 0 || recovery_replay(&jobs, journal) != 0 ||
        job_store_open_journal(&jobs, journal) != 0) {
        fprintf(stderr, "Cannot recover or open jobs.log\n");
        return 1;
    }
    env = getenv("CATFISH_LAN");
    bool lan = env && !strcmp(env, "1");
    events = fopen("server-events.log", "a");
    if (!events) { perror("server-events.log"); return 1; }
    setvbuf(events, NULL, _IOLBF, 0);
    int listener = listen_on((int)port, lan);
    if (listener < 0) { perror("listen"); return 1; }
    setvbuf(stdout, NULL, _IOLBF, 0);
    printf("Server listening on port %" PRIu64 " (%s)\n", port, lan ? "LAN" : "loopback");
    for (;;) {
        int fd = accept(listener, NULL, NULL);
        if (fd < 0 && errno == EINTR) continue;
        if (fd < 0) { perror("accept"); return 1; }
        if (atomic_fetch_add(&clients, 1) >= 128) {
            atomic_fetch_sub(&clients, 1);
            close(fd);
            continue;
        }
        pthread_t th;
        if (pthread_create(&th, NULL, serve, (void *)(intptr_t)fd) == 0) {
            pthread_detach(th);
            continue;
        }
        atomic_fetch_sub(&clients, 1);
        close(fd);
    }
}
