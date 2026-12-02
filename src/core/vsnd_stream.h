#ifndef VSND_STREAM_H
#define VSND_STREAM_H
#include "vsnd_proto.h"

enum vsnd_state { VSND_IDLE, VSND_CONFIGURED, VSND_PREPARED, VSND_RUNNING, VSND_STOPPED };
enum { VSND_MAX_INFLIGHT = 4 };
enum vsnd_action { VSND_CONFIGURE, VSND_PREPARE, VSND_START, VSND_STOP, VSND_RELEASE, VSND_RESET };

/* 5-B drives these hooks. 5-B supplies a fake, 5-D and 5-E supply real hooks.
 * control completes synchronously. submit transfers a single period. done
 * reports a period that advanced the position. Hooks must not reenter this stream. */
struct vsnd_stream_ops {
    int (*control)(void *device, uint32_t stream, enum vsnd_request code,
                   const struct vsnd_params *params);
    int (*submit)(void *device, uint32_t stream, uint32_t offset,
                  uint32_t bytes, uint64_t ticket);
    void (*done)(void *device, uint32_t stream, uint32_t position);
};

struct vsnd_stream {
    uint32_t id;
    enum vsnd_direction direction;
    enum vsnd_state state;
    struct vsnd_params params;
    uint32_t position;
    uint32_t inflight;      /* periods submitted and not yet completed */
    uint64_t next_ticket;   /* ticket of the next submit */
    uint64_t oldest_ticket; /* ticket the next completion must carry */
    const struct vsnd_stream_ops *ops;
    void *device;
};

/* 5-B implements these calls. Caller serializes access. Return zero or errno.
 * params is required only for CONFIGURE. RESET follows a transport reset and
 * invalidates pending tickets. Position counts completed bytes modulo buffer
 * size. Up to VSND_MAX_INFLIGHT periods may be outstanding; submit returns
 * EAGAIN when full. The device completes them in order: only a completion
 * carrying oldest_ticket can move the position. A stale one never moves it.
 * A running output stream advances even when that completion returns EIO. */
void vsnd_stream_init(struct vsnd_stream *s, uint32_t id, enum vsnd_direction dir,
                      const struct vsnd_stream_ops *ops, void *device);
int vsnd_stream_apply(struct vsnd_stream *s, enum vsnd_action action,
                      const struct vsnd_params *params);
int vsnd_stream_submit(struct vsnd_stream *s);
int vsnd_stream_complete(struct vsnd_stream *s, uint64_t ticket, enum vsnd_status status);
#endif
