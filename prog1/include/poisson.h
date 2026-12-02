#ifndef POISSON_H
#define POISSON_H

#include <stddef.h>
#include <stdint.h>

void rng_seed(uint64_t seed, uint64_t *state);
uint64_t rng_next(uint64_t *state);
uint64_t rng_bounded(uint64_t *state, uint64_t bound);
void rng_fill_bytes(uint64_t *state, unsigned char *buffer, size_t length);

/* Returns an exponential inter-arrival time in seconds for rate events/sec. */
double poisson_interarrival_seconds(uint64_t *state, double rate);

#endif
