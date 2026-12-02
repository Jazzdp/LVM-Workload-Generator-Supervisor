#define _POSIX_C_SOURCE 200809L

#include "file_manager.h"

#include "poisson.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int registry_remove(file_manager_t *manager, size_t index)
{
    if (index >= manager->registry_count) {
        errno = EINVAL;
        return -1;
    }
    manager->registry[index] = manager->registry[manager->registry_count - 1];
    --manager->registry_count;
    return 0;
}

int file_manager_init(file_manager_t *manager, const simulator_config_t *config)
{
    int error;
    int mutex_initialized = 0;

    memset(manager, 0, sizeof(*manager));
    manager->directory_fd = -1;
    manager->directory_path = config->directory;
    manager->registry_capacity = config->max_files;

    manager->registry = calloc(manager->registry_capacity, sizeof(*manager->registry));
    if (manager->registry == NULL) {
        fprintf(stderr, "Error: cannot allocate the file registry: %s\n", strerror(errno));
        return -1;
    }

    error = pthread_mutex_init(&manager->registry_mutex, NULL);
    if (error != 0) {
        fprintf(stderr, "Error: cannot initialize registry mutex: %s\n", strerror(error));
        goto fail;
    }
    mutex_initialized = 1;

    if (mkdir(manager->directory_path, 0750) != 0 && errno != EEXIST) {
        fprintf(stderr, "Error: cannot create target directory '%s': %s\n",
                manager->directory_path, strerror(errno));
        goto fail;
    }

    manager->directory_fd = open(manager->directory_path,
                                 O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (manager->directory_fd < 0) {
        fprintf(stderr, "Error: cannot open target directory '%s': %s\n",
                manager->directory_path, strerror(errno));
        goto fail;
    }
    return 0;

fail:
    if (manager->directory_fd >= 0) {
        (void)close(manager->directory_fd);
    }
    if (mutex_initialized) {
        (void)pthread_mutex_destroy(&manager->registry_mutex);
    }
    free(manager->registry);
    manager->registry = NULL;
    return -1;
}

void file_manager_destroy(file_manager_t *manager)
{
    if (manager->directory_fd >= 0) {
        (void)close(manager->directory_fd);
        manager->directory_fd = -1;
    }
    (void)pthread_mutex_destroy(&manager->registry_mutex);
    free(manager->registry);
    manager->registry = NULL;
}

int file_manager_create(file_manager_t *manager, uint64_t size,
                        uint64_t *random_state, char *created_name,
                        size_t created_name_capacity)
{
    char name[SIMULATOR_FILENAME_CAP];
    unsigned char buffer[4096];
    struct stat status;
    int descriptor = -1;
    int saved_error;
    uint64_t written = 0;
    int error;

    if (created_name == NULL ||
        created_name_capacity < sizeof("simfile_00000000000000000000.dat")) {
        errno = ENAMETOOLONG;
        return -1;
    }

    error = pthread_mutex_lock(&manager->registry_mutex);
    if (error != 0) {
        errno = error;
        return -1;
    }
    if (manager->registry_count >= manager->registry_capacity) {
        (void)pthread_mutex_unlock(&manager->registry_mutex);
        errno = ENOSPC;
        return -1;
    }
    (void)pthread_mutex_unlock(&manager->registry_mutex);

    for (;;) {
        (void)pthread_mutex_lock(&manager->registry_mutex);
        ++manager->next_id;
        (void)snprintf(name, sizeof(name), "simfile_%020llu.dat",
                       (unsigned long long)manager->next_id);
        (void)pthread_mutex_unlock(&manager->registry_mutex);

        descriptor = openat(manager->directory_fd, name,
                            O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                            0600);
        if (descriptor >= 0 || errno != EEXIST) {
            break;
        }
    }
    if (descriptor < 0) {
        return -1;
    }

    while (written < size) {
        size_t chunk = (size - written < sizeof(buffer))
                           ? (size_t)(size - written)
                           : sizeof(buffer);
        size_t offset = 0;

        rng_fill_bytes(random_state, buffer, chunk);
        while (offset < chunk) {
            ssize_t result = write(descriptor, buffer + offset, chunk - offset);
            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }
                saved_error = errno;
                goto fail_created_file;
            }
            if (result == 0) {
                saved_error = EIO;
                goto fail_created_file;
            }
            offset += (size_t)result;
        }
        written += chunk;
    }

    if (fstat(descriptor, &status) != 0) {
        saved_error = errno;
        goto fail_created_file;
    }
    if (close(descriptor) != 0) {
        descriptor = -1;
        saved_error = errno;
        goto fail_created_file;
    }
    descriptor = -1;

    error = pthread_mutex_lock(&manager->registry_mutex);
    if (error != 0) {
        saved_error = error;
        goto fail_created_file;
    }
    if (manager->registry_count >= manager->registry_capacity) {
        (void)pthread_mutex_unlock(&manager->registry_mutex);
        saved_error = ENOSPC;
        goto fail_created_file;
    }
    (void)snprintf(manager->registry[manager->registry_count].name,
                   sizeof(manager->registry[manager->registry_count].name), "%s", name);
    manager->registry[manager->registry_count].size = size;
    manager->registry[manager->registry_count].device = status.st_dev;
    manager->registry[manager->registry_count].inode = status.st_ino;
    manager->registry[manager->registry_count].deleting = 0;
    ++manager->registry_count;
    (void)pthread_mutex_unlock(&manager->registry_mutex);

    (void)snprintf(created_name, created_name_capacity, "%s", name);
    return 0;

