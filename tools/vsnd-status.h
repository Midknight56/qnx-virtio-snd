#ifndef VSND_STATUS_H
#define VSND_STATUS_H

#include <stdint.h>

struct vsnd_playback_status {
    uint64_t formats;
    uint32_t rates;
    uint32_t device;
    uint32_t min_rate;
    uint32_t max_rate;
    uint32_t min_channels;
    uint32_t max_channels;
};

#ifdef __QNXNTO__
#include <devctl.h>
/* The control handler takes its buffer size from the request payload. */
#define VSND_GET_PLAYBACK __DIOTF(_DCMD_MISC, 0xd5, struct vsnd_playback_status)
#endif

#endif
