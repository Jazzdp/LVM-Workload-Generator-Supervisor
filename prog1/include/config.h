#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    const char *directory;
    double lambda_create;
    double lambda_delete;
    uint64_t min_size;
    uint64_t max_size;
    unsigned int duration_seconds;
    uint64_t seed;
    int seed_provided;
    size_t max_files;
} simulator_config_t;

void config_set_defaults(simulator_config_t *config);
int config_parse_args(int argc, char **argv, simulator_config_t *config);
void config_print_usage(const char *program_name);

#endif
