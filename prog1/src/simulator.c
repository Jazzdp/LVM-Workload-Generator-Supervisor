#define _POSIX_C_SOURCE 200809L

#include "simulator.h"

#include "poisson.h"

#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
/* Energy model constants for Program 1 */
#define E_FIXED  0.5        
#define E_BYTE   0.000001   
typedef struct {
    simulator_t *simulator;
    int is_creator;
    uint64_t random_state;
} worker_context_t;

typedef enum {
    STAT_CREATION_ATTEMPT,
    STAT_CREATION_SUCCESS,
    STAT_CREATION_FAILURE,
    STAT_DELETION_ATTEMPT,
    STAT_DELETION_SUCCESS,
    STAT_DELETION_FAILURE,
    STAT_BYTES_WRITTEN,
    STAT_BYTES_DELETED
} stat_update_t;

static void log_message(simulator_t *simulator, const char *level,
                        const char *format, ...)
{
    struct timespec now;
    struct tm local_time;
    char timestamp[16];
    va_list arguments;

    (void)clock_gettime(CLOCK_REALTIME, &now);
    (void)localtime_r(&now.tv_sec, &local_time);
    (void)strftime(timestamp, sizeof(timestamp), "%H:%M:%S", &local_time);

    (void)pthread_mutex_lock(&simulator->log_mutex);
    printf("[%s] [%s] ", timestamp, level);
    va_start(arguments, format);
    (void)vprintf(format, arguments);
    va_end(arguments);
    putchar('\n');
    (void)fflush(stdout);
    (void)pthread_mutex_unlock(&simulator->log_mutex);
}

static int timespec_compare(const struct timespec *left, const struct timespec *right)
{
    if (left->tv_sec != right->tv_sec) {
        return left->tv_sec < right->tv_sec ? -1 : 1;
    }
    if (left->tv_nsec != right->tv_nsec) {
        return left->tv_nsec < right->tv_nsec ? -1 : 1;
    }
    return 0;
}

static int wait_for_event(simulator_t *simulator, double delay_seconds)
{
    struct timespec now;
    struct timespec event_time;
    struct timespec target;
    long double remaining;
    long double delay;
    int is_event_time;
    int error;

    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    if (timespec_compare(&now, &simulator->deadline) >= 0) {
        return 0;
    }

    remaining = (long double)(simulator->deadline.tv_sec - now.tv_sec) +
                (long double)(simulator->deadline.tv_nsec - now.tv_nsec) / 1000000000.0L;
    delay = (long double)delay_seconds;
    if (!isfinite(delay_seconds) || delay >= remaining) {
        target = simulator->deadline;
        is_event_time = 0;
    } else {
        long double nanoseconds = delay * 1000000000.0L;
        time_t seconds = (time_t)(nanoseconds / 1000000000.0L);
        long nanosecond_part = (long)(nanoseconds -
                                      (long double)seconds * 1000000000.0L);

        event_time.tv_sec = now.tv_sec + seconds;
        event_time.tv_nsec = now.tv_nsec + nanosecond_part;
        if (event_time.tv_nsec >= 1000000000L) {
            ++event_time.tv_sec;
            event_time.tv_nsec -= 1000000000L;
        }
        target = event_time;
        is_event_time = 1;
    }

    error = pthread_mutex_lock(&simulator->mutex);
    if (error != 0) {
        log_message(simulator, "ERROR", "Cannot lock simulator state: %s", strerror(error));
        return 0;
    }
    while (!simulator->stop_requested) {
        error = pthread_cond_timedwait(&simulator->condition, &simulator->mutex, &target);
        if (error == ETIMEDOUT) {
            break;
        }
        if (error != 0) {
            simulator->stop_requested = 1;
            (void)pthread_cond_broadcast(&simulator->condition);
            (void)pthread_mutex_unlock(&simulator->mutex);
            log_message(simulator, "ERROR", "Timed wait failed: %s", strerror(error));
            return 0;
        }
    }
    if (simulator->stop_requested) {
        (void)pthread_mutex_unlock(&simulator->mutex);
        return 0;
    }
    (void)pthread_mutex_unlock(&simulator->mutex);
    (void)clock_gettime(CLOCK_MONOTONIC, &now);
    return is_event_time && timespec_compare(&now, &simulator->deadline) < 0;
}

