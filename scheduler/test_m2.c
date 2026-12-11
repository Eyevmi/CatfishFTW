#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#include "job_store.h"

int main ( void ) {
    job_store_t store;
    assert ( job_store_init ( &store ) == 0 );

    // Queue three jobs with different priorities before any worker connects
    uint64_t id_low = 0, id_high = 0, id_mid = 0;
    assert ( job_submit ( &store, "low", 5, 2, &id_low ) == 0 );
    assert ( job_submit ( &store, "high", 5, 8, &id_high ) == 0 );
    assert ( job_submit ( &store, "mid", 5, 5, &id_mid ) == 0 );

    // Register Worker 1 (K=2 slots) and Worker 2 (K=1 slot)
    int w1 = 0, w2 = 0;
    assert ( worker_register ( &store, 10, 2, &w1 ) == 0 );
    assert ( worker_register ( &store, 20, 1, &w2 ) == 0 );

    // Dispatch all 3 jobs -> must run in priority order: high (8), mid (5), low (2)
    job_t out;
    int fd = -1;

    assert ( job_dispatch_next ( &store, &out, &fd ) == 0 );
    assert ( out.seq_num == id_high );
    free ( out.command );

    assert ( job_dispatch_next ( &store, &out, &fd ) == 0 );
    assert ( out.seq_num == id_mid );
    free ( out.command );

    assert ( job_dispatch_next ( &store, &out, &fd ) == 0 );
    assert ( out.seq_num == id_low );
    free ( out.command );

    // All 3 total slots across both workers are full -> 4th job cannot dispatch yet
    uint64_t id_aged = 0, id_fresh9 = 0;
    assert ( job_submit ( &store, "aged_8", 5, 8, &id_aged ) == 0 );
    assert ( job_dispatch_next ( &store, &out, &fd ) == ERR_NO_WORKERS );

    // Simulate id_aged waiting 5 seconds (+1 priority -> reaches 9), then submit fresh prio 9
    store.jobs[ 3 ].submitted_at -= 5;
    assert ( job_submit ( &store, "fresh_9", 5, 9, &id_fresh9 ) == 0 );

    // Free 1 slot on Worker 1 -> id_aged ties fresh_9 at score 9 and wins by older seq_num
    assert ( job_complete ( &store, id_high, w1, out.attempt, JOB_DONE, 0, "DONE 0" ) == 0 );
    assert ( job_dispatch_next ( &store, &out, &fd ) == 0 );
    assert ( out.seq_num == id_aged );
    free ( out.command );

    job_store_destroy ( &store );
    printf ( "Milestone 2 passed!\n" );
    return 0;
}