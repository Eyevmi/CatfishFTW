#define _POSIX_C_SOURCE 200809L
#include "recovery.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "journal.h"

#ifdef _WIN32
#include <direct.h>
#include <io.h>
#define MKDIR_OUT() _mkdir ( "out" )
#define SYNC_FILE( fp ) _commit ( _fileno ( fp ) )
#else
#include <unistd.h>
#define MKDIR_OUT() mkdir ( "out", 0755 )
#define SYNC_FILE( fp ) fsync ( fileno ( fp ) )
#endif

int recovery_save_output ( uint64_t seq_num, const void* data, size_t len ) {
    if ( MKDIR_OUT () != 0 && errno != EEXIST ) {
        return -1;
    }

    char path[ 128 ];
    snprintf ( path, sizeof ( path ), "out/%llu.out", (unsigned long long)seq_num );

    FILE* fp = fopen ( path, "wb" );

    if ( fp == NULL ) {
        return -1;
    }

    if ( len > 0 ) {
        if ( data == NULL || fwrite ( data, 1, len, fp ) != len ) {
            fclose ( fp );
            return -1;
        }
    }

    if ( fflush ( fp ) != 0 || SYNC_FILE ( fp ) != 0 ) {
        fclose ( fp );
        return -1;
    }

    fclose ( fp );
    return 0;
}

int recovery_load_output ( uint64_t seq_num, void** out_data, size_t* out_len ) {
    if ( out_data == NULL || out_len == NULL ) {
        return -1;
    }

    *out_data = NULL;
    *out_len = 0;

    char path[ 128 ];
    snprintf ( path, sizeof ( path ), "out/%llu.out", (unsigned long long)seq_num );

    FILE* fp = fopen ( path, "rb" );

    if ( fp == NULL ) {
        return -1;
    }

    if ( fseek ( fp, 0, SEEK_END ) != 0 ) {
        fclose ( fp );
        return -1;
    }

    long sz = ftell ( fp );

    if ( sz < 0 ) {
        fclose ( fp );
        return -1;
    } else if ( sz == 0 ) {
        fclose ( fp );
        return 0;
    } else {
        rewind ( fp );
    }

    void* buff = malloc ( (size_t)sz );

    if ( buff == NULL ) {
        fclose ( fp );
        return -1;
    }

    if ( fread ( buff, 1, (size_t)sz, fp ) != (size_t)sz ) {
        free ( buff );
        fclose ( fp );
        return -1;
    };

    fclose ( fp );
    *out_data = buff;
    *out_len = (size_t)sz;
    return 0;
}

static bool str_to_state ( const char* str, job_state_t* out_state ) {
    if ( strcmp ( str, "QUEUED" ) == 0 ) {
        *out_state = JOB_QUEUED;
        return true;
    }
    if ( strcmp ( str, "RUNNING" ) == 0 ) {
        *out_state = JOB_RUNNING;
        return true;
    }
    if ( strcmp ( str, "DONE" ) == 0 ) {
        *out_state = JOB_DONE;
        return true;
    }
    if ( strcmp ( str, "CANCELLED" ) == 0 ) {
        *out_state = JOB_CANCELLED;
        return true;
    }
    if ( strcmp ( str, "KILLED" ) == 0 ) {
        *out_state = JOB_KILLED;
        return true;
    }
    return false;
}

int recovery_replay ( job_store_t* store, const char* journal_path ) {
    if ( store == NULL || journal_path == NULL ) {
        return -1;
    }

    pthread_mutex_lock ( &store->lock );

    int fd = journal_read_open ( journal_path );
    if ( fd < 0 ) {
        pthread_mutex_unlock ( &store->lock );
        return 0;  // First boot: no jobs.log yet is normal
    }

    char line[ JOURNAL_LINE ];
    uint64_t max_seq = 0;

    while ( journal_next ( fd, line, sizeof ( line ) ) == 1 ) {
        if ( strncmp ( line, "SUBMIT ", 7 ) == 0 ) {
            unsigned long long seq = 0;
            int timeout = 0;
            int prio = 0;
            long long sub_at = 0;
            int offset = 0;

            if ( sscanf ( line + 7, "%llu %d %d %lld%n", &seq, &timeout, &prio, &sub_at, &offset ) == 4 &&
                 offset > 0 ) {
                if ( line[ 7 + offset ] == ' ' ) {
                    offset++;
                }
                if ( store->job_count >= MAX_JOBS ) {
                    journal_read_close ( fd );
                    pthread_mutex_unlock ( &store->lock );
                    return -1;
                }

                job_t* j = &store->jobs[ store->job_count ];
                memset ( j, 0, sizeof ( *j ) );
                j->seq_num = (uint64_t)seq;
                j->timeout_sec = timeout;
                j->base_priority = prio;
                j->submitted_at = (time_t)sub_at;
                j->state = JOB_QUEUED;
                j->assigned_worker_id = -1;
                j->command = strdup ( line + 7 + offset );

                if ( j->command == NULL ) {
                    journal_read_close ( fd );
                    pthread_mutex_unlock ( &store->lock );
                    return -1;
                }

                store->job_count++;
                if ( j->seq_num > max_seq ) {
                    max_seq = j->seq_num;
                }
            }
        } else if ( strncmp ( line, "STATE ", 6 ) == 0 ) {
            unsigned long long seq = 0;
            char state_buf[ 32 ];
            int exit_code = 0;
            int offset = 0;

            if ( sscanf ( line + 6, "%llu %31s %d%n", &seq, state_buf, &exit_code, &offset ) == 3 && offset > 0 ) {
                if ( line[ 6 + offset ] == ' ' ) {
                    offset++;
                }

                job_state_t parsed_state;
                if ( str_to_state ( state_buf, &parsed_state ) ) {
                    for ( size_t i = 0; i < store->job_count; i++ ) {
                        if ( store->jobs[ i ].seq_num == (uint64_t)seq ) {
                            store->jobs[ i ].state = parsed_state;
                            store->jobs[ i ].exit_code = exit_code;
                            snprintf ( store->jobs[ i ].detail, sizeof ( store->jobs[ i ].detail ), "%s",
                                       line + 6 + offset );
                            break;
                        }
                    }
                }
            }
        }
    }

    journal_read_close ( fd );

    store->next_seq_num = max_seq + 1;

    for ( size_t i = 0; i < store->job_count; i++ ) {
        if ( store->jobs[ i ].state == JOB_RUNNING ) {
            store->jobs[ i ].state = JOB_QUEUED;
            store->jobs[ i ].assigned_worker_id = -1;
            store->jobs[ i ].cancel_pending = false;
        }
    }

    pthread_mutex_unlock ( &store->lock );
    return 0;
}