#include "chime.h"

#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/dispatch.h>
#include <sys/iofunc.h>
#include <sys/iomsg.h>
#include <sys/mman.h>
#include <sys/neutrino.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { CHANNELS = 2, PERIOD = 960, BUFFER = PERIOD * 8, PRIORITY = 40,
       TAIL = PERIOD * 5, POLL_NS = 2000000, SECOND_NS = 1000000000 };

struct request {
    enum chime_id id;
    uint64_t serial;
};

/* Version 1 layout from the playback driver. */
struct play_counters {
    _Atomic uint64_t sequence;
    _Atomic uint64_t submitted, ok, errors, dma, prepares, bytes;
    _Atomic uint64_t rate, period_bytes, period_frames, buffer_frames;
};

static pthread_mutex_t lock;
static pthread_cond_t changed;
static struct request pending;
static uint64_t serial;
static snd_pcm_t *pcm;
static const struct play_counters *counters;

static uint64_t now_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == -1) {
        perror("chime clock");
        exit(EXIT_FAILURE);
    }
    return (uint64_t)ts.tv_sec * SECOND_NS + ts.tv_nsec;
}

static void record(struct request request, const char *event, uint64_t ns)
{
    fprintf(stdout, "chime %" PRIu64 " %s %s %" PRIu64 "\n",
            request.serial, chime_name(request.id), event, ns);
}

static void submit(enum chime_id id, uint64_t arrived)
{
    pthread_mutex_lock(&lock);
    if (pending.id)
        record(pending, "superseded", now_ns());
    pending = (struct request){ id, ++serial };
    record(pending, "arrived", arrived);
    pthread_cond_signal(&changed);
    pthread_mutex_unlock(&lock);
}

static int device_write(resmgr_context_t *ctp, io_write_t *msg, RESMGR_OCB_T *ocb)
{
    const uint64_t arrived = now_ns();
    int rc = iofunc_write_verify(ctp, msg, ocb, NULL);
    if (rc != EOK)
        return rc;
    if ((msg->i.xtype & _IO_XTYPE_MASK) != _IO_XTYPE_NONE)
        return ENOSYS;

    char text[CHIME_TEXT_MAX];
    const size_t count = _IO_WRITE_GET_NBYTES(msg);
    if (!count || count > sizeof text)
        return EINVAL;
    if (resmgr_msgread(ctp, text, count, sizeof msg->i) != (ssize_t)count)
        return EIO;
    enum chime_id id = chime_parse(text, count);
    if (!id)
        return EINVAL;

    submit(id, arrived);
    _IO_SET_WRITE_NBYTES(ctp, count);
    return _RESMGR_NPARTS(0);
}

static void *serve_messages(void *arg)
{
    name_attach_t *server = arg;
    union {
        struct _pulse pulse;
        struct chime_message chime;
        struct _io_connect connect;
    } msg;
    for (;;) {
        struct _msg_info info;
        rcvid_t rcvid = MsgReceive(server->chid, &msg, sizeof msg, &info);
        if (rcvid == -1) {
            if (errno == EINTR)
                continue;
            perror("chime receive");
            exit(EXIT_FAILURE);
        }
        if (rcvid == 0) {
            if (msg.pulse.code == _PULSE_CODE_DISCONNECT)
                ConnectDetach(msg.pulse.scoid);
            continue;
        }

        const uint64_t arrived = now_ns();
        if (info.msglen >= (ssize_t)sizeof msg.connect && msg.connect.type == _IO_CONNECT &&
            msg.connect.subtype == _IO_CONNECT_OPEN) {
            MsgReply(rcvid, EOK, NULL, 0);
            continue;
        }
        enum chime_id id = chime_decode(&msg.chime, info.srcmsglen);
        if (!id || info.msglen != sizeof msg.chime) {
            MsgError(rcvid, EINVAL);
            continue;
        }
        submit(id, arrived);
        MsgReply(rcvid, EOK, NULL, 0);
    }
    return NULL;
}

static void require_alsa(int rc, const char *action)
{
    if (rc >= 0)
        return;
    fprintf(stderr, "chime %s: %s\n", action, snd_strerror(rc));
    exit(EXIT_FAILURE);
}

static void open_counters(void)
{
    const int fd = shm_open("/vsnd-playback-v1-0", O_RDONLY, 0);
    if (fd == -1)
        return;
    struct stat info;
    if (fstat(fd, &info) == 0 && info.st_size == (off_t)sizeof *counters) {
        void *map = mmap(NULL, sizeof *counters, PROT_READ, MAP_SHARED, fd, 0);
        if (map != MAP_FAILED)
            counters = map;
    }
    close(fd);
}

