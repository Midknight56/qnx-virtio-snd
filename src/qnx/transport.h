#ifndef VSND_TRANSPORT_H
#define VSND_TRANSPORT_H
#include "vsnd_proto.h"
#include <stdbool.h>

struct vsnd_transport;
struct vsnd_counts { uint32_t jacks, streams, chmaps; };
struct vsnd_segment {
    uint64_t physical;
    uint32_t bytes;
    bool device_writes;
};

/* 5-C owns all calls. The skeleton implements discovery, negotiation,
 * config, reset and close. Each int result is zero or a positive errno.
 * The caller serializes transport access. Use a fresh handle after close. */
int vsnd_find(unsigned instance, struct vsnd_transport **out);
int vsnd_features(struct vsnd_transport *t, uint64_t wanted, uint64_t *accepted);
int vsnd_config(struct vsnd_transport *t, struct vsnd_counts *out);
int vsnd_reset(struct vsnd_transport *t);
void vsnd_close(struct vsnd_transport *t);

/* Make all queues before ready. Actual capacity may be below the request. */
int vsnd_make_queue(struct vsnd_transport *t, enum vsnd_queue queue,
                    uint16_t requested, uint16_t *actual);
int vsnd_ready(struct vsnd_transport *t);
/* Device readable segments precede writable ones. Buffers remain pinned
 * until used or reset. A successful add takes the cookie, used returns it.
 * EAGAIN means no room on add, or no completion on used. */
int vsnd_add(struct vsnd_transport *t, enum vsnd_queue queue,
             const struct vsnd_segment *segments, size_t count, void *cookie);
int vsnd_notify(struct vsnd_transport *t, enum vsnd_queue queue);
int vsnd_used(struct vsnd_transport *t, enum vsnd_queue queue, void **cookie,
              uint32_t *written);
/* 5-C delivers callbacks in thread context. Bits 0 and 1 are queue and
 * config changes. Ack services the delivered causes. Detach drains callbacks
 * before release. Never hold a lock needed by the callback while detaching. */
typedef void (*vsnd_irq_fn)(void *ctx, unsigned causes);
int vsnd_irq_attach(struct vsnd_transport *t, vsnd_irq_fn fn, void *ctx);
void vsnd_irq_ack(struct vsnd_transport *t, unsigned causes);
void vsnd_irq_detach(struct vsnd_transport *t);
bool vsnd_needs_reset(struct vsnd_transport *t);
#endif
