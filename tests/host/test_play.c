#include "check.h"
#include "fake_device.h"
#include "../../src/qnx/pcm_play.c"

static int play_complete(struct vsnd_stream *stream, uint64_t ticket,
                         const struct vsnd_pcm_status *reply, uint32_t written)
{
    return vsnd_stream_complete(stream, ticket, play_count_return(NULL, reply, written));
}

static int test_params(void)
{
    const struct vsnd_pcm_info offer = {
        .formats = vsnd_put64((UINT64_C(1) << VSND_FMT_S16) | (UINT64_C(1) << VSND_FMT_S32)),
        .rates = vsnd_put64(UINT64_C(1) << VSND_RATE_48000),
        .direction = VSND_OUTPUT, .channels_min = 1, .channels_max = 2
    };
    struct vsnd_params params;

    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 512, 3, &params) == 0);
    CHECK(params.buffer_bytes == 1536 && params.period_bytes == 512);
    CHECK(params.format == VSND_FMT_S16 && params.rate == VSND_RATE_48000 &&
          params.channels == 2 && params.features == 0);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 512, 2, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 514, 3, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S32, VSND_RATE_48000, 2, 516, 3, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S32, VSND_RATE_48000, 1, 516, 3, &params) == 0);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 512, 1, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 0, 3, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 2, 512, UINT32_MAX, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S8, VSND_RATE_48000, 2, 512, 3, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_44100, 2, 512, 3, &params) == EINVAL);
    CHECK(play_params(&offer, VSND_FMT_S16, VSND_RATE_48000, 3, 516, 3, &params) == EINVAL);
    return 0;
}

static int test_counters(void)
{
    struct play_counters counters = {0};
    const struct vsnd_params params = {
        .buffer_bytes = 1008, .period_bytes = 252,
        .channels = 1, .format = VSND_FMT_S16, .rate = VSND_RATE_22050
    };
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };
    const struct vsnd_pcm_status bad = { .status = vsnd_put32(VSND_S_IO_ERR) };
    const struct vsnd_pcm_status flushed = {
        .status = vsnd_put32(VSND_S_OK), .latency_bytes = vsnd_put32(252)
    };

    CHECK(counters.submitted == 0 && counters.ok == 0 && counters.errors == 0 &&
          counters.dma == 0 && counters.prepares == 0 && counters.bytes == 0);
    play_count_prepare(&counters, &params, 22050);
    for (unsigned period = 0; period < 4; ++period)
        play_count_submit(&counters, params.period_bytes);
    CHECK(play_count_return(&counters, &good, sizeof good) == VSND_S_OK);
    CHECK(play_count_return(&counters, &bad, sizeof bad) == VSND_S_IO_ERR);
    CHECK(play_count_return(&counters, &good, sizeof good - 1) == VSND_S_IO_ERR);
    CHECK(play_count_return(&counters, &flushed, sizeof flushed) == VSND_S_IO_ERR);
    play_count_dma(&counters);
    play_count_dma(&counters);
    CHECK(counters.rate == 22050 && counters.period_bytes == 252 &&
          counters.period_frames == 126 && counters.buffer_frames == 504);

    const struct vsnd_params next = {
        .buffer_bytes = 4096, .period_bytes = 1024,
        .channels = 2, .format = VSND_FMT_S32, .rate = VSND_RATE_44100
    };
    play_count_prepare(&counters, &next, 44100);
    play_count_submit(&counters, next.period_bytes);
    CHECK(play_count_return(&counters, &good, sizeof good) == VSND_S_OK);
    play_count_dma(&counters);
    CHECK(counters.submitted == 5 && counters.ok == 2 && counters.errors == 3 &&
          counters.dma == 3 && counters.prepares == 2 && counters.bytes == 2032);
    CHECK(counters.rate == 44100 && counters.period_bytes == 1024 &&
          counters.period_frames == 128 && counters.buffer_frames == 512);
    puts("PASS: playback counters keep totals across prepares and count returned errors");
    return 0;
}

