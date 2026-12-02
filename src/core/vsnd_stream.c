#include "vsnd_stream.h"

#include <errno.h>

void vsnd_stream_init(struct vsnd_stream *s, uint32_t id, enum vsnd_direction dir,
                      const struct vsnd_stream_ops *ops, void *device)
{
    *s = (struct vsnd_stream){
        .id = id, .direction = dir, .state = VSND_IDLE,
        .next_ticket = 1, .ops = ops, .device = device
    };
}

static void clear_stream(struct vsnd_stream *s)
{
    s->state = VSND_IDLE;
    s->params = (struct vsnd_params){0};
    s->position = 0;
    s->inflight = 0;
    s->oldest_ticket = 0;
}

int vsnd_stream_apply(struct vsnd_stream *s, enum vsnd_action action,
                      const struct vsnd_params *params)
{
    enum vsnd_request code;
    enum vsnd_state state;
    uint64_t next_ticket = s->next_ticket;

    switch (action) {
    case VSND_CONFIGURE:
        if (s->state != VSND_IDLE || params == NULL ||
            params->buffer_bytes == 0 || params->period_bytes == 0 ||
            params->buffer_bytes % params->period_bytes != 0)
            return EINVAL;
        code = VSND_PCM_SET_PARAMS;
        state = VSND_CONFIGURED;
        break;
    case VSND_PREPARE: {
        if (s->state != VSND_CONFIGURED)
            return EINVAL;
        /* Start at offset zero and keep tickets distinct across prepares. */
        const uint32_t periods = s->params.buffer_bytes / s->params.period_bytes;
        const uint64_t offset = (next_ticket - 1) % periods;
        if (offset != 0) {
            const uint64_t skip = periods - offset;
            if (UINT64_MAX - next_ticket <= skip)
                return EOVERFLOW;
            next_ticket += skip;
        }
        code = VSND_PCM_PREPARE;
        state = VSND_PREPARED;
        break;
    }
    case VSND_START:
        if (s->state != VSND_PREPARED)
            return EINVAL;
        code = VSND_PCM_START;
        state = VSND_RUNNING;
        break;
    case VSND_STOP:
        if (s->state != VSND_RUNNING)
            return EINVAL;
        code = VSND_PCM_STOP;
        state = VSND_STOPPED;
        break;
    case VSND_RELEASE:
        if (s->state != VSND_PREPARED && s->state != VSND_STOPPED)
            return EINVAL;
        code = VSND_PCM_RELEASE;
        state = VSND_IDLE;
        break;
    case VSND_RESET:
        clear_stream(s);
        return 0;
    default:
        return EINVAL;
    }

    if (s->ops == NULL || s->ops->control == NULL)
        return EINVAL;
    const int rc = s->ops->control(s->device, s->id, code,
                                  action == VSND_CONFIGURE ? params : NULL);
    if (rc != 0)
        return rc;

    if (action == VSND_RELEASE)
        clear_stream(s);
    if (action == VSND_CONFIGURE)
        s->params = *params;
    s->state = state;
    s->next_ticket = next_ticket;
    return 0;
}

int vsnd_stream_submit(struct vsnd_stream *s)
{
    if (s->state != VSND_PREPARED && s->state != VSND_RUNNING)
        return EINVAL;
    const uint32_t bytes = s->params.period_bytes;
    const uint32_t periods = s->params.buffer_bytes / bytes;
    if (s->inflight >= VSND_MAX_INFLIGHT || s->inflight >= periods)
        return EAGAIN;

    const uint64_t ticket = s->next_ticket;
    if (ticket == UINT64_MAX)
        return EOVERFLOW;
    if (s->ops->submit == NULL)
        return EINVAL;
    const uint32_t offset = (uint32_t)((ticket - 1) % periods) * bytes;
    const int rc = s->ops->submit(s->device, s->id, offset, bytes, ticket);
    if (rc != 0)
        return rc;

    if (s->inflight == 0)
        s->oldest_ticket = ticket;
    ++s->inflight;
    ++s->next_ticket;
    return 0;
}

int vsnd_stream_complete(struct vsnd_stream *s, uint64_t ticket, enum vsnd_status status)
{
    if (s->inflight == 0 || ticket != s->oldest_ticket)
        return EINVAL;

    --s->inflight;
    s->oldest_ticket = s->inflight == 0 ? 0 : ticket + 1;
    if (s->state == VSND_STOPPED)
        return 0;
    if (status != VSND_S_OK &&
        (s->direction != VSND_OUTPUT || s->state != VSND_RUNNING))
        return EIO;

    s->position = (s->position + s->params.period_bytes) % s->params.buffer_bytes;
    if (s->ops->done != NULL)
        s->ops->done(s->device, s->id, s->position);
    return status == VSND_S_OK ? 0 : EIO;
}
