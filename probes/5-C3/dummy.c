#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <time.h>

#include <snd/audio_driver.h>

enum {
    CHANNELS = 2,
    SAMPLE_RATE = 48000,
    FRAME_BYTES = CHANNELS * 2,
    NS_PER_SECOND = 1000000000
};

struct pcm_subchn_context {
    ado_pcm_subchn_t *subchn;
    uint32_t buffer_bytes;
    uint32_t period_bytes;
    uint32_t offset;
    unsigned periods;
    uint64_t period_ns;
    struct timespec deadline;
    bool running;
};

struct hw_context {
    ado_pcm_t *pcm;
    pthread_t thread;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    struct pcm_subchn_context playback;
    bool closing;
};

static void advance_deadline(struct pcm_subchn_context *playback)
{
    uint64_t ns = playback->deadline.tv_nsec + playback->period_ns;
    playback->deadline.tv_sec += ns / NS_PER_SECOND;
    playback->deadline.tv_nsec = ns % NS_PER_SECOND;
}

static void *playback_timer(void *arg)
{
    struct hw_context *hw = arg;
    struct pcm_subchn_context *playback = &hw->playback;

    pthread_mutex_lock(&hw->lock);
    while (!hw->closing) {
        if (!playback->running) {
            pthread_cond_wait(&hw->changed, &hw->lock);
            continue;
        }
        struct timespec deadline = playback->deadline;
        int status = pthread_cond_clockwait(&hw->changed, &hw->lock, CLOCK_MONOTONIC, &deadline);
        if (status != ETIMEDOUT || !playback->running || hw->closing) {
            continue;
        }

        advance_deadline(playback);
        pthread_mutex_unlock(&hw->lock);
        /* The channel lock keeps the stream alive through the notification. */
        if (ado_pcm_trylock(hw->pcm, ADO_PCM_CHANNEL_PLAYBACK) == EOK) {
            pthread_mutex_lock(&hw->lock);
            ado_pcm_subchn_t *subchn = NULL;
            if (playback->running && !hw->closing) {
                playback->offset = (playback->offset + playback->period_bytes) % playback->buffer_bytes;
                playback->periods++;
                subchn = playback->subchn;
            }
            pthread_mutex_unlock(&hw->lock);
            if (subchn != NULL) {
                dma_interrupt(subchn);
            }
            ado_pcm_unlock(hw->pcm, ADO_PCM_CHANNEL_PLAYBACK);
        }
        pthread_mutex_lock(&hw->lock);
    }
    pthread_mutex_unlock(&hw->lock);
    return NULL;
}

static int32_t acquire(struct hw_context *hw, struct pcm_subchn_context **stream,
                       ado_pcm_hw_params_t *params, ado_pcm_subchn_t *subchn, uint32_t *why_failed)
{
    struct pcm_subchn_context *playback = &hw->playback;
    *stream = NULL;
    if (playback->subchn != NULL) {
        *why_failed = ADO_PCM_PARAMS_NO_CHANNEL;
        return EBUSY;
    }

    int status = ado_subchn_buf_alloc(subchn, params, 0);
    if (status != EOK) {
        return status;
    }

    pthread_mutex_lock(&hw->lock);
    playback->subchn = subchn;
    playback->buffer_bytes = params->frag_size * params->nfrags;
    playback->period_bytes = params->frag_size;
    playback->period_ns = (uint64_t)params->frag_size * NS_PER_SECOND / (SAMPLE_RATE * FRAME_BYTES);
    *stream = playback;
    pthread_mutex_unlock(&hw->lock);
    return EOK;
}

static int32_t release(struct hw_context *hw, struct pcm_subchn_context *playback)
{
    pthread_mutex_lock(&hw->lock);
    ado_pcm_subchn_t *subchn = playback->subchn;
    unsigned periods = playback->periods;
    *playback = (struct pcm_subchn_context){0};
    pthread_cond_signal(&hw->changed);
    pthread_mutex_unlock(&hw->lock);
    ado_subchn_buf_free(subchn);
    ado_debug(DB_LVL_DRIVER, "dummy: closed after %u periods", periods);
    return EOK;
}

