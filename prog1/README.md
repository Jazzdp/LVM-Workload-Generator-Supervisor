# Multithreaded File-System Activity Simulator

This C11 program generates real file creation and deletion events in one
dedicated Linux directory. Two POSIX worker threads independently simulate
creation and deletion. It does not monitor disk usage or manage LVM volumes;
those responsibilities belong to a separate supervisor.

## Architecture

- `src/main.c` parses and validates configuration, selects the random seed, and
  starts the simulation.
- `src/config.c` supplies defaults and command-line validation.
- `src/poisson.c` implements independent xorshift-based random streams and
  exponential inter-arrival times.
- `src/file_manager.c` performs safe directory-relative file operations and
  maintains the registry of files created by this run.
- `src/simulator.c` schedules the workers, synchronizes statistics, handles
  shutdown, and prints logs and the final summary.
- Public types and declarations are in `include/`.

The target directory is created if it does not exist. It must not be a symbolic
link, and the program only chooses files in its own registry for deletion.
Files are opened with `O_EXCL`; deletion checks the registered device and inode
before using `unlinkat`. Use a dedicated directory and do not concurrently
replace or modify simulator files from another process.

## Build

On Linux with GCC and POSIX threads:

```sh
make
```

Equivalent direct build:

```sh
gcc -std=c11 -Wall -Wextra -Wpedantic -O2 -Iinclude \
  src/main.c src/config.c src/simulator.c src/poisson.c src/file_manager.c \
  -o simulator -pthread -lm
```

Use `make clean` to remove generated object files and the executable. `make run`
starts a simulation using the default configuration.

## Usage

```sh
./simulator --dir ./simulation_data \
  --lambda-create 0.5 --lambda-delete 0.2 \
  --min-size 4096 --max-size 16384 --duration 120
```

Options:

| Option | Meaning | Default |
| --- | --- | --- |
| `--dir PATH` | Dedicated target directory | `./simulation_data` |
| `--lambda-create RATE` | Mean creation events per second | `0.5` |
| `--lambda-delete RATE` | Mean deletion events per second | `0.2` |
| `--min-size BYTES` | Smallest generated file | `4096` |
| `--max-size BYTES` | Largest generated file | `16384` |
| `--duration SECONDS` | Runtime before automatic shutdown | `120` |
| `--seed INTEGER` | Reproducible seed; independent streams are derived for each worker | generated |
| `--max-files COUNT` | Maximum files tracked by the registry | `10000` |
| `--help` | Print usage | |

Rates and sizes must be positive, the maximum size must not be smaller than the
minimum, and the maximum registry size must be positive. Press Ctrl+C to stop
early. The handler only sets a `sig_atomic_t` flag; the main thread requests
shutdown and wakes both workers, which are joined before resources are released.

## Probability model

For a homogeneous Poisson process with rate `lambda` events per second, the
number of events in an interval of length `t` has mean `lambda * t`. The
inter-arrival time is exponentially distributed. Each worker samples:

```text
T = -ln(U) / lambda
```

where `U` is strictly between zero and one. This produces the appropriate
stochastic spacing; the workers do not use fixed sleeps or random integer
intervals. Each thread owns a separate PRNG state. Supplying `--seed` makes a
run repeatable, although thread scheduling can still change which files are
selected for deletion.

## Synchronization and file safety

The registry has its own mutex. A deletion worker marks its chosen entry while
holding that lock, then performs filesystem operations without holding it; a
file cannot be selected for deletion twice. Statistics and shutdown state use
the simulator mutex, and a condition variable allows workers to sleep until an
event or be woken during shutdown. Log output is serialized separately.

Files are created relative to an open directory descriptor using unique names,
`O_CREAT | O_EXCL`, and restrictive permissions. Generated contents are written
in bounded chunks. Only registered names are considered for deletion, and
device/inode checks reject replaced files. The simulator intentionally does not
remove files left in the directory when it exits.

## Testing plan

Build first with `make`, then run:

1. Creation-heavy run: `./simulator --lambda-create 3 --lambda-delete 0.01 --duration 10`
2. Deletion-heavy run: use a pre-populated simulator directory and a high delete
   rate, for example `--lambda-create 0.05 --lambda-delete 3 --duration 10`.
3. Simultaneous events: use the default rates or comparable non-zero rates.
4. High creation/deletion rates: try `--lambda-create 20 --lambda-delete 20`.
5. Empty directory: run with a new `--dir`; confirm deletion events report that
   no registered files are available.
6. Invalid configuration: try `--lambda-create 0`, `--min-size 0`, or a maximum
   size smaller than the minimum; each must be rejected.
7. Graceful interruption: start a long run and press Ctrl+C; confirm the summary
   is printed.
8. Disk-full handling: use a controlled, size-limited test filesystem; confirm
   creation failures are logged and counted.
9. Deletion safety: place an unrelated file in the target directory and verify
   it remains untouched after the run.
10. Statistical sanity: run many trials with a fixed duration and seed variation;
    compare mean event counts to `lambda * duration` (allowing normal sampling
    variation).

Disk-full behavior depends on the test environment and is not exercised by the
standard test commands above.

## Limitations

The registry is in-memory and covers only the current process run. The project
assumes a dedicated directory without external processes modifying or replacing
simulator files during the run. Rates are constant for the duration, and this
academic simulator does not attempt to model storage capacity, LVM, or inotify.
