/*
 * sys/time.h - freestanding subset for the UEFI build.
 *
 * get_time_us() in utils.c is the game's only clock; on the firmware build
 * it lands on the UEFI runtime time service (config/bare/uefi/crt.c).
 */
#ifndef SHIM_SYS_TIME_H_
#define SHIM_SYS_TIME_H_ 1

#ifdef __cplusplus
extern "C" {
#endif

typedef long long time_t;
typedef long      suseconds_t;

struct timeval {
    time_t     tv_sec;
    suseconds_t tv_usec;
};

int gettimeofday(struct timeval *tv, void *tz);

#ifdef __cplusplus
}
#endif

#endif /* SHIM_SYS_TIME_H_ */
