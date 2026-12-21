#define _POSIX_C_SOURCE 200809L
#include "job.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int job_from_text ( const char* line, job_t* out_job ) {
    if ( line == NULL || out_job == NULL || strncmp ( line, "JOB ", 4 ) != 0 ) {
        return -1;
    }

    const char* p = line + 4;
    const char* sp = strchr ( p, ' ' );
    if ( sp == NULL ) {
        return -1;
    }

    size_t id_len = (size_t)( sp - p );
    if ( id_len == 0 || id_len >= JOB_ID_CAP ) {
        return -1;
    }

    char id_buf[ JOB_ID_CAP ];
    memcpy ( id_buf, p, id_len );
    id_buf[ id_len ] = '\0';

    // Validate "<TEAM>-<seq_num>" format
    const char* dash = strchr ( id_buf, '-' );
    if ( dash == NULL || dash == id_buf || dash[ 1 ] == '\0' ) {
        return -1;
    }
    for ( const char* c = id_buf; c < dash; ++c ) {
        if ( !isalnum ( (unsigned char)*c ) ) {
            return -1;
        }
    }

    if ( !isdigit ( (unsigned char)dash[ 1 ] ) ) {
        return -1;
    }

    errno = 0;
    char* endptr = NULL;
    unsigned long long seq = strtoull ( dash + 1, &endptr, 10 );
    if ( errno == ERANGE || *endptr != '\0' || seq == 0 ) {
        return -1;
    }

    unsigned int attempt = 0;
    int timeout = 0;
    int offset = 0;

    // Reject negative signs (like "-1") or extra spaces before sscanf wraps %u
    if ( !isdigit ( (unsigned char)sp[ 1 ] ) ) {
        return -1;
    }

    if ( sscanf ( sp + 1, "%u %d%n", &attempt, &timeout, &offset ) != 2 || offset <= 0 ) {
        return -1;
    }

    if ( attempt == 0 || timeout <= 0 ) {
        return -1;
    }

    const char* cmd_start = sp + 1 + offset;
    if ( *cmd_start != ' ' || cmd_start[ 1 ] == '\0' ) {
        return -1;
    }

    char* cmd_copy = strdup ( cmd_start + 1 );
    if ( cmd_copy == NULL ) {
        return -1;
    }

    // Strip trailing newline characters if caller passed a raw socket line
    size_t cmd_len = strlen ( cmd_copy );
    while ( cmd_len > 0 && ( cmd_copy[ cmd_len - 1 ] == '\n' || cmd_copy[ cmd_len - 1 ] == '\r' ) ) {
        cmd_copy[ --cmd_len ] = '\0';
    }
    if ( cmd_len == 0 ) {
        free ( cmd_copy );
        return -1;
    }

    memset ( out_job, 0, sizeof ( *out_job ) );
    out_job->seq_num = (uint64_t)seq;
    memcpy ( out_job->id, id_buf, id_len + 1 );
    out_job->attempt = (uint32_t)attempt;
    out_job->timeout_sec = timeout;
    out_job->command = cmd_copy;
    out_job->state = JOB_RUNNING;
    out_job->assigned_worker_id = -1;
    return 0;
}

void job_clear ( job_t* job ) {
    if ( job == NULL ) {
        return;
    }
    free ( job->command );
    job->command = NULL;
}