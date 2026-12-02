#include "check.h"
#include "../../src/qnx/pcm_cap.c"
#include <stdlib.h>

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)

enum { PERIOD = 192, RING = 2 * PERIOD, STREAM_ID = 1 };
enum { HEADER_PA = 0x1000, SAMPLES_PA = 0x2000, STATUS_PA = 0x3000 };

struct vsnd_transport {
    struct vsnd_segment segments[3];
    void *cookie;
    uint32_t written;
    bool ready;
};

struct fixture {
    struct capture_queue rx;
    struct vsnd_transport transport;
    struct vsnd_pcm_xfer header;
    struct vsnd_pcm_status status;
    unsigned reports;
    uint32_t position;
};

int vsnd_add(struct vsnd_transport *transport, enum vsnd_queue queue,
             const struct vsnd_segment *segments, size_t count, void *cookie)
{
    CHECK(queue == VSND_RXQ);
    CHECK(count == 3);
    CHECK(transport->cookie == NULL);
    for (size_t i = 0; i < count; ++i)
        transport->segments[i] = segments[i];
    transport->cookie = cookie;
    return 0;
}

int vsnd_used(struct vsnd_transport *transport, enum vsnd_queue queue,
              void **cookie, uint32_t *written)
{
    CHECK(queue == VSND_RXQ);
    if (!transport->ready)
        return EAGAIN;
    *cookie = transport->cookie;
    *written = transport->written;
    transport->cookie = NULL;
    transport->ready = false;
    return 0;
}

static int control(void *device, uint32_t stream, enum vsnd_request code,
                   const struct vsnd_params *params)
{
    (void)device;
    REQUIRE(stream == STREAM_ID);
    CHECK((code == VSND_PCM_SET_PARAMS) == (params != NULL));
    return 0;
}

static void report(void *device, uint32_t stream, uint32_t position)
{
    struct fixture *f = device;
    REQUIRE(stream == STREAM_ID);
    ++f->reports;
    f->position = position;
}

static int submit(void *device, uint32_t stream, uint32_t offset,
                  uint32_t bytes, uint64_t ticket)
{
    struct fixture *f = device;
    return capture_submit(&f->rx, stream, offset, bytes, ticket);
}

static const struct vsnd_stream_ops ops = {control, submit, report};

static void open_input(struct fixture *f)
{
    const struct vsnd_params params = {
        .buffer_bytes = RING, .period_bytes = PERIOD, .channels = 2,
        .format = VSND_FMT_S16, .rate = VSND_RATE_48000,
    };
    REQUIRE(vsnd_stream_apply(&f->rx.stream, VSND_CONFIGURE, &params) == 0);
    REQUIRE(vsnd_stream_apply(&f->rx.stream, VSND_PREPARE, NULL) == 0);
    REQUIRE(vsnd_stream_submit(&f->rx.stream) == 0);
    REQUIRE(vsnd_stream_apply(&f->rx.stream, VSND_START, NULL) == 0);
}

static void check_chain(const struct fixture *f, uint32_t offset)
{
    const struct vsnd_segment *segments = f->transport.segments;
    REQUIRE(vsnd_get32(f->header.stream_id) == STREAM_ID);
    REQUIRE(segments[0].physical == HEADER_PA);
    REQUIRE(segments[0].bytes == sizeof f->header && !segments[0].device_writes);
    REQUIRE(segments[1].physical == SAMPLES_PA + offset);
    REQUIRE(segments[1].bytes == PERIOD && segments[1].device_writes);
    REQUIRE(segments[2].physical == STATUS_PA);
    REQUIRE(segments[2].bytes == sizeof f->status && segments[2].device_writes);
}

static int return_input(struct fixture *f, uint32_t written, enum vsnd_status status)
{
    f->status.status = vsnd_put32(status);
    f->transport.written = written;
    f->transport.ready = true;
    return capture_reap(&f->rx);
}

static void close_input(struct fixture *f)
{
    REQUIRE(vsnd_stream_apply(&f->rx.stream, VSND_STOP, NULL) == 0);
    if (f->transport.cookie != NULL)
        REQUIRE(return_input(f, sizeof f->status, VSND_S_OK) == 0);
    REQUIRE(vsnd_stream_apply(&f->rx.stream, VSND_RELEASE, NULL) == 0);
}

int main(void)
{
    struct fixture f = {0};
    f.rx.transport = &f.transport;
    f.rx.header = &f.header;
    f.rx.status = &f.status;
    f.rx.header_pa = HEADER_PA;
    f.rx.samples_pa = SAMPLES_PA;
    f.rx.status_pa = STATUS_PA;
    vsnd_stream_init(&f.rx.stream, STREAM_ID, VSND_INPUT, &ops, &f);

    open_input(&f);
    check_chain(&f, 0);
    CHECK(vsnd_stream_submit(&f.rx.stream) == EAGAIN);
    CHECK(capture_reap(&f.rx) == EAGAIN);
    CHECK(f.reports == 0);
    const uint32_t full = PERIOD + sizeof f.status;
    CHECK(return_input(&f, full, VSND_S_OK) == 0);
    CHECK(f.reports == 1 && f.position == PERIOD);
    CHECK(vsnd_stream_submit(&f.rx.stream) == 0);
    check_chain(&f, PERIOD);
    CHECK(return_input(&f, full, VSND_S_OK) == 0);
    CHECK(f.reports == 2 && f.position == 0);
    CHECK(vsnd_stream_submit(&f.rx.stream) == 0);
    check_chain(&f, 0);
    close_input(&f);
    CHECK(f.reports == 2);

    /* Each invalid return consumes the buffer without reporting a period. */
    const struct {
        uint32_t written;
        enum vsnd_status status;
    } invalid[] = {
        {full - 1, VSND_S_OK},
        {full + 1, VSND_S_OK},
        {full, VSND_S_IO_ERR},
    };
    for (size_t i = 0; i < sizeof invalid / sizeof invalid[0]; ++i) {
        open_input(&f);
        check_chain(&f, 0);
        CHECK(return_input(&f, invalid[i].written, invalid[i].status) == EIO);
        CHECK(f.reports == 2 && f.rx.stream.position == 0 && f.rx.stream.inflight == 0);
        close_input(&f);
    }
    open_input(&f);
    check_chain(&f, 0);
    CHECK(return_input(&f, full, VSND_S_OK) == 0);
    CHECK(f.reports == 3 && f.position == PERIOD);
    close_input(&f);
    puts("PASS: capture chain, wrap, short return, flush and reopen");
    return 0;
}
