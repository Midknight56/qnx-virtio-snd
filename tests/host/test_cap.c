#define _GNU_SOURCE
#include "check.h"
#include "transport.h"
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>

#define REQUIRE(expr) do { if (!(expr)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #expr); exit(1); \
} } while (0)

enum { PERIOD = 7680, RING = 2 * PERIOD, STREAM_ID = 1 };
enum { HEADER_PA = 0x1000, SAMPLES_PA = 0x2000, STATUS_PA = 0x3000 };

/* Stand in for the sound manager. The card and capture code below are real. */
typedef struct ado_card { struct ado_pcm *capture; } ado_card_t;
typedef struct hw_context HW_CONTEXT_T;
typedef struct vsnd_capture PCM_SUBCHN_CONTEXT_T;
struct pcm_subchn_context;
typedef uintptr_t paddr_t;
typedef struct {
    uint64_t formats;
    uint32_t chn_flags, min_voices, max_voices, min_frags, min_fragsize;
    uint32_t max_fragsize, max_dma_size, rates, min_rate, max_rate;
} ado_pcm_cap_t;
typedef struct ado_pcm {
    ado_pcm_cap_t *caps;
    pthread_mutex_t channel;
    bool buffer_live;
} ado_pcm_t, ado_pcm_subchn_t;
typedef struct {
    struct { int format, rate, voices, interleave; } format;
    struct { uint64_t phys_addr; } pcmbuf;
    uint32_t frag_size, nfrags;
} ado_pcm_hw_params_t;
enum pcm_trigger { ADO_PCM_TRIGGER_GO, ADO_PCM_TRIGGER_STOP_DRAIN, ADO_PCM_TRIGGER_STOP_DROP };
typedef struct {
    int32_t (*acquire)(HW_CONTEXT_T *, PCM_SUBCHN_CONTEXT_T **, ado_pcm_hw_params_t *,
                       ado_pcm_subchn_t *, uint32_t *);
    int32_t (*release)(HW_CONTEXT_T *, PCM_SUBCHN_CONTEXT_T *);
    int32_t (*prepare)(HW_CONTEXT_T *, PCM_SUBCHN_CONTEXT_T *);
    int32_t (*trigger)(HW_CONTEXT_T *, PCM_SUBCHN_CONTEXT_T *, enum pcm_trigger);
    uint32_t (*position)(HW_CONTEXT_T *, PCM_SUBCHN_CONTEXT_T *,
                         const ado_pcm_hw_params_t *, uint32_t *);
} ado_pcm_hw_t;
typedef struct {
    unsigned subchns;
    ado_pcm_cap_t *capabilities;
    ado_pcm_hw_t *hw_funcs;
} ado_pcm_config_t;
enum {
    EOK = 0, PROT_NOCACHE = 0, MAP_PHYS = 0, NOFD = -1, ADO_MAJOR_VERSION = 1,
    _SLOGC_AUDIO = 0, _SLOG_INFO = 0, ADO_PCM_CHANNEL_CAPTURE = 1,
    ADO_PCM_PARAMS_NO_CHANNEL = 1, ADO_PCM_PARAMS_BAD_VOICES,
    ADO_PCM_PARAMS_BAD_FORMAT, ADO_PCM_PARAMS_BAD_RATE, ADO_PCM_PARAMS_BAD_MODE,
    ADO_BUF_DMA_SAFE, SND_PCM_STATE_XRUN,
    SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S32_LE,
    ADO_PCM_FMTBIT_S16_LE = 1, ADO_PCM_FMTBIT_S32_LE = 2,
    SNDRV_PCM_INFO_BLOCK_TRANSFER = 1, SNDRV_PCM_INFO_INTERLEAVED = 2,
    SNDRV_PCM_INFO_MMAP = 4, SNDRV_PCM_INFO_MMAP_VALID = 8,
};

static sem_t pump_waiting, period_done, playback_woken;
static struct timespec pump_deadline;
static bool manager_tearing_down;

static int capture_clock_gettime(clockid_t clock, struct timespec *now)
{
    REQUIRE(clock == CLOCK_MONOTONIC);
    *now = (struct timespec){ .tv_sec = 1, .tv_nsec = 970000000 };
    return 0;
}

static int capture_timedwait(pthread_cond_t *cond, pthread_mutex_t *lock,
                             const struct timespec *deadline)
{
    pump_deadline = *deadline;
    REQUIRE(sem_post(&pump_waiting) == 0);
    /* Require the interrupt to wake the pump even on a slow test runner. */
    return pthread_cond_wait(cond, lock);
}

