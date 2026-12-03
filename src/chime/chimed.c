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

enum { CHANNELS = 2, PERIOD = 240, WRITE_AHEAD = PERIOD * 3, BUFFER = PERIOD * 4, PRIORITY = 40,
       POLL_NS = 1000000, SECOND_NS = 1000000000 };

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

struct playback {
    uint64_t written;
    uint64_t submitted, returned, errors, prepare;
    int tracked;
};

struct playing_chime {
    struct request request;
    uint64_t first_frame, end_frame;
    int queued, played;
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
    require_alsa(snd_pcm_sw_params_set_start_threshold(pcm, sw, 2 * PERIOD), "set start threshold");
    snd_pcm_uframes_t boundary;
    require_alsa(snd_pcm_sw_params_get_boundary(sw, &boundary), "read playback boundary");
    require_alsa(snd_pcm_sw_params_set_stop_threshold(pcm, sw, boundary), "keep playback running");
    require_alsa(snd_pcm_sw_params(pcm, sw), "apply playback settings");
    if (snd_pcm_state(pcm) != SND_PCM_STATE_PREPARED)
        require_alsa(snd_pcm_prepare(pcm), "prepare playback");
    open_counters();
}

static struct request next_request(void)
{
    pthread_mutex_lock(&lock);
    const struct request next = pending;
    pending.id = CHIME_NONE;
    pthread_mutex_unlock(&lock);
    return next;
}

static void wait_for_work(unsigned offset)
{
    const uint64_t until = now_ns() + POLL_NS;
    const struct timespec deadline = { until / SECOND_NS, until % SECOND_NS };
    pthread_mutex_lock(&lock);
    if (!pending.id || offset)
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

static struct playback playback_position(void)
{
    struct playback position = {0};
    if (counters && counters->rate == CHIME_RATE && counters->period_frames == PERIOD) {
        position.tracked = 1;
        position.submitted = counters->submitted;
        position.returned = counters->ok;
        position.errors = counters->errors;
        position.prepare = counters->prepares;
    }
    return position;
}

static void observe(const struct playback *stream, struct playing_chime *active,
                    snd_pcm_status_t *status)
{
    if (!active->request.id || stream->written < active->first_frame + PERIOD)
        return;

    uint64_t advanced;
    const uint64_t first_period = active->first_frame / PERIOD + 1;
    const int tracked = stream->tracked && counters->prepares == stream->prepare;
    /* Both the application and the driver start with period one after prepare. */
    if (tracked && !active->queued && counters->submitted - stream->submitted >= first_period) {
        record(active->request, "first_queued", now_ns());
        active->queued = 1;
    }
    if (tracked && counters->errors == stream->errors) {
        advanced = (counters->ok - stream->returned) * PERIOD;
    } else {
        if (snd_pcm_status(pcm, status) < 0 || snd_pcm_status_get_state(status) != SND_PCM_STATE_RUNNING)
            return;
        const snd_pcm_sframes_t delay = snd_pcm_status_get_delay(status);
        if (delay < 0 || (uint64_t)delay > stream->written)
            return;
        advanced = stream->written - delay;
    }

    if (!active->played && advanced >= active->first_frame + PERIOD) {
        const uint64_t observed = now_ns();
        if (tracked && active->queued && counters->errors == stream->errors)
            record(active->request, "first_return", observed);
        record(active->request, "played", observed);
        active->played = 1;
    }
    if (advanced >= active->end_frame) {
        record(active->request, "finished", now_ns());
        active->request.id = CHIME_NONE;
    }
}

static int has_room(const struct playback *stream)
{
    if (!stream->tracked || counters->prepares != stream->prepare)
        return 1;
    const uint64_t completed = counters->ok - stream->returned + counters->errors - stream->errors;
    return stream->written < completed * PERIOD + WRITE_AHEAD;
}

static void *play(void *unused)
{
    (void)unused;
    struct playback stream = playback_position();
    struct playing_chime active = {0};
    int32_t samples[PERIOD * CHANNELS];
    snd_pcm_status_t *status;
    snd_pcm_status_alloca(&status);
    for (;;) {
        const unsigned offset = stream.written % PERIOD;
        observe(&stream, &active, status);
        if (!has_room(&stream)) {
            wait_for_work(1);
            continue;
        }
        if (!offset) {
            const struct request next = next_request();
            if (next.id) {
                if (active.request.id)
                    record(active.request, "superseded", now_ns());
                active = (struct playing_chime){
                    .request = next,
                    .first_frame = stream.written,
                    .end_frame = stream.written + chime_frames(next.id)
                };
            }
            const int audible = active.request.id && stream.written < active.end_frame;
            make_period(audible ? active.request.id : CHIME_NONE,
                        audible ? stream.written - active.first_frame : 0, samples);
        }
        const snd_pcm_sframes_t n = snd_pcm_writei(pcm, samples + offset * CHANNELS,
                                                   PERIOD - offset);
        if (n > 0) {
            stream.written += n;
            if (active.request.id && stream.written == active.first_frame + PERIOD)
                record(active.request, "written", now_ns());
            continue;
        }
        if (n == -EPIPE) {
            if (active.request.id) {
                record(active.request, "stopped", now_ns());
                active.request.id = CHIME_NONE;
            }
            require_alsa(snd_pcm_prepare(pcm), "recover playback");
            stream = playback_position();
            fputs("playback recovered\n", stdout);
            continue;
        }
        if (n != -EAGAIN && n != -EINTR)
            require_alsa(n, "write playback");
        wait_for_work(offset);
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
