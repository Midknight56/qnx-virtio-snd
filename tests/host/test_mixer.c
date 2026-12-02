#include "check.h"
#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <string.h>

typedef struct ado_card { int unused; } ado_card_t;
typedef struct ado_pcm { int unused; } ado_pcm_t;
typedef struct hw_context { ado_pcm_t *pcm; } HW_CONTEXT_T;
typedef struct pcm_subchn_context { ado_pcm_t *pcm; } PLAY_CONTEXT;
typedef struct {
    uint64_t formats;
    uint32_t rates, min_rate, max_rate, min_voices, max_voices;
} ado_pcm_cap_t;

#define ADO_PCM_CHANNEL_PLAYBACK 0
#define VSND_GET_PLAYBACK 0x1234

static PLAY_CONTEXT play;
static ado_pcm_cap_t caps = { 0x404, 0x84, 8000, 48000, 1, 2 };
static const char *alias;
static int alias_error;

static int ado_pcm_symname(ado_pcm_t *pcm, int direction, const char *name)
{
    CHECK(pcm == play.pcm && direction == ADO_PCM_CHANNEL_PLAYBACK);
    alias = name;
    return alias_error;
}

static uint32_t ado_pcm_get_devno(const ado_pcm_t *pcm)
{
    CHECK(pcm == play.pcm);
    return 3;
}

static ado_pcm_cap_t *ado_pcm_caps(const ado_pcm_t *pcm, int direction)
{
    assert(pcm == play.pcm && direction == ADO_PCM_CHANNEL_PLAYBACK);
    return &caps;
}

struct pcm_subchn_context *vsnd_card_playback(HW_CONTEXT_T *hw)
{
    return hw->pcm ? &play : NULL;
}

ado_pcm_t *vsnd_play_pcm(struct pcm_subchn_context *context)
{
    return context->pcm;
}

#include "../../src/qnx/mixer.c"

int main(void)
{
    ado_card_t card = { 0 };
    ado_pcm_t pcm = { 0 };
    play.pcm = &pcm;
    HW_CONTEXT_T hw = { &pcm };
    struct vsnd_playback_status reply = { 0 };
    uint16_t bytes = sizeof reply;
    uint8_t *data = (uint8_t *)&reply;

    CHECK(vsnd_mixer_register(NULL, &pcm) == EINVAL);
    CHECK(vsnd_mixer_register(&card, NULL) == EINVAL);
    CHECK(vsnd_mixer_register(&card, &pcm) == 0);
    CHECK(strcmp(alias, "virtio_mix") == 0);
    alias_error = EIO;
    CHECK(vsnd_mixer_register(&card, &pcm) == EIO);

    CHECK(card_dll_ctrl_devctl(0, data, &bytes, &hw) != 0);
    --bytes;
    CHECK(card_dll_ctrl_devctl(VSND_GET_PLAYBACK, data, &bytes, &hw) != 0);
    bytes = sizeof reply;
    CHECK(card_dll_ctrl_devctl(VSND_GET_PLAYBACK, data, &bytes, &hw) == 0);
    CHECK(bytes == sizeof reply);
    CHECK(reply.device == 3 && reply.formats == caps.formats && reply.rates == caps.rates);
    CHECK(reply.min_rate == 8000 && reply.max_rate == 48000);
    CHECK(reply.min_channels == 1 && reply.max_channels == 2);
    caps.max_rate = 96000;
    CHECK(card_dll_ctrl_devctl(VSND_GET_PLAYBACK, data, &bytes, &hw) == 0);
    CHECK(reply.max_rate == 96000);
    hw.pcm = NULL;
    CHECK(card_dll_ctrl_devctl(VSND_GET_PLAYBACK, data, &bytes, &hw) != 0);
    puts("PASS mixer route and live playback offer");
    return 0;
}