static int mem_offset64(void *mem, int fd, size_t bytes, off64_t *physical, size_t *contiguous)
{
    REQUIRE(fd == NOFD);
    *physical = (uintptr_t)mem;
    *contiguous = bytes;
    return 0;
}

static void *ado_mmap_phys(ado_card_t *card, size_t bytes, int protection, paddr_t *physical)
{
    REQUIRE(card != NULL && protection == (PROT_READ | PROT_WRITE));
    void *mem = calloc(1, bytes);
    *physical = (uintptr_t)mem;
    return mem;
}

static ado_pcm_t *ado_pcm_create(ado_card_t *card, const char *name, unsigned device,
                                 const char *id, void *output, const ado_pcm_config_t *input)
{
    REQUIRE(card && name && id && !device && !output && input->subchns == 1);
    REQUIRE(!card->capture);
    ado_pcm_t *pcm = calloc(1, sizeof *pcm);
    REQUIRE(pcm && pthread_mutex_init(&pcm->channel, NULL) == 0);
    pcm->caps = input->capabilities;
    card->capture = pcm;
    return pcm;
}

static void ado_pcm_destroy(ado_pcm_t *pcm)
{
    REQUIRE(!manager_tearing_down);
    REQUIRE(pthread_mutex_destroy(&pcm->channel) == 0);
    free(pcm);
}

static int ado_subchn_buf_alloc(ado_pcm_subchn_t *subchn, ado_pcm_hw_params_t *params,
                               unsigned flags)
{
    REQUIRE(!subchn->buffer_live && params && flags == ADO_BUF_DMA_SAFE);
    subchn->buffer_live = true;
    return 0;
}

static void ado_subchn_buf_free(ado_pcm_subchn_t *subchn)
{
    REQUIRE(!manager_tearing_down && subchn->buffer_live);
    subchn->buffer_live = false;
}

static void ado_munmap_phys(ado_card_t *card, void *mem, size_t bytes);

#define _SLOG_SETCODE(a, b) ((a) + (b))
#define slogf(code, level, ...) ((void)(code), (void)(level), log_message(__VA_ARGS__))
#define ado_error_fmt log_message
#define ado_card_set_shortname(card, name) ((void)(card), (void)(name))
#define ado_card_set_longname(card, name, flags) ((void)(card), (void)(name), (void)(flags))
#define ado_pcm_caps(pcm, channel) ((void)(channel), (pcm)->caps)
#define ado_pcm_subchn_caps(subchn) ((subchn)->caps)
#define ado_pcm_trylock(pcm, which) ((void)(which), pthread_mutex_trylock(&(pcm)->channel))
#define ado_pcm_unlock(pcm, which) ((void)(which), pthread_mutex_unlock(&(pcm)->channel))
#define ado_pcm_rate2flag(hz) ((hz) == 48000 ? 1u : 0u)
#define ado_pcm_error(subchn, state) REQUIRE((subchn) == NULL && (state) == 0)
#define dma_interrupt(subchn) REQUIRE((subchn) && sem_post(&period_done) == 0)

static void log_message(const char *format, ...)
{
    (void)format;
}

int control_poll_sleep(const struct timespec *duration, struct timespec *remaining);
int control_interrupt_wait(pthread_cond_t *cond, pthread_mutex_t *lock,
                           clockid_t clock, const struct timespec *deadline);
#define VSND_CARD_HOST_TEST
#define nanosleep control_poll_sleep
#define pthread_cond_clockwait control_interrupt_wait
#include "../../src/qnx/card.c"
#undef pthread_cond_clockwait
#undef nanosleep
#define clock_gettime capture_clock_gettime
#define pthread_cond_timedwait capture_timedwait
#pragma GCC diagnostic push
/* The stand alone capture object can have unresolved weak card calls. */
#pragma GCC diagnostic ignored "-Waddress"
#include "../../src/qnx/pcm_cap.c"
#pragma GCC diagnostic pop
#undef pthread_cond_timedwait
#undef clock_gettime
#undef VSND_CARD_HOST_TEST

