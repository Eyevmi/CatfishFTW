#define _POSIX_C_SOURCE 200809L
#include "recovery.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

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