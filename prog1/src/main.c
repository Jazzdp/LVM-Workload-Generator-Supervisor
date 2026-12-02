#define _POSIX_C_SOURCE 200809L

#include "config.h"
#include "simulator.h"

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static uint64_t default_seed(void)
{
    struct timespec now;

    if (clock_gettime(CLOCK_REALTIME, &now) != 0) {
        return (uint64_t)getpid();
    }
    return (uint64_t)now.tv_sec ^ ((uint64_t)now.tv_nsec << 21) ^ (uint64_t)getpid();
}

int main(int argc, char **argv)
{
    simulator_config_t config;
    uint64_t seed;
    int parse_result;

    config_set_defaults(&config);
    parse_result = config_parse_args(argc, argv, &config);
    if (parse_result > 0) {
        return 0;
    }
    if (parse_result < 0) {
        return 2;
    }

    seed = config.seed_provided ? config.seed : default_seed();
    if (simulator_run(&config, seed) != 0) {
        return 1;
    }
    return 0;
}