static int test_error_completion(void)
{
    struct vsnd_fake_device device = {0};
    struct vsnd_stream stream;
    const struct vsnd_params params = {
        .buffer_bytes = 1008, .period_bytes = 252,
        .channels = 1, .format = VSND_FMT_S16, .rate = VSND_RATE_22050
    };
    const struct vsnd_pcm_status failed = { .status = vsnd_put32(VSND_S_IO_ERR) };
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };

    vsnd_stream_init(&stream, 0, VSND_OUTPUT, &vsnd_fake_ops, &device);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);
    const uint64_t failed_ticket = device.ticket;
    CHECK(play_complete(&stream, failed_ticket, &failed, sizeof failed) == EIO);
    CHECK(vsnd_stream_submit(&stream) == 0);
    if (device.offset != stream.position || device.done_calls != 1 ||
        device.position != stream.position) {
        fprintf(stderr, "FAIL: returned error: next offset %u, position %u, notices %u\n",
                device.offset, stream.position, device.done_calls);
        return 1;
    }
    CHECK(play_complete(&stream, failed_ticket, &failed, sizeof failed) == EINVAL);
    CHECK(play_complete(&stream, device.ticket, &good, sizeof good) == 0);
    CHECK(device.done_calls == 2 && stream.position == 2 * params.period_bytes);
    puts("PASS: returned error advances playback one period and keeps the next offset in step");
    return 0;
}

static int test_pump(void)
{
    struct vsnd_fake_device device = {0};
    struct vsnd_stream stream;
    const struct vsnd_params params = {
        .buffer_bytes = 1536, .period_bytes = 512,
        .channels = 2, .format = VSND_FMT_S16, .rate = VSND_RATE_48000
    };
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };
    const struct vsnd_pcm_status flushed = {
        .status = vsnd_put32(VSND_S_OK), .latency_bytes = vsnd_put32(256)
    };

    vsnd_stream_init(&stream, 0, VSND_OUTPUT, &vsnd_fake_ops, &device);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(play_fill(&stream, 3) == 0);
    CHECK(stream.inflight == 2 && device.submit_calls == 2 && device.offset == 512);
    CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);

    for (uint32_t i = 1; i <= 3; ++i) {
        CHECK(play_complete(&stream, i, &good, sizeof good) == 0);
        CHECK(device.done_calls == i && stream.position == (i * 512) % 1536);
        CHECK(play_fill(&stream, 3) == 0);
        CHECK(stream.inflight == 2 && device.offset == ((i + 1) * 512) % 1536);
    }

    CHECK(play_complete(&stream, 4, &flushed, sizeof flushed) == EIO);
    CHECK(play_complete(&stream, 5, &good, sizeof good - 1) == EIO);
    CHECK(device.done_calls == 5 && stream.position == 1024 && stream.inflight == 0);
    CHECK(play_fill(&stream, 3) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_STOP, NULL) == 0);
    CHECK(play_complete(&stream, 6, &good, sizeof good) == 0);
    CHECK(play_complete(&stream, 7, &flushed, sizeof flushed) == 0);
    CHECK(play_fill(&stream, 3) == 0);
    CHECK(device.done_calls == 5 && stream.position == 1024 && stream.inflight == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_RELEASE, NULL) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0 && device.offset == 0);
    CHECK(play_complete(&stream, 7, &good, sizeof good) == EINVAL);
    CHECK(device.done_calls == 5 && stream.position == 0);
    return 0;
}

static int test_refill_ready(void)
{
    struct vsnd_fake_device device = {0};
    struct vsnd_stream stream;
    const struct vsnd_params params = {
        .buffer_bytes = 1536, .period_bytes = 512,
        .channels = 2, .format = VSND_FMT_S16, .rate = VSND_RATE_48000
    };
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };

    vsnd_stream_init(&stream, 0, VSND_OUTPUT, &vsnd_fake_ops, &device);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);

    /* The only ready period is already queued. The other slot is stale. */
    CHECK(play_fill(&stream, 1) == 0);
    CHECK(stream.inflight == 1 && device.submit_calls == 1);

    /* A later check sees a second ready period without another return. */
    CHECK(play_fill(&stream, 2) == 0);
    CHECK(stream.inflight == 2 && device.submit_calls == 2 && device.offset == 512);
    CHECK(play_complete(&stream, 1, &good, sizeof good) == 0);
    CHECK(play_complete(&stream, 2, &good, sizeof good) == 0);

    /* A drained ring stays empty until new data is available. */
    CHECK(play_fill(&stream, 0) == 0);
    CHECK(stream.inflight == 0 && device.submit_calls == 2 && device.done_calls == 2);
    return 0;
}

