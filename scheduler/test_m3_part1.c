#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "job_store.h"
#include "recovery.h"

static void test_disconnect_and_stale_worker ( void ) {
    job_store_t store;
    assert ( job_store_init ( &store ) == 0 );

    int w1 = 0;
    int w2 = 0;
    assert ( worker_register ( &store, 10, 1, &w1 ) == 0 );
    assert ( worker_register ( &store, 20, 1, &w2 ) == 0 );

    uint64_t seq = 0;
    assert ( job_submit ( &store, "sleep 5", 10, 5, &seq ) == 0 );
    assert ( seq == 1 );

    // 1. Dispatch to Worker 1 (attempt 1)
    job_t copy1;
    int fd = -1;
    assert ( job_dispatch_next ( &store, &copy1, &fd ) == 0 );
    assert ( fd == 10 );
    assert ( copy1.seq_num == 1 );
    assert ( copy1.attempt == 1 );
    free ( copy1.command );

    // 2. Disconnecting an unknown worker returns ERR_NOT_FOUND
    assert ( worker_disconnect ( &store, 999 ) == ERR_NOT_FOUND );

    // 3. Disconnecting Worker 1 rescues Job 1 back to JOB_QUEUED
    assert ( worker_disconnect ( &store, w1 ) == 0 );

    job_state_t state;
    char detail[ 64 ];
    assert ( job_get_status ( &store, seq, &state, detail, sizeof ( detail ) ) == 0 );
    assert ( state == JOB_QUEUED );

    // 4. Re-dispatch to Worker 2 increments attempt to 2
    job_t copy2;
    fd = -1;
    assert ( job_dispatch_next ( &store, &copy2, &fd ) == 0 );
    assert ( fd == 20 );
    assert ( copy2.seq_num == 1 );
    assert ( copy2.attempt == 2 );
    free ( copy2.command );

    // 5. Delayed completion from Worker 1 (attempt 1) is rejected
    assert ( job_complete ( &store, seq, w1, 1, JOB_DONE, 0, "DONE 0" ) == ERR_INVALID_STATE );

    // 6. Legitimate completion from Worker 2 (attempt 2) succeeds
    assert ( job_complete ( &store, seq, w2, 2, JOB_DONE, 0, "DONE 0" ) == 0 );
    assert ( job_get_status ( &store, seq, &state, detail, sizeof ( detail ) ) == 0 );
    assert ( state == JOB_DONE );
    assert ( strcmp ( detail, "DONE 0" ) == 0 );

    job_store_destroy ( &store );
}

static void test_output_persistence ( void ) {
    void* loaded = NULL;
    size_t loaded_len = 0;

    // 1. Binary payload with embedded null byte
    const char raw[] = { 'O', 'K', '\0', 'E', 'N', 'D' };
    assert ( recovery_save_output ( 101, raw, sizeof ( raw ) ) == 0 );
    assert ( recovery_load_output ( 101, &loaded, &loaded_len ) == 0 );
    assert ( loaded != NULL );
    assert ( loaded_len == sizeof ( raw ) );
    assert ( memcmp ( loaded, raw, sizeof ( raw ) ) == 0 );
    free ( loaded );
    loaded = NULL;

    // 2. 0-byte empty output
    assert ( recovery_save_output ( 102, "", 0 ) == 0 );
    assert ( recovery_load_output ( 102, &loaded, &loaded_len ) == 0 );
    assert ( loaded == NULL );
    assert ( loaded_len == 0 );

    // 3. Non-existent output file
    assert ( recovery_load_output ( 9999, &loaded, &loaded_len ) == -1 );

    // Clean up temporary test files
    remove ( "out/101.out" );
    remove ( "out/102.out" );
}

int main ( void ) {
    test_disconnect_and_stale_worker ();
    test_output_persistence ();
    printf ( "All Milestone 3 Part 1 tests passed!\n" );
    return 0;
}