struct vsnd_transport {
    struct vsnd_segment segments[3];
    void *cookie;
    uint32_t written;
    bool ready;
    void *control_cookie;
    uint32_t control_written;
    unsigned control_calls, acked;
    unsigned control_polls, control_waits;
    bool delay_control, control_ready, drop_control, short_control;
    bool reject_stop, playback_quiet, reset, closed, capture_records_freed;
    vsnd_irq_fn irq;
    void *irq_context;
    /* Event queue: buffers the driver has posted and not had back. */
    void *event_cookies[16];
    uint64_t event_physical[16];
    unsigned events_posted, event_adds, event_notifies;
    int event_ready;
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
    if (queue == VSND_CONTROLQ) {
        REQUIRE(count == 2 && !transport->control_cookie);
        REQUIRE(!segments[0].device_writes && segments[1].device_writes);
        const struct vsnd_query *query = (const void *)(uintptr_t)segments[0].physical;
        struct pcm_offer_reply *reply = (void *)(uintptr_t)segments[1].physical;
        const uint32_t code = vsnd_get32(query->hdr.code);
        const uint32_t id = vsnd_get32(query->start_id);
        reply->status.code = vsnd_put32(VSND_S_OK);
        if (code == VSND_PCM_INFO) {
            REQUIRE(segments[0].bytes == sizeof *query && segments[1].bytes == sizeof *reply);
            REQUIRE(id <= STREAM_ID);
            reply->offer = (struct vsnd_pcm_info){
                .direction = id == STREAM_ID ? VSND_INPUT : VSND_OUTPUT,
                .channels_min = 1, .channels_max = 2,
                .formats = vsnd_put64(UINT64_C(1) << VSND_FMT_S16),
                .rates = vsnd_put64(UINT64_C(1) << VSND_RATE_48000),
            };
        } else {
            static const enum vsnd_request expected[] = {
                VSND_PCM_SET_PARAMS, VSND_PCM_PREPARE, VSND_PCM_START,
                VSND_PCM_STOP, VSND_PCM_RELEASE,
            };
            REQUIRE(transport->control_calls < sizeof expected / sizeof expected[0]);
            REQUIRE(code == expected[transport->control_calls++] && id == STREAM_ID);
            REQUIRE(segments[1].bytes == sizeof reply->status);
            if (code == VSND_PCM_SET_PARAMS) {
                const struct vsnd_pcm_set_params *params = (const void *)query;
                REQUIRE(segments[0].bytes == sizeof *params);
                REQUIRE(vsnd_get32(params->period_bytes) == PERIOD);
                REQUIRE(vsnd_get32(params->buffer_bytes) == RING);
                REQUIRE(params->channels == 2 && params->rate == VSND_RATE_48000);
            } else {
                REQUIRE(segments[0].bytes == sizeof(struct vsnd_pcm_hdr));
            }
            if (code == VSND_PCM_STOP && transport->reject_stop)
                reply->status.code = vsnd_put32(VSND_S_IO_ERR);
            if (code == VSND_PCM_RELEASE) {
                transport->written = sizeof(struct vsnd_pcm_status);
                transport->ready = true;
            }
        }
        transport->control_cookie = cookie;
        transport->control_written = transport->short_control ? 0 : segments[1].bytes;
        return 0;
    }
    if (queue == VSND_EVENTQ) {
        /* Virtio 1.2 5.14.5.1: empty device writable buffers of at least one event. */
        REQUIRE(count == 1 && segments[0].device_writes);
        REQUIRE(segments[0].bytes >= sizeof(struct vsnd_event));
        REQUIRE(transport->events_posted < 16);
        transport->event_cookies[transport->events_posted] = cookie;
        transport->event_physical[transport->events_posted] = segments[0].physical;
        ++transport->events_posted;
        ++transport->event_adds;
        return 0;
    }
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
    if (queue == VSND_CONTROLQ) {
        REQUIRE(transport->control_cookie);
        if (transport->delay_control && !transport->control_ready)
            return EAGAIN;
        transport->control_ready = false;
        *cookie = transport->control_cookie;
        *written = transport->control_written;
        transport->control_cookie = NULL;
        return 0;
    }
    if (queue == VSND_EVENTQ) {
        if (transport->event_ready < 0)
            return EAGAIN;
        const unsigned slot = (unsigned)transport->event_ready;
        REQUIRE(slot < transport->events_posted);
        *cookie = transport->event_cookies[slot];
        *written = sizeof(struct vsnd_event);
        for (unsigned i = slot + 1; i < transport->events_posted; ++i) {
            transport->event_cookies[i - 1] = transport->event_cookies[i];
            transport->event_physical[i - 1] = transport->event_physical[i];
        }
        --transport->events_posted;
        transport->event_ready = -1;
        return 0;
    }
    CHECK(queue == VSND_RXQ);
    if (!transport->ready)
        return EAGAIN;
    *cookie = transport->cookie;
    *written = transport->written;
    transport->cookie = NULL;
    transport->ready = false;
    return 0;
}

