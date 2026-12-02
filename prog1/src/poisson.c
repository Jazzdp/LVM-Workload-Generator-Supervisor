#include "poisson.h"

#include <math.h>

static uint64_t splitmix64(uint64_t *value)
{
    uint64_t z;

    *value += UINT64_C(0x9E3779B97F4A7C15);
    z = *value;
    z = (z ^ (z >> 30)) * UINT64_C(0xBF58476D1CE4E5B9);
    z = (z ^ (z >> 27)) * UINT64_C(0x94D049BB133111EB);
    return z ^ (z >> 31);
}

void rng_seed(uint64_t seed, uint64_t *state)
{
    *state = splitmix64(&seed);
    if (*state == 0) {
        *state = UINT64_C(0xA0761D6478BD642F);
    }
}

uint64_t rng_next(uint64_t *state)
{
    uint64_t value = *state;

    value ^= value >> 12;
    value ^= value << 25;
    value ^= value >> 27;
    *state = value;
    return value * UINT64_C(0x2545F4914F6CDD1D);
}

uint64_t rng_bounded(uint64_t *state, uint64_t bound)
{
    uint64_t threshold;
    uint64_t value;

    if (bound <= 1) {
        return 0;
    }
    threshold = (uint64_t)(-bound) % bound;
    do {
        value = rng_next(state);
    } while (value < threshold);
    return value % bound;
}

void rng_fill_bytes(uint64_t *state, unsigned char *buffer, size_t length)
{
    size_t index = 0;

    while (index < length) {
        uint64_t value = rng_next(state);
        size_t byte_index;

        for (byte_index = 0; byte_index < sizeof(value) && index < length;
             ++byte_index, ++index) {
            buffer[index] = (unsigned char)(value & UINT64_C(0xff));
            value >>= 8;
        }
    }
}

double poisson_interarrival_seconds(uint64_t *state, double rate)
{
    const double scale = 1.0 / 9007199254740992.0;
    double uniform = ((double)(rng_next(state) >> 11) + 0.5) * scale;

    return -log(uniform) / rate;
}
