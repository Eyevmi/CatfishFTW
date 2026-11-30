#ifndef RECOVERY_H
#define RECOVERY_H

#include <stddef.h>
#include <stdint.h>

#include "job_store.h"

int recovery_save_output ( uint64_t seq_num, const void* data, size_t len );

int recovery_load_output ( uint64_t seq_num, void** out_data, size_t* out_len );

int recovery_replay ( job_store_t* store, const char* journal_path );

#endif