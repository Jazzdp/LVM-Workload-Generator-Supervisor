#define _POSIX_C_SOURCE 200809L

#include "config.h"

#include <getopt.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int parse_u64(const char *text, uint64_t *value)
{
    char *end = NULL;
    unsigned long long parsed;

    if (text == NULL || text[0] == '\0' || text[0] == '-') {
        return -1;
    }

    errno = 0;
    parsed = strtoull(text, &end, 10);
    if (errno == ERANGE || end == text || *end != '\0') {
        return -1;
    }

    *value = (uint64_t)parsed;
    return 0;
}

static int parse_rate(const char *text, double *value)
{
    char *end = NULL;
    double parsed;

    if (text == NULL || text[0] == '\0') {
        return -1;
    }

    parsed = strtod(text, &end);
    if (end == text || *end != '\0' || !isfinite(parsed) || parsed <= 0.0) {
        return -1;
    }

    *value = parsed;
    return 0;
}

void config_set_defaults(simulator_config_t *config)
{
    config->directory = "./simulation_data";
    config->lambda_create = 0.5;
    config->lambda_delete = 0.2;
    config->min_size = 4096;
    config->max_size = 16384;
    config->duration_seconds = 120;
    config->seed = 0;
    config->seed_provided = 0;
    config->max_files = 10000;
}

void config_print_usage(const char *program_name)
{
    printf("Usage: %s [options]\n"
           "  --dir PATH             Target directory (default: ./simulation_data)\n"
           "  --lambda-create RATE   Creation rate in events/second (default: 0.5)\n"
           "  --lambda-delete RATE   Deletion rate in events/second (default: 0.2)\n"
           "  --min-size BYTES       Minimum generated file size (default: 4096)\n"
           "  --max-size BYTES       Maximum generated file size (default: 16384)\n"
           "  --duration SECONDS     Simulation duration (default: 120)\n"
           "  --seed INTEGER         Reproducible random seed (optional)\n"
           "  --max-files COUNT      Maximum registered files (default: 10000)\n"
           "  --help                 Show this help\n",
           program_name);
}

int config_parse_args(int argc, char **argv, simulator_config_t *config)
{
    static const struct option options[] = {
        {"dir", required_argument, NULL, 'd'},
        {"lambda-create", required_argument, NULL, 'c'},
        {"lambda-delete", required_argument, NULL, 'x'},
        {"min-size", required_argument, NULL, 'm'},
        {"max-size", required_argument, NULL, 'M'},
        {"duration", required_argument, NULL, 't'},
        {"seed", required_argument, NULL, 's'},
        {"max-files", required_argument, NULL, 'f'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0}
    };
    int option;

    while ((option = getopt_long(argc, argv, "", options, NULL)) != -1) {
        uint64_t parsed;

        switch (option) {
        case 'd':
            if (optarg[0] == '\0') {
                fprintf(stderr, "Error: --dir must not be empty.\n");
                return -1;
            }
            config->directory = optarg;
            break;
        case 'c':
            if (parse_rate(optarg, &config->lambda_create) != 0) {
                fprintf(stderr, "Error: --lambda-create must be finite and greater than zero.\n");
                return -1;
            }
            break;
        case 'x':
            if (parse_rate(optarg, &config->lambda_delete) != 0) {
                fprintf(stderr, "Error: --lambda-delete must be finite and greater than zero.\n");
                return -1;
            }
            break;
        case 'm':
        case 'M':
            if (parse_u64(optarg, &parsed) != 0 || parsed == 0 || parsed > SIZE_MAX) {
                fprintf(stderr, "Error: file sizes must be positive values representable by size_t.\n");
                return -1;
            }
            if (option == 'm') {
                config->min_size = parsed;
            } else {
                config->max_size = parsed;
            }
            break;
        case 't':
            if (parse_u64(optarg, &parsed) != 0 || parsed == 0 || parsed > UINT_MAX) {
                fprintf(stderr, "Error: --duration must be between 1 and %u seconds.\n", UINT_MAX);
                return -1;
            }
            config->duration_seconds = (unsigned int)parsed;
            break;
        case 's':
            if (parse_u64(optarg, &config->seed) != 0) {
                fprintf(stderr, "Error: --seed must be an unsigned integer.\n");
                return -1;
            }
            config->seed_provided = 1;
            break;
        case 'f':
            if (parse_u64(optarg, &parsed) != 0 || parsed == 0 || parsed > SIZE_MAX) {
                fprintf(stderr, "Error: --max-files must be a positive value representable by size_t.\n");
                return -1;
            }
            config->max_files = (size_t)parsed;
            break;
        case 'h':
            config_print_usage(argv[0]);
            return 1;
        default:
            config_print_usage(argv[0]);
            return -1;
        }
    }

    if (optind != argc) {
        fprintf(stderr, "Error: unexpected argument '%s'.\n", argv[optind]);
        config_print_usage(argv[0]);
        return -1;
    }
    if (config->max_size < config->min_size) {
        fprintf(stderr, "Error: --max-size must be greater than or equal to --min-size.\n");
        return -1;
    }
    return 0;
}