struct service_device {
    struct vsnd_fake_device device;
    struct vsnd_stream stream;
    unsigned returned;
    bool refilled_before_second;
};

static bool service_return(void *context)
{
    struct service_device *test = context;
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };
    if (test->returned == 2)
        return false;
    if (test->returned == 1)
        test->refilled_before_second = test->device.submit_calls == 3;
    ++test->returned;
    return play_complete(&test->stream, test->returned, &good, sizeof good) == 0;
}

static void service_refill(void *context)
{
    struct service_device *test = context;
    play_fill(&test->stream, 3 - test->returned);
}

static int test_service_refill_order(void)
{
    struct service_device test = {0};
    const struct vsnd_params params = {
        .buffer_bytes = 1536, .period_bytes = 512,
        .channels = 2, .format = VSND_FMT_S16, .rate = VSND_RATE_48000
    };
    vsnd_stream_init(&test.stream, 0, VSND_OUTPUT, &vsnd_fake_ops, &test.device);
    CHECK(vsnd_stream_apply(&test.stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&test.stream, VSND_PREPARE, NULL) == 0);
    CHECK(play_fill(&test.stream, 3) == 0);
    CHECK(vsnd_stream_apply(&test.stream, VSND_START, NULL) == 0);

    /* A third ready period can replace the first return before the second is taken. */
    play_service(&test, service_return, service_refill);
    CHECK(test.device.done_calls == 2 && test.device.submit_calls == 3);
    CHECK(test.refilled_before_second);
    return 0;
}

enum { DRAIN_FRAMES = 32, DRAIN_SLOTS = 3 };

struct drain_device {
    struct vsnd_fake_device fake;
    int16_t ring[DRAIN_SLOTS][DRAIN_FRAMES];
    int16_t received[(DRAIN_SLOTS + 2) * DRAIN_FRAMES];
    unsigned frames;
    unsigned pending;
};

static int record_drain_control(void *context, uint32_t id, enum vsnd_request code,
                                const struct vsnd_params *params)
{
    struct drain_device *device = context;
    if (code == VSND_PCM_STOP)
        device->frames -= device->pending;
    return vsnd_fake_ops.control(&device->fake, id, code, params);
}

static int record_period(void *context, uint32_t id, uint32_t offset,
                         uint32_t bytes, uint64_t ticket)
{
    struct drain_device *device = context;
    const unsigned period_bytes = sizeof device->ring[0];
    if (offset >= sizeof device->ring || offset % period_bytes ||
        bytes != period_bytes)
        return EINVAL;
    const int16_t *period = device->ring[offset / period_bytes];
    if (device->frames + DRAIN_FRAMES > sizeof device->received / sizeof *period)
        return EOVERFLOW;
    for (unsigned i = 0; i < DRAIN_FRAMES; ++i)
        device->received[device->frames++] = period[i];
    device->pending = DRAIN_FRAMES;
    return vsnd_fake_ops.submit(&device->fake, id, offset, bytes, ticket);
}

