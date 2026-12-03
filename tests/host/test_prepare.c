#define _GNU_SOURCE
#include "check.h"
#include <pthread.h>
#include <stdarg.h>
#include <string.h>

static int wait_for_tail(pthread_cond_t *, pthread_mutex_t *, clockid_t,
                         const struct timespec *);
static int test_clock_gettime(clockid_t, struct timespec *);
static int test_nanosleep(const struct timespec *, struct timespec *);
#define pthread_cond_clockwait wait_for_tail
#define clock_gettime test_clock_gettime
#define nanosleep test_nanosleep
#define __QNXNTO__ 1
#include "../../src/qnx/pcm_play.c"
#undef __QNXNTO__
#undef nanosleep
#undef clock_gettime
#undef pthread_cond_clockwait

struct vsnd_transport {
    struct pcm_subchn_context *play;
    uint64_t now, stop_at, released_at, return_at;
    unsigned stops, releases, prepares, reaped;
    unsigned waits, polls;
    bool reject_prepare;
    char error_log[256];
    unsigned error_logs;
};

static struct vsnd_transport device;

static int wait_for_tail(pthread_cond_t *wake, pthread_mutex_t *lock, clockid_t clock,
                         const struct timespec *until)
{
    (void)wake;
    (void)lock;
    if (clock != CLOCK_MONOTONIC)
        return EINVAL;
    device.now = (uint64_t)until->tv_sec * NS_PER_SECOND + until->tv_nsec;
    ++device.waits;
    return ETIMEDOUT;
}

static int test_clock_gettime(clockid_t clock, struct timespec *now)
{
    if (clock != CLOCK_MONOTONIC)
        return -1;
    *now = (struct timespec){ .tv_sec = device.now / NS_PER_SECOND,
                             .tv_nsec = device.now % NS_PER_SECOND };
    return 0;
}

static int test_nanosleep(const struct timespec *delay, struct timespec *remaining)
{
    (void)remaining;
    device.now += (uint64_t)delay->tv_sec * NS_PER_SECOND + delay->tv_nsec;
    ++device.polls;
    return 0;
}

void ado_error_fmt(const char *format, ...)
{
    va_list args;
    va_start(args, format);
    vsnprintf(device.error_log, sizeof device.error_log, format, args);
    va_end(args);
    ++device.error_logs;
}

int vsnd_card_request(HW_CONTEXT_T *hw, const void *request, uint32_t size,
                      void *reply, uint32_t capacity, uint32_t *written)
{
    (void)hw;
    struct vsnd_hdr hdr;
    if (size < sizeof hdr || capacity != sizeof hdr)
        return EINVAL;
    memcpy(&hdr, request, sizeof hdr);
    const uint32_t code = vsnd_get32(hdr.code);
    uint32_t status = VSND_S_OK;
    if (code == VSND_PCM_STOP) {
        device.stop_at = device.now;
        ++device.stops;
    } else if (code == VSND_PCM_RELEASE) {
        device.released_at = device.now;
        ++device.releases;
    } else if (code == VSND_PCM_PREPARE) {
        ++device.prepares;
        if (device.reject_prepare)
            status = VSND_S_IO_ERR;
    }
    hdr.code = vsnd_put32(status);
    memcpy(reply, &hdr, sizeof hdr);
    *written = sizeof hdr;
    return 0;
}

int vsnd_used(struct vsnd_transport *transport, enum vsnd_queue queue, void **cookie,
              uint32_t *written)
{
    if (queue != VSND_TXQ)
        return EINVAL;
    if (!transport->releases || transport->now < transport->return_at)
        return EAGAIN;
    for (unsigned i = 0; i < PLAY_DEPTH; ++i) {
        if (transport->play->periods[i].pending) {
            *cookie = &transport->play->periods[i];
            *written = sizeof(struct vsnd_pcm_status);
            transport->play->messages[i].status.status = vsnd_put32(VSND_S_IO_ERR);
            ++transport->reaped;
            return 0;
        }
    }
    return EAGAIN;
}

int vsnd_add(struct vsnd_transport *transport, enum vsnd_queue queue,
             const struct vsnd_segment *segments, size_t count, void *cookie)
{
    (void)transport;
    (void)queue;
    (void)segments;
    (void)count;
    (void)cookie;
    return 0;
}

static void setup(struct pcm_subchn_context *play, pthread_mutex_t *lock,
                  struct play_message *messages)
{
    device = (struct vsnd_transport){ .play = play, .now = NS_PER_SECOND };
    play->lock = lock;
    play->messages = messages;
    play->transport = &device;
    play->params = (struct vsnd_params){
        .buffer_bytes = 1008, .period_bytes = 252,
        .channels = 1, .format = VSND_FMT_S16, .rate = VSND_RATE_22050
    };
    vsnd_stream_init(&play->stream, 0, VSND_OUTPUT, &stream_ops, play);
}

