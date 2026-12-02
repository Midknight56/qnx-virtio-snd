#include <alsa/asoundlib.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

enum { RATE = 22050, PERIOD = 126, RING = 504, BURSTS = 100, BLOCKS = 3, GUARD = 310 };

static int configure(snd_pcm_t *pcm)
{
    snd_pcm_hw_params_t *hw;
    snd_pcm_sw_params_t *sw;
    snd_pcm_uframes_t boundary, ring, period;
    snd_pcm_hw_params_alloca(&hw);
    snd_pcm_sw_params_alloca(&sw);

    #define SETUP(call) do {                                      \
        int rc = (call);                                          \
        if (rc < 0) {                                             \
            fprintf(stderr, "%s: %d\n", #call, rc);                \
            return rc;                                            \
        }                                                         \
    } while (0)
    SETUP(snd_pcm_hw_params_any(pcm, hw));
    SETUP(snd_pcm_hw_params_set_access(pcm, hw, SND_PCM_ACCESS_RW_INTERLEAVED));
    SETUP(snd_pcm_hw_params_set_format(pcm, hw, SND_PCM_FORMAT_S16_LE));
    SETUP(snd_pcm_hw_params_set_channels(pcm, hw, 1));
    SETUP(snd_pcm_hw_params_set_rate(pcm, hw, RATE, 0));
    SETUP(snd_pcm_hw_params_set_period_size(pcm, hw, PERIOD, 0));
    SETUP(snd_pcm_hw_params_set_buffer_size(pcm, hw, RING));
    SETUP(snd_pcm_hw_params(pcm, hw));
    SETUP(snd_pcm_get_params(pcm, &ring, &period));
    if (ring != RING || period != PERIOD) {
        fprintf(stderr, "tail probe geometry: period=%lu ring=%lu\n",
                (unsigned long)period, (unsigned long)ring);
        return -EINVAL;
    }

    SETUP(snd_pcm_sw_params_current(pcm, sw));
    SETUP(snd_pcm_sw_params_get_boundary(sw, &boundary));
    SETUP(snd_pcm_sw_params_set_start_threshold(pcm, sw, boundary));
    SETUP(snd_pcm_sw_params_set_stop_threshold(pcm, sw, RING));
    SETUP(snd_pcm_sw_params(pcm, sw));
    #undef SETUP
    return 0;
}

static int write_block(snd_pcm_t *pcm, unsigned block)
{
    int16_t samples[PERIOD];
    const int16_t marker = block ? 2048 + 96 * block : 0;
    for (unsigned i = 0; i < PERIOD; ++i)
        samples[i] = marker;

    for (unsigned offset = 0; offset < PERIOD;) {
        snd_pcm_sframes_t written = snd_pcm_writei(pcm, samples + offset, PERIOD - offset);
        if (written < 0)
            return written;
        if (!written)
            return -EIO;
        offset += written;
    }
    return 0;
}

static int wait_for_xrun(snd_pcm_t *pcm, unsigned *empty)
{
    snd_pcm_status_t *status;
    snd_pcm_status_alloca(&status);
    const struct timespec pause = { .tv_nsec = 1000000 };
    for (unsigned i = 0; i < 2000; ++i) {
        int rc = snd_pcm_status(pcm, status);
        if (rc < 0)
            return rc;
        if (snd_pcm_status_get_state(status) == SND_PCM_STATE_XRUN) {
            if (snd_pcm_status_get_avail(status) == RING && !snd_pcm_status_get_delay(status))
                ++*empty;
            return 0;
        }
        nanosleep(&pause, NULL);
    }
    return -ETIMEDOUT;
}

static int write_recording_guard(snd_pcm_t *pcm)
{
    unsigned empty = 0;
    for (unsigned burst = 0; burst < 8; ++burst) {
        int rc = snd_pcm_prepare(pcm);
        for (unsigned i = 0; rc == 0 && i < BLOCKS; ++i)
            rc = write_block(pcm, GUARD);
        if (rc == 0)
            rc = snd_pcm_start(pcm);
        if (rc == 0)
            rc = wait_for_xrun(pcm, &empty);
        if (rc < 0)
            return rc;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const int drain = strcmp(argv[1], "drain") == 0;
    const int pad = strcmp(argv[1], "pad") == 0;
    const int resume = strcmp(argv[1], "resume") == 0;
    if (!drain && !pad && !resume && strcmp(argv[1], "plain"))
        return 2;
    const struct timespec gap = { .tv_nsec = 20000000 };
    const struct timespec late = { .tv_nsec = 40000000 };
    snd_pcm_t *pcm;
    int rc = snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, 0);
    if (rc < 0) {
        fprintf(stderr, "tail probe open: %d\n", rc);
        return 1;
    }

    const unsigned runs = BURSTS + resume;
    unsigned burst = 0, empty = 0, xruns = 0, drains = 0;
    const char *step = "configure";
    rc = configure(pcm);
    for (; rc == 0 && burst < runs; ++burst) {
        step = "prepare";
        rc = snd_pcm_prepare(pcm);
        if (rc < 0)
            break;
        step = "write";
        for (unsigned block = 1; rc == 0 && block <= BLOCKS; ++block)
            rc = write_block(pcm, burst * BLOCKS + block);
        if (rc == 0 && pad)
            rc = write_block(pcm, 0);
        if (rc == 0) {
            step = "start";
            rc = snd_pcm_start(pcm);
        }
        if (rc < 0)
            break;
        if (drain || (resume && burst == BURSTS)) {
            step = "drain";
            rc = snd_pcm_drain(pcm);
            if (rc == 0)
                ++drains;
        } else {
            if (resume)
                nanosleep(&late, NULL);
            step = "observe XRUN";
            rc = wait_for_xrun(pcm, &empty);
            if (rc == 0)
                ++xruns;
        }
        if (rc < 0)
            break;
        if (!resume)
            nanosleep(&gap, NULL);
    }
    if (rc == 0) {
        /* Start a separate run past the measured underrun or drain. */
        step = "recording guard";
        rc = write_recording_guard(pcm);
    }
    snd_pcm_close(pcm);
    if (rc < 0) {
        fprintf(stderr, "tail probe %s, burst %u: %d\n", step, burst + 1, rc);
        return 1;
    }
    printf("bursts=%u blocks=%u xrun=%u xrun_empty=%u drains=%u silent_periods=%u\n",
           burst, burst * BLOCKS, xruns, empty, drains, pad ? burst : 0);
    return 0;
}
