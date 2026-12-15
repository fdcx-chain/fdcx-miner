/*
    libfdcxminer - fdcxminer as a shared library for programs that mine themselves.

    Built with -DMINER_LIBRARY=ON. One miner per process: start, stats and stop
    come from the host, the miner runs on its own threads. Texts are UTF-8.
*/

#pragma once

#if defined(_WIN32)
#if defined(FDCXMINER_BUILD)
#define FDCXMINER_EXPORT __declspec(dllexport)
#else
#define FDCXMINER_EXPORT __declspec(dllimport)
#endif
#define FDCXMINER_CALL __cdecl
#else
#define FDCXMINER_EXPORT __attribute__((visibility("default")))
#define FDCXMINER_CALL
#endif

#define FDCXMINER_API_VERSION 4

#ifdef __cplusplus
extern "C" {
#endif

/* State of the miner in fdcxminer_stats_t. */
#define FDCXMINER_STOPPED 0     /* not started, or stopped */
#define FDCXMINER_CONNECTING 1  /* started, waiting for the pool or node */
#define FDCXMINER_MINING 2      /* GPUs are mining */
#define FDCXMINER_ENDED 3       /* gave up (no pool left, or a GPU error); the host calls fdcxminer_stop */

typedef struct
{
    int state;
    double hashrate; /* hashes per second of all GPUs */
    unsigned accepted;
    unsigned rejected;
    unsigned failed;
    unsigned wasted;
} fdcxminer_stats_t;

/* One mining GPU in fdcxminer_gpus. Sensors are 0 where the driver tells nothing
   (NVML for NVIDIA, ADL or sysfs for AMD; none on macOS). */
typedef struct
{
    int device;      /* index of fdcxminer_devices */
    double hashrate; /* hashes per second */
    int temperature; /* degrees Celsius */
    int fan;         /* percent */
    double power;    /* watts */
    unsigned accepted;
    unsigned rejected;
    int paused;      /* 1 while the host paused it, or the miner did (overheating, no memory) */
} fdcxminer_gpu_t;

/* Log line of the miner, without colors and line end. Called on miner threads. */
typedef void(FDCXMINER_CALL* fdcxminer_log_t)(const char* line);

FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_api(void); /* FDCXMINER_API_VERSION */
FDCXMINER_EXPORT const char* FDCXMINER_CALL fdcxminer_version(void); /* version of fdcxminer, like 0.20.0 */

/* Where log lines go, NULL drops them. Set it before fdcxminer_start. */
FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_log(fdcxminer_log_t log);

/* GPUs OpenCL finds, one line each: index TAB name TAB memory bytes TAB 1 when it shares system memory, else 0.
   Returns the length of all lines with the closing zero; buffer gets as much as fits, it may be NULL. */
FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_devices(char* buffer, int size);

/* Starts mining.
   pool: stratum+tls://<address>[.<worker>]@host:port (TLS, the certificate is checked against the
         root certificates of the system), stratum+tcp:// (plain) or gbt://user:password@host:port
   wallet: payout address for gbt:// solo mining, empty for a pool
   devices: GPU indexes of fdcxminer_devices separated by commas, empty takes every GPU with own memory
   lowcpu: 1 sleeps to the kernel time between launches (about 6% CPU), 0 runs them back-to-back (one CPU core)
   Returns 0 when started, else 1 and the reason in error. */
FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_start(
    const char* pool, const char* wallet, const char* devices, int lowcpu, char* error, int errorsize);

/* Stops mining and closes the pool connection. Blocks for some seconds, so the host calls it
   outside of its user interface thread. */
FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_stop(void);

/* State and numbers of the last second. Returns the state. */
FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_stats(fdcxminer_stats_t* stats);

/* Numbers of the last second for each mining GPU. Fills up to count entries of list,
   returns how many GPUs mine (0 when stopped). */
FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_gpus(fdcxminer_gpu_t* list, int count);

/* Pauses (1) or resumes (0) one mining GPU, index of fdcxminer_devices. A resumed GPU takes the
   current job at once. Returns 0, or 1 when that GPU does not mine in this start. */
FDCXMINER_EXPORT int FDCXMINER_CALL fdcxminer_pause(int device, int paused);

/* Stops a running miner and the network thread of the library. The host calls it once before
   it ends or unloads the library; a later fdcxminer_start works again. */
FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_shutdown(void);

/* Switches low-CPU pacing of the running miner, see lowcpu of fdcxminer_start. */
FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_lowcpu(int lowcpu);

/* Percent of time the GPUs work, 10 to 100 (default), other numbers take the nearest of these.
   Below 100 a GPU rests between its launches: less hashrate, heat and fan noise. Works at any time,
   before a start and while mining, where the next launch takes it; it is kept until set again.
   Since fdcxminer 0.21.0: a host that also loads older libraries looks this function up by name. */
FDCXMINER_EXPORT void FDCXMINER_CALL fdcxminer_set_usage(int percent);

#ifdef __cplusplus
}
#endif