static struct vsnd_transport test_transport;

int control_poll_sleep(const struct timespec *duration, struct timespec *remaining)
{
    (void)duration;
    (void)remaining;
    ++test_transport.control_polls;
    test_transport.control_ready = true;
    return 0;
}

static void *deliver_control_interrupt(void *arg)
{
    pthread_mutex_t *lock = arg;
    REQUIRE(pthread_mutex_lock(lock) == 0);
    test_transport.control_ready = true;
    REQUIRE(pthread_mutex_unlock(lock) == 0);
    test_transport.irq(test_transport.irq_context, 1);
    return NULL;
}

int control_interrupt_wait(pthread_cond_t *cond, pthread_mutex_t *lock,
                           clockid_t clock, const struct timespec *deadline)
{
    REQUIRE(clock == CLOCK_MONOTONIC);
    ++test_transport.control_waits;
    if (test_transport.drop_control)
        return pthread_cond_clockwait(cond, lock, clock, deadline);
    pthread_t irq;
    REQUIRE(pthread_create(&irq, NULL, deliver_control_interrupt, lock) == 0);
    const int error = pthread_cond_clockwait(cond, lock, clock, deadline);
    REQUIRE(pthread_mutex_unlock(lock) == 0);
    REQUIRE(pthread_join(irq, NULL) == 0);
    REQUIRE(pthread_mutex_lock(lock) == 0);
    REQUIRE(error == 0);
    return error;
}

int vsnd_find(unsigned instance, struct vsnd_transport **out)
{
    REQUIRE(instance == 0);
    *out = &test_transport;
    return 0;
}

int vsnd_features(struct vsnd_transport *transport, uint64_t wanted, uint64_t *accepted)
{
    REQUIRE(transport == &test_transport);
    *accepted = wanted;
    return 0;
}

int vsnd_config(struct vsnd_transport *transport, struct vsnd_counts *out)
{
    REQUIRE(transport == &test_transport);
    *out = (struct vsnd_counts){ .streams = 2 };
    return 0;
}

int vsnd_make_queue(struct vsnd_transport *transport, enum vsnd_queue queue,
                    uint16_t requested, uint16_t *actual)
{
    REQUIRE(transport == &test_transport && queue <= VSND_RXQ);
    *actual = requested;
    return 0;
}

int vsnd_ready(struct vsnd_transport *transport) { return transport == &test_transport ? 0 : EINVAL; }
int vsnd_reset(struct vsnd_transport *transport)
{
    REQUIRE(transport == &test_transport && !transport->irq && transport->playback_quiet);
    HW_CONTEXT_T *hw = transport->irq_context;
    REQUIRE(hw->capture->closing && atomic_load(&hw->closing));
    REQUIRE(transport->control_calls == (transport->reject_stop ? 4u : 5u));
    REQUIRE((transport->cookie != NULL) == transport->reject_stop);
    transport->cookie = NULL;
    transport->events_posted = 0;
    transport->reset = true;
    return 0;
}

void vsnd_close(struct vsnd_transport *transport)
{
    REQUIRE(transport == &test_transport && transport->reset);
    transport->closed = true;
}

static void ado_munmap_phys(ado_card_t *card, void *mem, size_t bytes)
{
    REQUIRE(card && mem && bytes == sizeof(struct capture_records));
    REQUIRE(test_transport.reset && !test_transport.capture_records_freed);
    test_transport.capture_records_freed = true;
    free(mem);
}
bool vsnd_needs_reset(struct vsnd_transport *transport) { REQUIRE(transport == &test_transport); return false; }

int vsnd_notify(struct vsnd_transport *transport, enum vsnd_queue queue)
{
    REQUIRE(transport == &test_transport &&
            (queue == VSND_CONTROLQ || queue == VSND_RXQ || queue == VSND_EVENTQ));
    if (queue == VSND_EVENTQ)
        ++transport->event_notifies;
    return 0;
}

int vsnd_irq_attach(struct vsnd_transport *transport, vsnd_irq_fn fn, void *context)
{
    REQUIRE(transport == &test_transport);
    transport->irq = fn;
    transport->irq_context = context;
    return 0;
}

void vsnd_irq_ack(struct vsnd_transport *transport, unsigned causes)
{
    REQUIRE(transport == &test_transport);
    transport->acked |= causes;
}

void vsnd_irq_detach(struct vsnd_transport *transport)
{
    REQUIRE(transport == &test_transport);
    transport->irq = NULL;
}

