#ifndef JOB_H
#define JOB_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#define JOB_ID_CAP 64

typedef enum { JOB_QUEUED, JOB_RUNNING, JOB_DONE, JOB_CANCELLED, JOB_KILLED } job_state_t;

typedef struct {
    uint64_t seq_num;       // 1, 2, 3... (submission order)
    char id[ JOB_ID_CAP ];  // Wire ID when parsed by worker, e.g. "CAT-1"
    uint32_t attempt;
    char* command;  // Heap-allocated copy via strdup()
    int timeout_sec;
    int base_priority;  // 0..9
    time_t submitted_at;

    job_state_t state;
    int exit_code;      // Meaningful when state == JOB_DONE
    char detail[ 64 ];  // e.g., "DONE 0", "KILLED TIMEOUT", "CANCELLED"

    int assigned_worker_id;  // -1 when not running
    bool cancel_pending;
} job_t;

// Parses "JOB <TEAM>-<seq> <attempt> <timeout_sec> <command>" into out_job.
// Allocates out_job->command via strdup(). Returns 0 on success, -1 on error.
int job_from_text ( const char* line, job_t* out_job );

// Frees heap-allocated fields owned by job_t and resets pointers.
void job_clear ( job_t* job );

#endif