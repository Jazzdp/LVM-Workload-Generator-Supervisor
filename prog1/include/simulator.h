#ifndef SIMULATOR_H
#define SIMULATOR_H

#include <pthread.h>
#include <stdint.h>
#include <time.h>

#include "config.h"
#include "file_manager.h"

typedef struct {
    uint64_t creation_attempts;
    uint64_t creations_succeeded;
    uint64_t creations_failed;
    uint64_t deletion_attempts;
    uint64_t deletions_succeeded;
    uint64_t deletions_failed;
    uint64_t bytes_written;
    uint64_t bytes_deleted;
    double   e_prog1;
    unsigned long ops;   
} simulator_stats_t;

typedef struct {
    simulator_config_t config;
    file_manager_t files;
    pthread_mutex_t mutex;
    pthread_mutex_t log_mutex;
    pthread_cond_t condition;
    simulator_stats_t stats;
    struct timespec deadline;
    int stop_requested;
} simulator_t;

int simulator_run(const simulator_config_t *config, uint64_t seed);

#endif
