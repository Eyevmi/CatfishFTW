#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "job_store.h"
#include "recovery.h"

static void test_journal_and_crash_recovery ( void ) {
    const char* log_path = "test_jobs.log";
    remove ( log_path );

    // 1. Fresh boot with no existing journal must succeed cleanly
    job_store_t store;
    assert ( job_store_init ( &store ) == 0 );
    assert ( recovery_replay ( &store, log_path ) == 0 );
    assert ( store.job_count == 0 );
    assert ( store.next_seq_num == 1 );

    // 2. Open live journal and run mixed workload before simulated crash
    assert ( job_store_open_journal ( &store, log_path ) == 0 );

    uint64_t s1 = 0, s2 = 0, s3 = 0;
    assert ( job_submit ( &store, "echo hello world", 10, 3, &s1 ) == 0 );
    assert ( job_submit ( &store, "sleep 20", 30, 8, &s2 ) == 0 );
    assert ( job_submit ( &store, "ls -la", 5, 1, &s3 ) == 0 );
    assert ( s1 == 1 && s2 == 2 && s3 == 3 );

    // Cancel Job 3 while still QUEUED
    bool needs_kill = false;
    int kill_fd = -1;
    assert ( job_cancel ( &store, s3, &needs_kill, &kill_fd ) == 0 );
    assert ( !needs_kill );

    // Register a worker with 2 slots
    int w1 = 0;
    assert ( worker_register ( &store, 10, 2, &w1 ) == 0 );

    // Dispatch highest-priority job (Job 2, prio 8) and complete it
    job_t copy;
    int worker_fd = -1;
    assert ( job_dispatch_next ( &store, &copy, &worker_fd ) == 0 );
    assert ( copy.seq_num == s2 );
    assert ( job_complete ( &store, copy.seq_num, w1, copy.attempt, JOB_DONE, 0, "DONE 0" ) == 0 );
    free ( copy.command );

    // Dispatch Job 1 (prio 3) so it is RUNNING, then simulate an abrupt crash (no job_complete)
    assert ( job_dispatch_next ( &store, &copy, &worker_fd ) == 0 );
    assert ( copy.seq_num == s1 );
    free ( copy.command );

    job_store_destroy ( &store );

    // 3. Inject an incomplete trailing line without '\n' to simulate kill -9 mid-write
    FILE* f = fopen ( log_path, "ab" );
    assert ( f != NULL );
    const char* torn = "SUBMIT 4 10 5 1700000000 partial_torn_command";
    assert ( fwrite ( torn, 1, strlen ( torn ), f ) == strlen ( torn ) );
    fclose ( f );

    // 4. Restart server and replay journal
    job_store_t recovered;
    assert ( job_store_init ( &recovered ) == 0 );
    assert ( recovery_replay ( &recovered, log_path ) == 0 );

    // Torn record #4 must be ignored; next_seq_num must resume at 4
    assert ( recovered.job_count == 3 );
    assert ( recovered.next_seq_num == 4 );

    // Job 1 was RUNNING at crash -> must revert to JOB_QUEUED with spaces preserved in command
    job_state_t st;
    char detail[ 64 ];
    assert ( job_get_status ( &recovered, s1, &st, detail, sizeof ( detail ) ) == 0 );
    assert ( st == JOB_QUEUED );
    assert ( recovered.jobs[ 0 ].assigned_worker_id == -1 );
    assert ( strcmp ( recovered.jobs[ 0 ].command, "echo hello world" ) == 0 );

    // Job 2 was DONE -> must stay DONE with exit code and detail intact
    assert ( job_get_status ( &recovered, s2, &st, detail, sizeof ( detail ) ) == 0 );
    assert ( st == JOB_DONE );
    assert ( recovered.jobs[ 1 ].exit_code == 0 );
    assert ( strcmp ( detail, "DONE 0" ) == 0 );

    // Job 3 was CANCELLED -> must stay CANCELLED
    assert ( job_get_status ( &recovered, s3, &st, detail, sizeof ( detail ) ) == 0 );
    assert ( st == JOB_CANCELLED );
    assert ( strcmp ( detail, "CANCELLED" ) == 0 );

    // 5. Re-open journal for live appends (trims torn tail) and verify next sequence number
    assert ( job_store_open_journal ( &recovered, log_path ) == 0 );
    uint64_t s4 = 0;
    assert ( job_submit ( &recovered, "pwd", 5, 5, &s4 ) == 0 );
    assert ( s4 == 4 );

    job_store_destroy ( &recovered );
    remove ( log_path );
}

int main ( void ) {
    test_journal_and_crash_recovery ();
    printf ( "All journal and crash recovery tests passed!\n" );
    return 0;
}