static int32_t prepare(struct hw_context *hw, struct pcm_subchn_context *playback)
{
    pthread_mutex_lock(&hw->lock);
    playback->offset = 0;
    pthread_mutex_unlock(&hw->lock);
    return EOK;
}

static int32_t trigger(struct hw_context *hw, struct pcm_subchn_context *playback,
                       enum pcm_trigger command)
{
    pthread_mutex_lock(&hw->lock);
    playback->running = command == ADO_PCM_TRIGGER_GO;
    if (playback->running) {
        clock_gettime(CLOCK_MONOTONIC, &playback->deadline);
        advance_deadline(playback);
    }
    pthread_cond_signal(&hw->changed);
    pthread_mutex_unlock(&hw->lock);
    return EOK;
}

static uint32_t position(struct hw_context *hw, struct pcm_subchn_context *playback,
                         const ado_pcm_hw_params_t *params, uint32_t *level)
{
    (void)params;
    if (level != NULL) {
        *level = 0;
    }
    pthread_mutex_lock(&hw->lock);
    uint32_t offset = playback->offset;
    pthread_mutex_unlock(&hw->lock);
    return offset;
}

static ado_pcm_cap_t capabilities = {
    .chn_flags = SNDRV_PCM_INFO_BLOCK_TRANSFER | SNDRV_PCM_INFO_INTERLEAVED |
                 SNDRV_PCM_INFO_MMAP | SNDRV_PCM_INFO_MMAP_VALID,
    .formats = ADO_PCM_FMTBIT_S16_LE,
    .rates = ADO_PCM_RATE_48000,
    .min_rate = SAMPLE_RATE,
    .max_rate = SAMPLE_RATE,
    .min_voices = CHANNELS,
    .max_voices = CHANNELS,
    .min_fragsize = 64,
    .max_fragsize = 65536,
    .max_dma_size = 262144
};

static ado_pcm_hw_t callbacks = {
    .acquire = acquire,
    .release = release,
    .prepare = prepare,
    .trigger = trigger,
    .position = position
};

int32_t card_dll_init(struct hw_context **context, ado_card_t *card)
{
    struct hw_context *hw = calloc(1, sizeof(*hw));
    if (hw == NULL) {
        return -1;
    }
    int status = pthread_mutex_init(&hw->lock, NULL);
    if (status != EOK) {
        free(hw);
        errno = status;
        return -1;
    }
    status = pthread_cond_init(&hw->changed, NULL);
    if (status != EOK) {
        pthread_mutex_destroy(&hw->lock);
        free(hw);
        errno = status;
        return -1;
    }

    status = pthread_create(&hw->thread, NULL, playback_timer, hw);
    if (status != EOK) {
        pthread_cond_destroy(&hw->changed);
        pthread_mutex_destroy(&hw->lock);
        free(hw);
        errno = status;
        return -1;
    }

    ado_pcm_config_t config = {
        .subchns = 1,
        .capabilities = &capabilities,
        .hw_funcs = &callbacks
    };
    ado_card_set_shortname(card, "Dummy");
    ado_card_set_longname(card, "Dummy playback probe", 0);
    *context = hw;
    hw->pcm = ado_pcm_create(card, "Dummy playback", 0, "dummy", &config, NULL);
    if (hw->pcm == NULL) {
        int error = errno;
        *context = NULL;
        card_dll_destroy(hw);
        errno = error;
        return -1;
    }

    ado_debug(DB_LVL_DRIVER, "dummy: registered one playback PCM without a mixer");
    return EOK;
}

int32_t card_dll_destroy(struct hw_context *hw)
{
    pthread_mutex_lock(&hw->lock);
    hw->closing = true;
    pthread_cond_signal(&hw->changed);
    pthread_mutex_unlock(&hw->lock);
    pthread_join(hw->thread, NULL);
    pthread_cond_destroy(&hw->changed);
    pthread_mutex_destroy(&hw->lock);
    free(hw);
    return EOK;
}

void dll_version(int *major, int *minor, const char **date)
{
    *major = ADO_MAJOR_VERSION;
    *minor = 1;
    *date = __DATE__;
}
