#ifndef VSND_FAKE_DEVICE_H
#define VSND_FAKE_DEVICE_H

#include "vsnd_stream.h"

struct vsnd_fake_device {
    int control_error, submit_error;
    unsigned control_calls, submit_calls, done_calls;
    enum vsnd_request control_code;
    uint32_t control_stream, submit_stream, done_stream;
    int has_params;
    struct vsnd_params params;
    uint32_t offset, bytes, position;
    uint64_t ticket;
};

extern const struct vsnd_stream_ops vsnd_fake_ops;

#endif
