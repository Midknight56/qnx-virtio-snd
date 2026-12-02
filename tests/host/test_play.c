#include "check.h"
#include "fake_device.h"
#include "../../src/qnx/pcm_play.c"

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
    CHECK(device.done_calls == 3 && stream.position == 0 && stream.inflight == 0);
    CHECK(play_fill(&stream, 3) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_STOP, NULL) == 0);
    CHECK(play_complete(&stream, 6, &good, sizeof good) == 0);
    CHECK(play_complete(&stream, 7, &flushed, sizeof flushed) == 0);
    CHECK(play_fill(&stream, 3) == 0);
    CHECK(device.done_calls == 3 && stream.position == 0 && stream.inflight == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_RELEASE, NULL) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&stream, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&stream) == 0 && device.offset == 0);
    CHECK(play_complete(&stream, 7, &good, sizeof good) == EINVAL);
    CHECK(device.done_calls == 3 && stream.position == 0);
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

int main(void)
{
    CHECK(test_params() == 0);
    CHECK(test_pump() == 0);
    CHECK(test_refill_ready() == 0);
    puts("PASS: ready period refill, ring space, wrap, flush and reopen");
    return 0;
}
