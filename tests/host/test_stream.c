#include "check.h"
#include "fake_device.h"

#include <errno.h>

static const struct vsnd_params params = {
    .buffer_bytes = 1024, .period_bytes = 256, .channels = 2,
    .format = VSND_FMT_S16, .rate = VSND_RATE_48000
};

static int lifecycle(void)
{
    struct vsnd_fake_device fake = {0};
    struct vsnd_stream s;
    uint64_t tickets[VSND_MAX_INFLIGHT];
    vsnd_stream_init(&s, 9, VSND_OUTPUT, &vsnd_fake_ops, &fake);
    CHECK(s.id == 9 && s.direction == VSND_OUTPUT && s.state == VSND_IDLE);
    CHECK(vsnd_stream_apply(&s, VSND_START, NULL) == EINVAL);
    CHECK(vsnd_stream_submit(&s) == EINVAL);
    CHECK(fake.control_calls == 0 && fake.submit_calls == 0);

    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &params) == 0);
    CHECK(s.state == VSND_CONFIGURED);
    CHECK(fake.control_code == VSND_PCM_SET_PARAMS && fake.control_stream == 9);
    CHECK(fake.has_params && fake.params.buffer_bytes == params.buffer_bytes);
    CHECK(fake.params.period_bytes == params.period_bytes);
    CHECK(fake.params.channels == params.channels && fake.params.format == params.format);
    CHECK(fake.params.rate == params.rate && fake.params.features == params.features);
    CHECK(vsnd_stream_apply(&s, VSND_PREPARE, NULL) == 0);
    CHECK(s.state == VSND_PREPARED && fake.control_code == VSND_PCM_PREPARE);
    CHECK(!fake.has_params);

    CHECK(VSND_MAX_INFLIGHT == 4);
    for (unsigned i = 0; i < VSND_MAX_INFLIGHT; ++i) {
        CHECK(vsnd_stream_submit(&s) == 0);
        CHECK(fake.submit_stream == 9 && fake.bytes == params.period_bytes);
        CHECK(fake.offset == i * params.period_bytes);
        tickets[i] = fake.ticket;
        CHECK(i == 0 || tickets[i] > tickets[i - 1]);
    }
    CHECK(vsnd_stream_submit(&s) == EAGAIN);
    CHECK(fake.submit_calls == VSND_MAX_INFLIGHT);
    CHECK(s.inflight == VSND_MAX_INFLIGHT && s.position == 0);
    CHECK(vsnd_stream_apply(&s, VSND_START, NULL) == 0);
    CHECK(s.state == VSND_RUNNING && fake.control_code == VSND_PCM_START);
    CHECK(vsnd_stream_complete(&s, tickets[1], VSND_S_OK) != 0);
    CHECK(s.inflight == VSND_MAX_INFLIGHT && s.position == 0 && fake.done_calls == 0);

    for (unsigned i = 0; i < VSND_MAX_INFLIGHT; ++i) {
        const uint32_t expected = (i + 1) * params.period_bytes % params.buffer_bytes;
        CHECK(vsnd_stream_complete(&s, tickets[i], VSND_S_OK) == 0);
        CHECK(s.position == expected && fake.position == expected);
        CHECK(s.inflight == VSND_MAX_INFLIGHT - i - 1);
        CHECK(fake.done_stream == 9 && fake.done_calls == i + 1);
        CHECK(vsnd_stream_complete(&s, tickets[i], VSND_S_OK) != 0);
        CHECK(s.position == expected && fake.done_calls == i + 1);
    }

    CHECK(vsnd_stream_submit(&s) == 0 && fake.offset == 0);
    CHECK(vsnd_stream_complete(&s, fake.ticket, VSND_S_OK) == 0);
    CHECK(vsnd_stream_submit(&s) == 0 && fake.offset == params.period_bytes);
    const uint64_t stopped_ticket = fake.ticket;
    CHECK(vsnd_stream_submit(&s) == 0);
    const uint64_t released_ticket = fake.ticket;
    CHECK(vsnd_stream_apply(&s, VSND_STOP, NULL) == 0);
    CHECK(s.state == VSND_STOPPED && fake.control_code == VSND_PCM_STOP);
    CHECK(vsnd_stream_submit(&s) == EINVAL);
    const unsigned done_calls = fake.done_calls;
    CHECK(vsnd_stream_complete(&s, stopped_ticket, VSND_S_OK) == 0);
    CHECK(s.inflight == 1 && s.position == params.period_bytes);
    CHECK(fake.done_calls == done_calls);
    CHECK(vsnd_stream_apply(&s, VSND_RELEASE, NULL) == 0);
    CHECK(s.state == VSND_IDLE && fake.control_code == VSND_PCM_RELEASE);
    CHECK(s.inflight == 0 && s.oldest_ticket == 0 && s.position == 0);
    CHECK(vsnd_stream_complete(&s, released_ticket, VSND_S_OK) != 0);
    CHECK(s.position == 0 && fake.done_calls == done_calls);
    return 0;
}