static void open_playback(void)
{
    snd_pcm_hw_params_t *hw;
    snd_pcm_sw_params_t *sw;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_sw_params_alloca(&sw);

    require_alsa(snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK),
                 "open playback");
    require_alsa(snd_pcm_hw_params_any(pcm, hw), "read playback formats");
    require_alsa(snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED),
                 "set playback access");
    require_alsa(snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S32_LE),
                 "set playback samples");
    require_alsa(snd_pcm_hw_params_set_channels(pcm, hw, CHANNELS), "set playback channels");
    require_alsa(snd_pcm_hw_params_set_rate(pcm, hw, CHIME_RATE, 0), "set playback rate");
    require_alsa(snd_pcm_hw_params_set_period_size(pcm, hw, PERIOD, 0), "set period size");
    require_alsa(snd_pcm_hw_params_set_buffer_size(pcm, hw, BUFFER), "set buffer size");
    require_alsa(snd_pcm_hw_params(pcm, hw), "apply playback format");
    require_alsa(snd_pcm_sw_params_current(pcm, sw), "read playback settings");
    require_alsa(snd_pcm_sw_params_set_start_threshold(pcm, sw, BUFFER), "set start threshold");
    require_alsa(snd_pcm_sw_params(pcm, sw), "apply playback settings");
    require_alsa(snd_pcm_drop(pcm), "leave playback idle");
    open_counters();
}

static struct request next_request(int playing)
{
    pthread_mutex_lock(&lock);
    if (!playing) {
        while (!pending.id)
            pthread_cond_wait(&changed, &lock);
    }
    const struct request next = pending;
    pending.id = CHIME_NONE;
    pthread_mutex_unlock(&lock);
    return next;
}

static void wait_for_work(void)
{
    const uint64_t until = now_ns() + POLL_NS;
    const struct timespec deadline = { until / SECOND_NS, until % SECOND_NS };
    pthread_mutex_lock(&lock);
    if (!pending.id)
        pthread_cond_timedwait(&changed, &lock, &deadline);
    pthread_mutex_unlock(&lock);
}

static void make_period(enum chime_id id, unsigned start, int32_t samples[])
{
    for (unsigned frame = 0; frame < PERIOD; ++frame) {
        const int32_t sample = (int32_t)chime_sample(id, start + frame) * 65536;
        samples[2 * frame] = sample;
        samples[2 * frame + 1] = sample;
    }
}

static void *play(void *unused)
{
    (void)unused;
    struct request active = {0};
    unsigned sent = 0, total = 0;
    int played = 0;
    uint64_t submitted = 0, returned = 0, errors = 0, prepare = 0;
    int track = 0, queued = 0;
    int32_t samples[PERIOD * CHANNELS];
    snd_pcm_status_t *status;
    snd_pcm_status_alloca(&status);
    for (;;) {
        if (active.id && track && !queued &&
            counters->submitted > submitted && counters->prepares == prepare) {
            record(active, "first_queued", now_ns());
            queued = 1;
        }
        const struct request next = next_request(active.id);
        if (next.id) {
            if (active.id) {
                require_alsa(snd_pcm_drop(pcm), "discard old chime");
                record(active, "superseded", now_ns());
            }
            require_alsa(snd_pcm_prepare(pcm), "prepare chime");
            active = next;
            sent = 0;
            played = 0;
            queued = 0;
            track = counters && counters->rate == CHIME_RATE && counters->period_frames == PERIOD;
            if (track) {
                /* Prepare reclaims the previous stream and resets the playback position. */
                submitted = counters->submitted;
                returned = counters->ok;
                errors = counters->errors;
                prepare = counters->prepares;
            }
            const unsigned frames = chime_frames(active.id);
            total = (frames + PERIOD - 1) / PERIOD * PERIOD + TAIL;
        }

        if (sent >= PERIOD && (!played || sent == total)) {
            const int rc = snd_pcm_status(pcm, status);
            if (rc == 0) {
                const snd_pcm_state_t state = snd_pcm_status_get_state(status);
                const int64_t advanced = (int64_t)sent - snd_pcm_status_get_delay(status);
                if (!played && state == SND_PCM_STATE_RUNNING && advanced >= PERIOD) {
                    const uint64_t observed = now_ns();
                    if (track && queued && counters->ok > returned && counters->errors == errors &&
                        counters->prepares == prepare)
                        record(active, "first_return", observed);
                    record(active, "played", observed);
                    played = 1;
                }
                /* Let some of the silent tail play before dropping the remainder. */
                if (sent == total && (state == SND_PCM_STATE_XRUN ||
                                      (state == SND_PCM_STATE_RUNNING &&
                                       advanced >= total - 2 * PERIOD))) {
                    require_alsa(snd_pcm_drop(pcm), "idle playback");
                    record(active, "finished", now_ns());
                    active.id = CHIME_NONE;
                    continue;
                }
            } else if (rc != -EINTR && rc != -EAGAIN) {
                fprintf(stderr, "playback state for %s: %s\n",
                        chime_name(active.id), snd_strerror(rc));
                require_alsa(snd_pcm_drop(pcm), "idle playback");
                record(active, "stopped", now_ns());
                active.id = CHIME_NONE;
                continue;
            }
        }
        if (sent < total) {
            const unsigned offset = sent % PERIOD;
            if (!offset)
                make_period(active.id, sent, samples);
            const snd_pcm_sframes_t n = snd_pcm_writei(pcm, samples + offset * CHANNELS,
                                                       PERIOD - offset);
            if (n > 0) {
                if (sent < PERIOD && sent + n >= PERIOD)
                    record(active, "written", now_ns());
                sent += n;
                continue;
            }
            if (n != 0 && n != -EAGAIN && n != -EINTR) {
                fprintf(stderr, "playback write for %s at frame %u: %s\n",
                        chime_name(active.id), sent, snd_strerror(n));
                require_alsa(snd_pcm_drop(pcm), "idle playback");
                record(active, "stopped", now_ns());
                active.id = CHIME_NONE;
                continue;
            }
        }
        wait_for_work();
    }
    return NULL;
}