static void worker_record(simulator_t *simulator, stat_update_t update, uint64_t amount)
{
    (void)pthread_mutex_lock(&simulator->mutex);
    switch (update) {
    case STAT_CREATION_ATTEMPT:
        ++simulator->stats.creation_attempts;
        break;
    case STAT_CREATION_SUCCESS:
        ++simulator->stats.creations_succeeded;
        break;
    case STAT_CREATION_FAILURE:
        ++simulator->stats.creations_failed;
        break;
    case STAT_DELETION_ATTEMPT:
        ++simulator->stats.deletion_attempts;
        break;
    case STAT_DELETION_SUCCESS:
        ++simulator->stats.deletions_succeeded;
        break;
    case STAT_DELETION_FAILURE:
        ++simulator->stats.deletions_failed;
        break;
    case STAT_BYTES_WRITTEN:
        simulator->stats.bytes_written += amount;
        break;
    case STAT_BYTES_DELETED:
        simulator->stats.bytes_deleted += amount;
        break;
    }
    (void)pthread_mutex_unlock(&simulator->mutex);
}

static void *worker_main(void *argument)
{
    worker_context_t *context = argument;
    simulator_t *simulator = context->simulator;
    const double rate = context->is_creator ? simulator->config.lambda_create
                                            : simulator->config.lambda_delete;

    for (;;) {
        double delay = poisson_interarrival_seconds(&context->random_state, rate);

        if (!wait_for_event(simulator, delay)) {
            break;
        }

        if (context->is_creator) {
            uint64_t span = simulator->config.max_size - simulator->config.min_size + 1;
            uint64_t size = simulator->config.min_size +
                            rng_bounded(&context->random_state, span);
            char name[SIMULATOR_FILENAME_CAP];
            int result;
            int saved_error;

            worker_record(simulator, STAT_CREATION_ATTEMPT, 0);
            result = file_manager_create(&simulator->files, size,
                                         &context->random_state, name, sizeof(name));
            saved_error = errno;
            if (result == 0) {
                worker_record(simulator, STAT_CREATION_SUCCESS, 0);
                worker_record(simulator, STAT_BYTES_WRITTEN, size);
                (void)pthread_mutex_lock(&simulator->mutex);
                simulator->stats.e_prog1 += E_FIXED + E_BYTE * (double)size;
                simulator->stats.ops += 5;
                (void)pthread_mutex_unlock(&simulator->mutex);
                log_message(simulator, "CREATE", "Created %s (%llu bytes)",
                            name, (unsigned long long)size);
            } else {
                worker_record(simulator, STAT_CREATION_FAILURE, 0);
                log_message(simulator, "ERROR", "Cannot create file: %s",
                            strerror(saved_error));
            }
        } else {
            char name[SIMULATOR_FILENAME_CAP];
            uint64_t size = 0;
            int result;
            int saved_error;

            worker_record(simulator, STAT_DELETION_ATTEMPT, 0);
            result = file_manager_delete(&simulator->files,
                                         &context->random_state,
                                         name, sizeof(name), &size);
            saved_error = errno;
            if (result == 0) {
                worker_record(simulator, STAT_DELETION_SUCCESS, 0);
                worker_record(simulator, STAT_BYTES_DELETED, size);
                (void)pthread_mutex_lock(&simulator->mutex);
                simulator->stats.e_prog1 += E_FIXED;
                simulator->stats.ops += 5;
                (void)pthread_mutex_unlock(&simulator->mutex);
                log_message(simulator, "DELETE", "Deleted %s", name);
            } else if (result == 1) {
                worker_record(simulator, STAT_DELETION_FAILURE, 0);
                log_message(simulator, "DELETE", "No registered files are available.");
            } else {
                worker_record(simulator, STAT_DELETION_FAILURE, 0);
                log_message(simulator, "ERROR", "Cannot delete registered file: %s",
                            strerror(saved_error));
            }
        }
    }
    return NULL;
}

