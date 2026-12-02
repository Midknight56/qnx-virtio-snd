#include "fake_device.h"

static int control(void *device, uint32_t stream, enum vsnd_request code,
                   const struct vsnd_params *params)
{
    struct vsnd_fake_device *fake = device;
    ++fake->control_calls;
    fake->control_code = code;
    fake->control_stream = stream;
    fake->has_params = params != NULL;
    if (params != NULL)
        fake->params = *params;
    return fake->control_error;
}

static int submit(void *device, uint32_t stream, uint32_t offset,
                  uint32_t bytes, uint64_t ticket)
{
    struct vsnd_fake_device *fake = device;
    ++fake->submit_calls;
    fake->submit_stream = stream;
    fake->offset = offset;
    fake->bytes = bytes;
    fake->ticket = ticket;
    return fake->submit_error;
}

static void done(void *device, uint32_t stream, uint32_t position)
{
    struct vsnd_fake_device *fake = device;
    ++fake->done_calls;
    fake->done_stream = stream;
    fake->position = position;
}

const struct vsnd_stream_ops vsnd_fake_ops = { control, submit, done };