static int run(bool drain)
{
    struct pcm_subchn_context play = { .wake = PTHREAD_COND_INITIALIZER };
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    struct play_message messages[PLAY_DEPTH] = {0};
    setup(&play, &lock, messages);
    CHECK(prepare(NULL, &play) == 0);
    CHECK(vsnd_stream_apply(&play.stream, VSND_START, NULL) == 0);
    if (!drain) {
        CHECK(vsnd_stream_submit(&play.stream) == 0);
        device.return_at = device.now + 2000000;
    }
    const uint64_t stop_requested = device.now;
    CHECK(play_request_stop(&play.stream, &play.stop_deadline, drain, device.now) == 0);
    CHECK(device.stops == (unsigned)!drain);
    const int error = prepare(NULL, &play);
    if (error) {
        fprintf(stderr, "FAIL: prepare after %s returned %d\n", drain ? "drain" : "drop", error);
        return 1;
    }
    CHECK(device.waits == (unsigned)drain);
    CHECK(device.stop_at == stop_requested + (drain ? PLAY_TAIL_NS : 0));
    CHECK(device.stops == 1 && device.releases == 1 && device.prepares == 2);
    CHECK(device.released_at == device.stop_at);
    CHECK(device.reaped == (unsigned)!drain);
    CHECK(drain ? device.polls == 0 : device.polls > 0);
    CHECK(play.stop_deadline == 0 && play.stream.state == VSND_PREPARED && !play.stream.inflight);
    CHECK(vsnd_stream_submit(&play.stream) == 0);
    CHECK(play.periods[0].pending && play.stream.position == 0);
    CHECK(pthread_cond_destroy(&play.wake) == 0);
    CHECK(pthread_mutex_destroy(&lock) == 0);
    printf("PASS: prepare after %s\n", drain ? "drain guard" : "immediate drop with a late return");
    return 0;
}

static int test_reclaim_retry(void)
{
    struct pcm_subchn_context play = { .wake = PTHREAD_COND_INITIALIZER };
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    struct play_message messages[PLAY_DEPTH] = {0};
    setup(&play, &lock, messages);
    CHECK(prepare(NULL, &play) == 0);
    CHECK(vsnd_stream_apply(&play.stream, VSND_START, NULL) == 0);
    CHECK(vsnd_stream_submit(&play.stream) == 0);
    CHECK(play_request_stop(&play.stream, &play.stop_deadline, false, device.now) == 0);
    device.return_at = UINT64_MAX;

    CHECK(prepare(NULL, &play) == ETIMEDOUT);
    CHECK(device.now - device.released_at == PLAY_RECLAIM_NS);
    CHECK(play.stream.state == VSND_IDLE && play.periods[0].pending);
    CHECK(device.releases == 1 && device.prepares == 1 && !device.reaped);
    CHECK(device.error_logs == 1 && strstr(device.error_log, "step=reclaim") &&
          strstr(device.error_log, "state=idle") && strstr(device.error_log, "pending=1"));

    device.return_at = device.now;
    CHECK(prepare(NULL, &play) == 0);
    CHECK(device.releases == 1 && device.prepares == 2 && device.reaped == 1);
    CHECK(play.stream.state == VSND_PREPARED && !play.periods[0].pending);
    CHECK(pthread_cond_destroy(&play.wake) == 0);
    CHECK(pthread_mutex_destroy(&lock) == 0);
    puts("PASS: reclaim timeout keeps the old period until a retry can take it");
    return 0;
}

static int test_prepare_log(void)
{
    struct pcm_subchn_context play = { .wake = PTHREAD_COND_INITIALIZER };
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    struct play_message messages[PLAY_DEPTH] = {0};
    setup(&play, &lock, messages);
    device.reject_prepare = true;
    CHECK(prepare(NULL, &play) == EIO);
    CHECK(device.error_logs == 1 && strstr(device.error_log, "PREPARE") &&
          strstr(device.error_log, "error=5") && strstr(device.error_log, "state=configured"));
    CHECK(prepare(NULL, &play) == EIO && device.error_logs == 1);
    device.now += UINT64_C(6000000000);
    CHECK(prepare(NULL, &play) == EIO && device.error_logs == 2);
    CHECK(pthread_cond_destroy(&play.wake) == 0);
    CHECK(pthread_mutex_destroy(&lock) == 0);
    puts("PASS: prepare log names the step, error and state and limits repeats");
    return 0;
}

int main(void)
{
    int result = run(true);
    result |= run(false);
    result |= test_reclaim_retry();
    result |= test_prepare_log();
    return result;
}