static void request_stop(simulator_t *simulator)
{
    (void)pthread_mutex_lock(&simulator->mutex);
    simulator->stop_requested = 1;
    (void)pthread_cond_broadcast(&simulator->condition);
    (void)pthread_mutex_unlock(&simulator->mutex);
}

static int wait_for_duration(const struct timespec *deadline, const sigset_t *signal_set)
{
    struct timespec now;

    for (;;) {
        struct timespec remaining;
        struct timespec wait_time;
        siginfo_t signal_info;
        int signal_number;

        (void)clock_gettime(CLOCK_MONOTONIC, &now);
        if (timespec_compare(&now, deadline) >= 0) {
            return 0;
        }
        remaining.tv_sec = deadline->tv_sec - now.tv_sec;
        remaining.tv_nsec = deadline->tv_nsec - now.tv_nsec;
        if (remaining.tv_nsec < 0) {
            --remaining.tv_sec;
            remaining.tv_nsec += 1000000000L;
        }
        wait_time = remaining;
        signal_number = sigtimedwait(signal_set, &signal_info, &wait_time);
        if (signal_number == SIGINT) {
            return 1;
        }
        if (signal_number < 0 && errno != EAGAIN && errno != EINTR) {
            return -1;
        }
    }
}

static int block_sigint(sigset_t *signal_set)
{
    int error;

    if (sigemptyset(signal_set) != 0 || sigaddset(signal_set, SIGINT) != 0) {
        return errno;
    }
    error = pthread_sigmask(SIG_BLOCK, signal_set, NULL);
    return error;
}

static void print_summary(simulator_t *simulator)
{
    simulator_stats_t stats;
    int error = pthread_mutex_lock(&simulator->mutex);

    if (error != 0) {
        fprintf(stderr, "Error: cannot read final statistics: %s\n", strerror(error));
        return;
    }
    stats = simulator->stats;
    (void)pthread_mutex_unlock(&simulator->mutex);

    printf("\nSimulation summary\n"
           "  Creation attempts:       %llu\n"
           "  Successful creations:   %llu\n"
           "  Failed creations:       %llu\n"
           "  Deletion attempts:       %llu\n"
           "  Successful deletions:   %llu\n"
           "  Failed deletions:       %llu\n"
           "  Bytes successfully written: %llu\n"
           "  Bytes associated with deletions: %llu\n"
           "  Registered files remaining: %zu\n"
           "  ---- Energy and Complexity (Program 1) ----\n"
           "  E_prog1 (energy):        %.4f\n"
           "  OPS (operations):        %lu\n",
           (unsigned long long)stats.creation_attempts,
           (unsigned long long)stats.creations_succeeded,
           (unsigned long long)stats.creations_failed,
           (unsigned long long)stats.deletion_attempts,
           (unsigned long long)stats.deletions_succeeded,
           (unsigned long long)stats.deletions_failed,
           (unsigned long long)stats.bytes_written,
           (unsigned long long)stats.bytes_deleted,
           file_manager_registered_count(&simulator->files),
           stats.e_prog1,
           stats.ops);
}

