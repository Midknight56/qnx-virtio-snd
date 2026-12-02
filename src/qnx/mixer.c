#ifdef __QNXNTO__
#include <snd/audio_driver.h>
#endif
#include <errno.h>
#include <string.h>
#include "../../tools/vsnd-status.h"

struct pcm_subchn_context *vsnd_card_playback(HW_CONTEXT_T *hw);
ado_pcm_t *vsnd_play_pcm(struct pcm_subchn_context *play);

int vsnd_mixer_register(ado_card_t *card, ado_pcm_t *playback)
{
    if (!card || !playback)
        return EINVAL;
    int error = ado_pcm_symname(playback, ADO_PCM_CHANNEL_PLAYBACK, "virtio_mix");
    return error < 0 ? (errno ? errno : EIO) : error;
}

int32_t card_dll_ctrl_devctl(uint32_t cmd, uint8_t *msg, uint16_t *size,
                            HW_CONTEXT_T *hw)
{
    if (cmd != (uint32_t)VSND_GET_PLAYBACK || !hw || !msg || !size ||
        *size < sizeof(struct vsnd_playback_status)) {
        errno = EINVAL;
        return -1;
    }

    struct pcm_subchn_context *play = vsnd_card_playback(hw);
    ado_pcm_t *pcm = play ? vsnd_play_pcm(play) : NULL;
    const ado_pcm_cap_t *caps = pcm ? ado_pcm_caps(pcm, ADO_PCM_CHANNEL_PLAYBACK) : NULL;
    if (!caps) {
        errno = ENODEV;
        return -1;
    }

    const struct vsnd_playback_status status = {
        .formats = caps->formats,
        .rates = caps->rates,
        .device = ado_pcm_get_devno(pcm),
        .min_rate = caps->min_rate,
        .max_rate = caps->max_rate,
        .min_channels = caps->min_voices,
        .max_channels = caps->max_voices,
    };
    memcpy(msg, &status, sizeof status);
    *size = sizeof status;
    return 0;
}