static struct pcm_subchn_context {
    pthread_mutex_t *lock;
    unsigned wakes;
} test_playback;

int vsnd_play_register(HW_CONTEXT_T *hw, ado_card_t *card, struct vsnd_transport *transport,
                       pthread_mutex_t *lock, uint32_t id, const struct vsnd_pcm_info *offer,
                       struct pcm_subchn_context **out)
{
    REQUIRE(hw && card && transport == &test_transport && id == 0);
    REQUIRE(offer->direction == VSND_OUTPUT);
    test_playback.lock = lock;
    *out = &test_playback;
    return 0;
}

void vsnd_play_wake(struct pcm_subchn_context *play)
{
    REQUIRE(pthread_mutex_lock(play->lock) == 0);
    ++play->wakes;
    REQUIRE(pthread_mutex_unlock(play->lock) == 0);
    REQUIRE(sem_post(&playback_woken) == 0);
}
void vsnd_play_quiesce(struct pcm_subchn_context *play)
{
    REQUIRE(play == &test_playback && !test_transport.irq);
    test_transport.playback_quiet = true;
}

void vsnd_play_destroy(struct pcm_subchn_context *play)
{
    REQUIRE(play == &test_playback && test_transport.closed);
}
ado_pcm_t *vsnd_play_pcm(struct pcm_subchn_context *play) { REQUIRE(play == &test_playback); return NULL; }

static int wait_for(sem_t *sem)
{
    struct timespec deadline;
    REQUIRE(clock_gettime(CLOCK_REALTIME, &deadline) == 0);
    deadline.tv_sec += 2;
    return sem_timedwait(sem, &deadline);
}

