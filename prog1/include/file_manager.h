#ifndef FILE_MANAGER_H
#define FILE_MANAGER_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>

#include "config.h"

#define SIMULATOR_FILENAME_CAP 64

typedef struct {
    char name[SIMULATOR_FILENAME_CAP];
    uint64_t size;
    dev_t device;
    ino_t inode;
    int deleting;
} file_record_t;

typedef struct {
    int directory_fd;
    file_record_t *registry;
    size_t registry_count;
    size_t registry_capacity;
    uint64_t next_id;
    pthread_mutex_t registry_mutex;
    const char *directory_path;
} file_manager_t;

int file_manager_init(file_manager_t *manager, const simulator_config_t *config);
void file_manager_destroy(file_manager_t *manager);
int file_manager_create(file_manager_t *manager, uint64_t size,
                        uint64_t *random_state, char *created_name,
                        size_t created_name_capacity);
/* Returns 0 on deletion, 1 when no registered file is eligible, or -1 on error. */
int file_manager_delete(file_manager_t *manager, uint64_t *random_state,
                        char *deleted_name, size_t deleted_name_capacity,
                        uint64_t *deleted_size);
size_t file_manager_registered_count(file_manager_t *manager);

#endif