static void require_thread(int rc, const char *action)
{
    if (!rc)
        return;
    errno = rc;
    perror(action);
    exit(EXIT_FAILURE);
}

int main(void)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    pthread_mutexattr_t mutex_attr;
    pthread_condattr_t cond_attr;
    require_thread(pthread_mutexattr_init(&mutex_attr), "chime lock attributes");
    require_thread(pthread_mutexattr_setprotocol(&mutex_attr, PTHREAD_PRIO_INHERIT),
                   "chime lock priority");
    require_thread(pthread_mutex_init(&lock, &mutex_attr), "chime lock");
    pthread_mutexattr_destroy(&mutex_attr);
    require_thread(pthread_condattr_init(&cond_attr), "chime wait attributes");
    require_thread(pthread_condattr_setclock(&cond_attr, CLOCK_MONOTONIC), "chime wait clock");
    require_thread(pthread_cond_init(&changed, &cond_attr), "chime wait");
    pthread_condattr_destroy(&cond_attr);

    dispatch_t *dispatch = dispatch_create();
    if (!dispatch) {
        perror("chime dispatch");
        return EXIT_FAILURE;
    }
    resmgr_connect_funcs_t connect;
    resmgr_io_funcs_t io;
    iofunc_attr_t attr;
    resmgr_attr_t resmgr = { .nparts_max = 1, .msg_max_size = 2048 };
    iofunc_func_init(_RESMGR_CONNECT_NFUNCS, &connect, _RESMGR_IO_NFUNCS, &io);
    iofunc_attr_init(&attr, S_IFCHR | 0222, NULL, NULL);
    io.write = device_write;
    if (resmgr_attach(dispatch, &resmgr, CHIME_DEVICE, _FTYPE_ANY, 0, &connect, &io, &attr) == -1) {
        perror(CHIME_DEVICE);
        return EXIT_FAILURE;
    }
    name_attach_t *server = name_attach(NULL, CHIME_SERVER, 0);
    if (!server) {
        perror(CHIME_SERVER);
        return EXIT_FAILURE;
    }

    if (setgroups(0, NULL) == -1 || setgid(CHIME_GID) == -1 || setuid(CHIME_UID) == -1) {
        perror("chime credentials");
        return EXIT_FAILURE;
    }
    open_playback();

    pthread_attr_t thread_attr;
    const struct sched_param scheduling = { .sched_priority = PRIORITY };
    pthread_t playback, messages;
    require_thread(pthread_attr_init(&thread_attr), "chime thread attributes");
    require_thread(pthread_attr_setinheritsched(&thread_attr, PTHREAD_EXPLICIT_SCHED),
                   "chime thread scheduling");
    require_thread(pthread_attr_setschedpolicy(&thread_attr, SCHED_FIFO), "chime playback policy");
    require_thread(pthread_attr_setschedparam(&thread_attr, &scheduling), "chime playback priority");
    require_thread(pthread_create(&playback, &thread_attr, play, NULL), "chime playback thread");
    pthread_attr_destroy(&thread_attr);
    require_thread(pthread_setname_np(playback, "chime-play"), "chime playback name");
    require_thread(pthread_create(&messages, NULL, serve_messages, server), "chime message thread");

    fprintf(stdout, "ready uid=%u gid=%u playback=SCHED_FIFO priority=%d\n",
            (unsigned)geteuid(), (unsigned)getegid(), PRIORITY);
    dispatch_context_t *context = dispatch_context_alloc(dispatch);
    if (!context) {
        perror("chime dispatch context");
        return EXIT_FAILURE;
    }
    for (;;) {
        dispatch_context_t *ready = dispatch_block(context);
        if (ready)
            dispatch_handler(ready);
        else if (errno != EINTR) {
            perror("chime dispatch");
            return EXIT_FAILURE;
        }
    }
}