int simulator_run(const simulator_config_t *config, uint64_t seed)
{
    simulator_t simulator;
    worker_context_t contexts[2];
    pthread_t workers[2];
    pthread_condattr_t condition_attributes;
    sigset_t signal_set;
    struct timespec started;
    int condition_attributes_initialized = 0;
    int mutex_initialized = 0;
    int log_mutex_initialized = 0;
    int condition_initialized = 0;
    int threads_created = 0;
    int error;
    int duration_result;
    int run_status = 0;
    size_t index;

    memset(&simulator, 0, sizeof(simulator));
    simulator.config = *config;
    if (file_manager_init(&simulator.files, config) != 0) {
        return -1;
    }

    error = pthread_mutex_init(&simulator.mutex, NULL);
    if (error != 0) {
        fprintf(stderr, "Error: cannot initialize simulator mutex: %s\n", strerror(error));
        goto fail;
    }
    mutex_initialized = 1;
    error = pthread_mutex_init(&simulator.log_mutex, NULL);
    if (error != 0) {
        fprintf(stderr, "Error: cannot initialize log mutex: %s\n", strerror(error));
        goto fail;
    }
    log_mutex_initialized = 1;

    error = pthread_condattr_init(&condition_attributes);
    if (error != 0) {
        fprintf(stderr, "Error: cannot initialize condition attributes: %s\n", strerror(error));
        goto fail;
    }
    condition_attributes_initialized = 1;
    error = pthread_condattr_setclock(&condition_attributes, CLOCK_MONOTONIC);
    if (error != 0) {
        fprintf(stderr, "Error: cannot set monotonic condition clock: %s\n", strerror(error));
        goto fail;
    }
    error = pthread_cond_init(&simulator.condition, &condition_attributes);
    if (error != 0) {
        fprintf(stderr, "Error: cannot initialize condition variable: %s\n", strerror(error));
        goto fail;
    }
    condition_initialized = 1;
    (void)pthread_condattr_destroy(&condition_attributes);
    condition_attributes_initialized = 0;

    error = block_sigint(&signal_set);
    if (error != 0) {
        fprintf(stderr, "Error: cannot block SIGINT for graceful shutdown: %s\n", strerror(error));
        goto fail;
    }

    (void)clock_gettime(CLOCK_MONOTONIC, &started);
    simulator.deadline.tv_sec = started.tv_sec + (time_t)config->duration_seconds;
    simulator.deadline.tv_nsec = started.tv_nsec;

    contexts[0].simulator = &simulator;
    contexts[0].is_creator = 1;
    rng_seed(seed ^ UINT64_C(0x435245415445), &contexts[0].random_state);
    contexts[1].simulator = &simulator;
    contexts[1].is_creator = 0;
    rng_seed(seed ^ UINT64_C(0x44454C455445), &contexts[1].random_state);

    printf("Starting simulation in '%s' for %u seconds (seed: %llu).\n",
           config->directory, config->duration_seconds, (unsigned long long)seed);
    printf("Poisson rates: create %.6g events/s, delete %.6g events/s.\n",
           config->lambda_create, config->lambda_delete);

    for (index = 0; index < 2; ++index) {
        error = pthread_create(&workers[index], NULL, worker_main, &contexts[index]);
        if (error != 0) {
            fprintf(stderr, "Error: cannot create %s worker: %s\n",
                    index == 0 ? "creation" : "deletion", strerror(error));
            request_stop(&simulator);
            break;
        }
        ++threads_created;
    }

    if (threads_created == 2) {
        duration_result = wait_for_duration(&simulator.deadline, &signal_set);
        if (duration_result < 0) {
            fprintf(stderr, "Error: simulation timer failed: %s\n", strerror(errno));
            run_status = -1;
        } else if (duration_result > 0) {
            log_message(&simulator, "INFO", "SIGINT received; stopping gracefully.");
        }
        request_stop(&simulator);
    }

    for (index = 0; index < (size_t)threads_created; ++index) {
        error = pthread_join(workers[index], NULL);
        if (error != 0) {
            fprintf(stderr, "Error: cannot join worker thread: %s\n", strerror(error));
            run_status = -1;
        }
    }
    print_summary(&simulator);

    if (condition_initialized) {
        (void)pthread_cond_destroy(&simulator.condition);
    }
    if (condition_attributes_initialized) {
        (void)pthread_condattr_destroy(&condition_attributes);
    }
    if (log_mutex_initialized) {
        (void)pthread_mutex_destroy(&simulator.log_mutex);
    }
    if (mutex_initialized) {
        (void)pthread_mutex_destroy(&simulator.mutex);
    }
    file_manager_destroy(&simulator.files);
    return threads_created == 2 && run_status == 0 ? 0 : -1;

fail:
    if (condition_initialized) {
        (void)pthread_cond_destroy(&simulator.condition);
    }
    if (condition_attributes_initialized) {
        (void)pthread_condattr_destroy(&condition_attributes);
    }
    if (log_mutex_initialized) {
        (void)pthread_mutex_destroy(&simulator.log_mutex);
    }
    if (mutex_initialized) {
        (void)pthread_mutex_destroy(&simulator.mutex);
    }
    file_manager_destroy(&simulator.files);
    return -1;
}