fail_created_file:
    if (descriptor >= 0) {
        (void)close(descriptor);
    }
    (void)unlinkat(manager->directory_fd, name, 0);
    errno = saved_error;
    return -1;
}

int file_manager_delete(file_manager_t *manager, uint64_t *random_state,
                        char *deleted_name, size_t deleted_name_capacity,
                        uint64_t *deleted_size)
{
    file_record_t record;
    struct stat status;
    size_t eligible_count = 0;
    size_t selected;
    size_t eligible_index = 0;
    size_t index;
    int saved_error;
    int error;

    if (deleted_name == NULL || deleted_size == NULL ||
        deleted_name_capacity < sizeof("simfile_00000000000000000000.dat")) {
        errno = ENAMETOOLONG;
        return -1;
    }

    error = pthread_mutex_lock(&manager->registry_mutex);
    if (error != 0) {
        errno = error;
        return -1;
    }
    for (index = 0; index < manager->registry_count; ++index) {
        if (!manager->registry[index].deleting) {
            ++eligible_count;
        }
    }
    if (eligible_count == 0) {
        (void)pthread_mutex_unlock(&manager->registry_mutex);
        return 1;
    }

    selected = (size_t)rng_bounded(random_state, eligible_count);
    for (index = 0; index < manager->registry_count; ++index) {
        if (!manager->registry[index].deleting && eligible_index++ == selected) {
            manager->registry[index].deleting = 1;
            record = manager->registry[index];
            break;
        }
    }
    (void)pthread_mutex_unlock(&manager->registry_mutex);

    if (fstatat(manager->directory_fd, record.name, &status, AT_SYMLINK_NOFOLLOW) != 0) {
        saved_error = errno;
        goto deletion_failed;
    }
    if (!S_ISREG(status.st_mode) || status.st_dev != record.device ||
        status.st_ino != record.inode) {
        saved_error = ESTALE;
        goto deletion_failed;
    }
    if (unlinkat(manager->directory_fd, record.name, 0) != 0) {
        saved_error = errno;
        goto deletion_failed;
    }

    error = pthread_mutex_lock(&manager->registry_mutex);
    if (error != 0) {
        errno = error;
        return -1;
    }
    for (index = 0; index < manager->registry_count; ++index) {
        if (strcmp(manager->registry[index].name, record.name) == 0) {
            (void)registry_remove(manager, index);
            break;
        }
    }
    (void)pthread_mutex_unlock(&manager->registry_mutex);

    (void)snprintf(deleted_name, deleted_name_capacity, "%s", record.name);
    *deleted_size = record.size;
    return 0;

deletion_failed:
    error = pthread_mutex_lock(&manager->registry_mutex);
    if (error == 0) {
        for (index = 0; index < manager->registry_count; ++index) {
            if (strcmp(manager->registry[index].name, record.name) == 0) {
                if (saved_error == ENOENT) {
                    (void)registry_remove(manager, index);
                } else {
                    manager->registry[index].deleting = 0;
                }
                break;
            }
        }
        (void)pthread_mutex_unlock(&manager->registry_mutex);
    }
    errno = saved_error;
    return -1;
}

size_t file_manager_registered_count(file_manager_t *manager)
{
    size_t count;
    int error = pthread_mutex_lock(&manager->registry_mutex);

    if (error != 0) {
        errno = error;
        return 0;
    }
    count = manager->registry_count;
    (void)pthread_mutex_unlock(&manager->registry_mutex);
    return count;
}