static int rejected_operations(void)
{
    struct vsnd_fake_device fake = {0};
    struct vsnd_stream s;
    struct vsnd_params invalid = params;
    vsnd_stream_init(&s, 3, VSND_INPUT, &vsnd_fake_ops, &fake);
    CHECK(s.direction == VSND_INPUT);
    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, NULL) == EINVAL);
    invalid.period_bytes = 0;
    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &invalid) == EINVAL);
    invalid.period_bytes = 255;
    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &invalid) == EINVAL);
    CHECK(fake.control_calls == 0);

    const enum vsnd_action actions[] = {
        VSND_CONFIGURE, VSND_PREPARE, VSND_START, VSND_STOP, VSND_RELEASE
    };
    const enum vsnd_state before[] = {
        VSND_IDLE, VSND_CONFIGURED, VSND_PREPARED, VSND_RUNNING, VSND_STOPPED
    };
    for (unsigned i = 0; i < sizeof actions / sizeof actions[0]; ++i) {
        if (actions[i] == VSND_START) {
            const uint64_t next = s.next_ticket;
            fake.submit_error = ENOSPC;
            CHECK(vsnd_stream_submit(&s) == ENOSPC);
            CHECK(s.inflight == 0 && s.oldest_ticket == 0 && s.next_ticket == next);
            CHECK(s.position == 0);
            fake.submit_error = 0;
            CHECK(vsnd_stream_submit(&s) == 0 && fake.ticket == next && fake.offset == 0);
        }
        const uint64_t next = s.next_ticket;
        const uint64_t oldest = s.oldest_ticket;
        const uint32_t inflight = s.inflight;
        const uint32_t buffer = s.params.buffer_bytes;
        const struct vsnd_params *argument = actions[i] == VSND_CONFIGURE ? &params : NULL;
        fake.control_error = EBUSY;
        CHECK(vsnd_stream_apply(&s, actions[i], argument) == EBUSY);
        CHECK(s.state == before[i] && s.params.buffer_bytes == buffer);
        CHECK(s.next_ticket == next && s.oldest_ticket == oldest);
        CHECK(s.inflight == inflight && s.position == 0 && fake.done_calls == 0);
        fake.control_error = 0;
        CHECK(vsnd_stream_apply(&s, actions[i], argument) == 0);
    }
    CHECK(fake.control_calls == 10 && s.state == VSND_IDLE);
    return 0;
}

static int reset_and_restart(enum vsnd_direction direction, unsigned error_periods)
{
    struct vsnd_fake_device fake = {0};
    struct vsnd_stream s;
    vsnd_stream_init(&s, 1, direction, &vsnd_fake_ops, &fake);
    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&s, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_apply(&s, VSND_START, NULL) == 0);
    CHECK(vsnd_stream_submit(&s) == 0);
    CHECK(vsnd_stream_complete(&s, fake.ticket, VSND_S_OK) == 0);
    CHECK(vsnd_stream_submit(&s) == 0);
    const uint64_t stale = fake.ticket;
    CHECK(vsnd_stream_apply(&s, VSND_RESET, NULL) == 0);
    CHECK(s.state == VSND_IDLE && s.position == 0 && s.params.buffer_bytes == 0);
    CHECK(s.inflight == 0 && s.oldest_ticket == 0 && s.next_ticket > stale);
    CHECK(fake.control_calls == 3);
    CHECK(vsnd_stream_complete(&s, stale, VSND_S_OK) != 0);

    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &params) == 0);
    CHECK(vsnd_stream_apply(&s, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&s) == 0 && fake.ticket > stale && fake.offset == 0);
    const uint64_t current = fake.ticket;
    CHECK(vsnd_stream_submit(&s) == 0 && fake.offset == params.period_bytes);
    const uint64_t following = fake.ticket;
    CHECK(vsnd_stream_apply(&s, VSND_START, NULL) == 0);
    CHECK(vsnd_stream_complete(&s, stale, VSND_S_OK) != 0);
    CHECK(s.position == 0 && s.inflight == 2 && fake.done_calls == 1);
    CHECK(vsnd_stream_complete(&s, current, VSND_S_IO_ERR) == EIO);
    CHECK(s.position == error_periods * params.period_bytes && s.inflight == 1 &&
          fake.done_calls == 1 + error_periods);
    CHECK(vsnd_stream_submit(&s) == 0 && fake.offset == 2 * params.period_bytes);
    CHECK(vsnd_stream_complete(&s, following, VSND_S_OK) == 0);
    CHECK(s.position == (1 + error_periods) * params.period_bytes &&
          fake.done_calls == 2 + error_periods);
    return 0;
}

static int prepared_release(void)
{
    struct vsnd_fake_device fake = {0};
    struct vsnd_stream s;
    const struct vsnd_params one_period = {
        .buffer_bytes = 256, .period_bytes = 256, .channels = 2,
        .format = VSND_FMT_S16, .rate = VSND_RATE_48000
    };
    vsnd_stream_init(&s, 6, VSND_INPUT, &vsnd_fake_ops, &fake);
    CHECK(vsnd_stream_apply(&s, VSND_CONFIGURE, &one_period) == 0);
    CHECK(vsnd_stream_apply(&s, VSND_PREPARE, NULL) == 0);
    CHECK(vsnd_stream_submit(&s) == 0);
    const uint64_t stale = fake.ticket;
    CHECK(vsnd_stream_submit(&s) == EAGAIN && fake.submit_calls == 1);
    CHECK(vsnd_stream_apply(&s, VSND_RELEASE, NULL) == 0);
    CHECK(s.state == VSND_IDLE && s.inflight == 0);
    CHECK(vsnd_stream_complete(&s, stale, VSND_S_OK) != 0);
    CHECK(fake.done_calls == 0);
    return 0;
}

int main(void)
{
    CHECK(lifecycle() == 0);
    CHECK(rejected_operations() == 0);
    CHECK(reset_and_restart(VSND_OUTPUT, 1) == 0);
    CHECK(reset_and_restart(VSND_INPUT, 0) == 0);
    CHECK(prepared_release() == 0);
    puts("stream checks passed");
    return 0;
}