static int check_card_capture(bool reject_stop)
{
    test_transport = (struct vsnd_transport){
        .reject_stop = reject_stop, .delay_control = true, .event_ready = -1,
    };
    test_playback.wakes = 0;
    CHECK(sem_init(&pump_waiting, 0, 0) == 0);
    CHECK(sem_init(&period_done, 0, 0) == 0);
    CHECK(sem_init(&playback_woken, 0, 0) == 0);
    ado_card_t card = {0};
    HW_CONTEXT_T *hw;
    const int initialized = card_dll_init(&hw, &card);
    if (initialized)
        fprintf(stderr, "Card registration returned %s\n", strerror(errno));
    CHECK(initialized == 0);
    const unsigned posted = test_transport.events_posted;
    CHECK(posted >= 1 && test_transport.event_notifies >= 1);
    puts("PASS: card setup posts empty event buffers and tells the device");
    CHECK(test_transport.control_polls == 0);
    CHECK(test_transport.control_waits == 2 && test_transport.acked == 1);
    puts("PASS: card setup receives delayed control replies by interrupt");
    test_transport.delay_control = false;
    test_transport.acked = 0;
    struct vsnd_capture *cap = hw->capture;
    CHECK(cap && cap->transport_lock == test_playback.lock && cap->transport_lock == &hw->lock);

    ado_pcm_hw_params_t params = {
        .format = { SND_PCM_FORMAT_S16_LE, 48000, 2, 1 },
        .pcmbuf = { SAMPLES_PA }, .frag_size = PERIOD, .nfrags = RING / PERIOD,
    };
    PCM_SUBCHN_CONTEXT_T *channel;
    uint32_t why;
    CHECK(callbacks.acquire(hw, &channel, &params, cap->pcm, &why) == 0);
    CHECK(callbacks.prepare(hw, channel) == 0);
    CHECK(callbacks.trigger(hw, channel, ADO_PCM_TRIGGER_GO) == 0);
    CHECK(wait_for(&pump_waiting) == 0);
    /* A 40 ms period gets a further 20 ms before the safety wait expires. */
    pthread_mutex_lock(&cap->lock);
    const struct timespec deadline = pump_deadline;
    pthread_mutex_unlock(&cap->lock);
    CHECK(deadline.tv_sec == 2 && deadline.tv_nsec == 30000000);

    pthread_mutex_lock(&hw->lock);
    cap->rx.status->status = vsnd_put32(VSND_S_OK);
    test_transport.written = PERIOD + sizeof *cap->rx.status;
    test_transport.ready = true;
    pthread_mutex_unlock(&hw->lock);
    test_transport.irq(test_transport.irq_context, 2);
    CHECK(test_transport.acked == 2 && test_playback.wakes == 0);
    CHECK(sem_trywait(&period_done) == -1 && errno == EAGAIN);
    test_transport.irq(test_transport.irq_context, 1);
    CHECK(wait_for(&playback_woken) == 0);
    CHECK(test_transport.acked == 3 && test_playback.wakes == 1);
    CHECK(wait_for(&period_done) == 0);
    CHECK(callbacks.position(hw, channel, &params, NULL) == PERIOD);

    /* The device writes an underrun event into the first posted buffer. */
    struct vsnd_event *event = (void *)(uintptr_t)test_transport.event_physical[0];
    void *returned = test_transport.event_cookies[0];
    event->hdr.code = vsnd_put32(VSND_EVT_PCM_XRUN);
    event->data = vsnd_put32(STREAM_ID);
    const unsigned adds = test_transport.event_adds;
    test_transport.event_ready = 0;
    test_transport.irq(test_transport.irq_context, 1);
    CHECK(test_transport.event_ready == -1);
    CHECK(test_transport.event_adds == adds + 1 && test_transport.events_posted == posted);
    CHECK(test_transport.event_cookies[posted - 1] == returned);
    CHECK(hw->events_seen == 1 && hw->events_bad == 0);
    /* A code the spec does not define is counted and its buffer still goes back. */
    event = (void *)(uintptr_t)test_transport.event_physical[0];
    event->hdr.code = vsnd_put32(0x7777);
    test_transport.event_ready = 0;
    test_transport.irq(test_transport.irq_context, 1);
    CHECK(test_transport.event_adds == adds + 2 && test_transport.events_posted == posted);
    CHECK(hw->events_seen == 1 && hw->events_bad == 1);
    puts("PASS: each event is read and its buffer goes back to the device");

    REQUIRE(pthread_mutex_lock(&cap->lock) == 0);
    REQUIRE(pthread_mutex_lock(&hw->lock) == 0);
    test_transport.delay_control = true;
    test_transport.irq(test_transport.irq_context, 1);
    struct vsnd_pcm_info offer;
    const int queried = query_offer(hw, STREAM_ID, &offer);
    test_transport.delay_control = false;
    REQUIRE(pthread_mutex_unlock(&hw->lock) == 0);
    REQUIRE(pthread_mutex_unlock(&cap->lock) == 0);
    CHECK(queried == 0 && offer.direction == VSND_INPUT);
    CHECK(test_transport.control_polls == 0 && test_transport.control_waits == 3);
    puts("PASS: control reply arrives while the stream locks are held");

    if (!reject_stop) {
        CHECK(callbacks.trigger(hw, channel, ADO_PCM_TRIGGER_STOP_DROP) == 0);
        CHECK(callbacks.release(hw, channel) == 0);
        CHECK(!card.capture->buffer_live);
        CHECK(test_transport.control_calls == 5);

        REQUIRE(pthread_mutex_lock(&hw->lock) == 0);
        test_transport.short_control = true;
        CHECK(query_offer(hw, STREAM_ID, &offer) == EPROTO);
        test_transport.short_control = false;
        test_transport.delay_control = true;
        test_transport.drop_control = true;
        CHECK(query_offer(hw, STREAM_ID, &offer) == ETIMEDOUT);
        CHECK(query_offer(hw, STREAM_ID, &offer) == EIO);
        REQUIRE(pthread_mutex_unlock(&hw->lock) == 0);
        puts("PASS: short replies and missing interrupts keep the control error codes");
    }
    test_transport.delay_control = reject_stop;
    manager_tearing_down = true;
    CHECK(card_dll_destroy(hw) == 0 && !test_transport.irq);
    CHECK(test_transport.reset && test_transport.closed && test_transport.capture_records_freed);
    CHECK(test_transport.events_posted == 0);
    CHECK(card.capture->buffer_live == reject_stop);
    CHECK(test_transport.control_polls == (reject_stop ? 1u : 0u));
    if (reject_stop)
        puts("PASS: control uses a short poll after interrupt detach");
    manager_tearing_down = false;
    ado_pcm_destroy(card.capture);
    CHECK(sem_destroy(&period_done) == 0);
    CHECK(sem_destroy(&pump_waiting) == 0);
    CHECK(sem_destroy(&playback_woken) == 0);
    if (reject_stop)
        puts("PASS: card reset and capture cleanup after a rejected stop");
    else
        puts("PASS: card capture releases the stream and leaves the registered device to the manager");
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
    CHECK(check_card_capture(false) == 0);
    /* This setup runs after the first card's device reset and must post the buffers again. */
    CHECK(check_card_capture(true) == 0);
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