static int test_drain(unsigned total)
{
    struct drain_device device = {0};
    struct vsnd_stream stream;
    struct vsnd_stream_ops ops = vsnd_fake_ops;
    ops.control = record_drain_control;
    ops.submit = record_period;
    const struct vsnd_params params = {
        .buffer_bytes = sizeof device.ring, .period_bytes = sizeof device.ring[0],
        .channels = 1, .format = VSND_FMT_S16, .rate = VSND_RATE_8000
    };
    const struct vsnd_pcm_status good = { .status = vsnd_put32(VSND_S_OK) };
    const unsigned padded_total = (total + DRAIN_FRAMES - 1) / DRAIN_FRAMES * DRAIN_FRAMES;
    unsigned written = 0;
    unsigned completed = 0;

    vsnd_stream_init(&stream, 0, VSND_OUTPUT, &ops, &device);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    while (completed * DRAIN_FRAMES < padded_total) {
        const unsigned limit = (completed + DRAIN_SLOTS) * DRAIN_FRAMES;
        while (written < total && written < limit) {
            const unsigned slot = written / DRAIN_FRAMES % DRAIN_SLOTS;
            device.ring[slot][written % DRAIN_FRAMES] = (int16_t)(written + 1);
            ++written;
        }
        CHECK(play_fill(&stream, written / DRAIN_FRAMES - completed) == 0);
        CHECK(device.frames <= written / DRAIN_FRAMES * DRAIN_FRAMES);
        if (written == total && written < padded_total) {
            /* The producer pads the last period before making it ready. */
            while (written < padded_total) {
                const unsigned slot = written / DRAIN_FRAMES % DRAIN_SLOTS;
                device.ring[slot][written % DRAIN_FRAMES] = 0;
                ++written;
            }
            CHECK(play_fill(&stream, written / DRAIN_FRAMES - completed) == 0);
        }
        if (stream.state == VSND_PREPARED)
            CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);
        if (!stream.inflight)
            break;
        ++completed;
        CHECK(play_complete(&stream, completed, &good, sizeof good) == 0);
    }
    CHECK(play_fill(&stream, 0) == 0);
    CHECK(stream.inflight == 0);
    uint64_t deadline = 0;
    const uint64_t requested = 100;
    CHECK(play_request_stop(&stream, &deadline, true, requested) == 0);
    CHECK(stream.state == VSND_RUNNING && deadline == requested + PLAY_TAIL_NS);
    CHECK(play_request_stop(&stream, &deadline, true, deadline - 1) == 0);
    CHECK(stream.state == VSND_RUNNING && deadline == requested + PLAY_TAIL_NS);
    /* The device finishes the last period while output stays active. */
    device.pending = 0;
    CHECK(play_request_stop(&stream, &deadline, true, deadline) == 0);
    CHECK(stream.state == VSND_STOPPED && deadline == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_RELEASE, NULL) == 0);
    if (device.frames < total) {
        fprintf(stderr, "FAIL: drain delivered %u of %u input frames\n", device.frames, total);
        return 1;
    }
    CHECK(device.frames == padded_total);
    for (unsigned i = 0; i < total; ++i)
        CHECK(device.received[i] == (int16_t)(i + 1));
    for (unsigned i = total; i < device.frames; ++i)
        CHECK(device.received[i] == 0);
    printf("PASS: drain delivered all %u input frames in order\n", total);
    return 0;
}

static int test_drop(void)
{
    struct vsnd_fake_device device = {0};
    struct vsnd_stream stream;
    const struct vsnd_params params = {
        .buffer_bytes = 192, .period_bytes = 64,
        .channels = 1, .format = VSND_FMT_S16, .rate = VSND_RATE_8000
    };
    uint64_t deadline = 0;

    vsnd_stream_init(&stream, 0, VSND_OUTPUT, &vsnd_fake_ops, &device);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0);
    const uint64_t dropped = device.ticket;
    CHECK(play_request_stop(&stream, &deadline, false, 100) == 0);
    CHECK(stream.state == VSND_STOPPED && deadline == 0);
    CHECK(vsnd_stream_complete(&stream, dropped, VSND_S_OK) == 0);
    CHECK(stream.position == 0 && device.done_calls == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_RELEASE, NULL) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0);
    CHECK(vsnd_stream_complete(&stream, dropped, VSND_S_OK) == EINVAL);
    CHECK(stream.position == 0 && device.done_calls == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_START, NULL) == 0);
    CHECK(vsnd_stream_complete(&stream, device.ticket, VSND_S_OK) == 0);
    CHECK(play_request_stop(&stream, &deadline, true, 200) == 0);
    CHECK(stream.state == VSND_RUNNING && deadline != 0);
    CHECK(play_request_stop(&stream, &deadline, false, 201) == 0);
    CHECK(stream.state == VSND_STOPPED && deadline == 0);
    puts("PASS: drop stops at once and a late return cannot advance playback");
    return 0;
}

int main(void)
{
    CHECK(test_counters() == 0);
    CHECK(test_params() == 0);
    CHECK(test_error_completion() == 0);
    CHECK(test_pump() == 0);
    CHECK(test_refill_ready() == 0);
    CHECK(test_service_refill_order() == 0);
    CHECK(test_drop() == 0);
    puts("PASS: a ready period replaces the first return before the next return");
    puts("PASS: ready period refill, ring space, wrap, flush and reopen");
    const int short_result = test_drain(17);
    const int partial_result = test_drain(DRAIN_SLOTS * DRAIN_FRAMES + 17);
    return short_result || partial_result;
}
