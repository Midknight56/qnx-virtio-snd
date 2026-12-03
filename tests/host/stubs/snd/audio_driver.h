#ifndef TEST_AUDIO_DRIVER_H
#define TEST_AUDIO_DRIVER_H

#include <stdlib.h>

struct pcm_subchn_context;
typedef struct hw_context HW_CONTEXT_T;
typedef struct ado_card ado_card_t;
typedef struct ado_pcm ado_pcm_t;
typedef struct ado_pcm_subchn ado_pcm_subchn_t;
typedef struct ado_pcm_chmap ado_pcm_chmap_t;

typedef struct {
    uint64_t formats;
    uint32_t chn_flags, min_voices, max_voices, min_frags, min_fragsize;
    uint32_t max_fragsize, max_dma_size, rates, min_rate, max_rate;
} ado_pcm_cap_t;

typedef struct {
    struct { int format, rate, voices; } format;
    struct { uint64_t phys_addr; size_t size; } pcmbuf;
    uint32_t frag_size, nfrags;
} ado_pcm_hw_params_t;

enum pcm_trigger { ADO_PCM_TRIGGER_GO, ADO_PCM_TRIGGER_STOP_DRAIN, ADO_PCM_TRIGGER_STOP_DROP };

typedef struct {
    int32_t (*acquire)(HW_CONTEXT_T *, struct pcm_subchn_context **, ado_pcm_hw_params_t *,
                       ado_pcm_subchn_t *, uint32_t *);
    int32_t (*release)(HW_CONTEXT_T *, struct pcm_subchn_context *);
    int32_t (*prepare)(HW_CONTEXT_T *, struct pcm_subchn_context *);
    int32_t (*trigger)(HW_CONTEXT_T *, struct pcm_subchn_context *, enum pcm_trigger);
    uint32_t (*position)(HW_CONTEXT_T *, struct pcm_subchn_context *,
                         const ado_pcm_hw_params_t *, uint32_t *);
} ado_pcm_hw_t;

typedef struct {
    unsigned subchns;
    ado_pcm_cap_t *capabilities;
    ado_pcm_hw_t *hw_funcs;
    const ado_pcm_chmap_t **chmap_list;
} ado_pcm_config_t;

enum {
    ADO_PCM_RATE_8000 = 1u, ADO_PCM_RATE_11025 = 2u, ADO_PCM_RATE_16000 = 4u,
    ADO_PCM_RATE_22050 = 8u, ADO_PCM_RATE_32000 = 16u, ADO_PCM_RATE_44100 = 32u,
    ADO_PCM_RATE_48000 = 64u, ADO_PCM_RATE_64000 = 128u, ADO_PCM_RATE_88200 = 256u,
    ADO_PCM_RATE_96000 = 512u, ADO_PCM_RATE_176400 = 1024u, ADO_PCM_RATE_192000 = 2048u,
    ADO_PCM_PARAMS_NO_CHANNEL = 1, ADO_PCM_PARAMS_BAD_FORMAT, ADO_PCM_PARAMS_BAD_RATE,
    ADO_PCM_PARAMS_BAD_VOICES, ADO_BUF_DMA_SAFE, ADO_PCM_CHANNEL_PLAYBACK,
    ADO_PCM_FMTBIT_S16_LE = 1, ADO_PCM_FMTBIT_S32_LE = 2,
    SND_PCM_FORMAT_S16_LE = 1, SND_PCM_FORMAT_S32_LE = 2,
    SNDRV_PCM_INFO_BLOCK_TRANSFER = 1, SNDRV_PCM_INFO_INTERLEAVED = 2,
    SNDRV_PCM_INFO_MMAP = 4, SNDRV_PCM_INFO_MMAP_VALID = 8,
    EOK = 0, NOFD = -1, PROT_NOCACHE = 0, MAP_PHYS = 0
};

int mem_offset64(void *, int, size_t, off64_t *, size_t *);
unsigned ado_pcm_get_devno(ado_pcm_t *);
int ado_pcm_get_frags_used_n(ado_pcm_subchn_t *);
int ado_subchn_buf_alloc(ado_pcm_subchn_t *, ado_pcm_hw_params_t *, unsigned);
void ado_subchn_buf_free(ado_pcm_subchn_t *);
int ado_pcm_trylock(ado_pcm_t *, int);
void ado_pcm_unlock(ado_pcm_t *, int);
const ado_pcm_chmap_t *ado_pcm_get_default_chmap(unsigned);
ado_pcm_t *ado_pcm_create(ado_card_t *, const char *, unsigned, const char *,
                          const ado_pcm_config_t *, void *);
void ado_pcm_destroy(ado_pcm_t *);
void dma_interrupt(ado_pcm_subchn_t *);
void ado_error_fmt(const char *, ...) __attribute__((format(printf, 1, 2)));

#endif
