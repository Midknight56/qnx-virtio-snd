#ifndef VSND_PROTO_H
#define VSND_PROTO_H

#include <stddef.h>
#include <stdint.h>

/* Virtio 1.2 section 5.14. Byte arrays are safe at any wire alignment. */
typedef struct { uint8_t byte[4]; } vsnd_le32;
typedef struct { uint8_t byte[8]; } vsnd_le64;

static inline vsnd_le32 vsnd_put32(uint32_t value)
{
    vsnd_le32 word;
    for (size_t i = 0; i < sizeof word.byte; ++i)
        word.byte[i] = (uint8_t)(value >> (8 * i));
    return word;
}

static inline uint32_t vsnd_get32(vsnd_le32 word)
{
    uint32_t value = 0;
    for (size_t i = 0; i < sizeof word.byte; ++i)
        value |= (uint32_t)word.byte[i] << (8 * i);
    return value;
}

static inline vsnd_le64 vsnd_put64(uint64_t value)
{
    vsnd_le64 word;
    for (size_t i = 0; i < sizeof word.byte; ++i)
        word.byte[i] = (uint8_t)(value >> (8 * i));
    return word;
}

static inline uint64_t vsnd_get64(vsnd_le64 word)
{
    uint64_t value = 0;
    for (size_t i = 0; i < sizeof word.byte; ++i)
        value |= (uint64_t)word.byte[i] << (8 * i);
    return value;
}

enum { VSND_DEVICE_ID = 25, VSND_CHMAP_MAX_SIZE = 18 };
enum vsnd_queue { VSND_CONTROLQ, VSND_EVENTQ, VSND_TXQ, VSND_RXQ };
enum vsnd_direction { VSND_OUTPUT, VSND_INPUT };
enum vsnd_request {
    VSND_JACK_INFO = 1, VSND_JACK_REMAP,
    VSND_PCM_INFO = 0x100, VSND_PCM_SET_PARAMS, VSND_PCM_PREPARE,
    VSND_PCM_RELEASE, VSND_PCM_START, VSND_PCM_STOP, VSND_CHMAP_INFO = 0x200
};
enum vsnd_event_code {
    VSND_EVT_JACK_CONNECTED = 0x1000, VSND_EVT_JACK_DISCONNECTED,
    VSND_EVT_PCM_PERIOD_ELAPSED = 0x1100, VSND_EVT_PCM_XRUN
};
enum vsnd_status {
    VSND_S_OK = 0x8000, VSND_S_BAD_MSG, VSND_S_NOT_SUPP, VSND_S_IO_ERR
};
/* Feature constants are bit indices. */
enum { VSND_JACK_F_REMAP = 0 };
enum {
    VSND_PCM_F_SHMEM_HOST, VSND_PCM_F_SHMEM_GUEST, VSND_PCM_F_MSG_POLLING,
    VSND_PCM_F_EVT_SHMEM_PERIODS, VSND_PCM_F_EVT_XRUNS
};

enum {
    VSND_FMT_IMA_ADPCM,
    VSND_FMT_MU_LAW,
    VSND_FMT_A_LAW,
    VSND_FMT_S8,
    VSND_FMT_U8,
    VSND_FMT_S16,
    VSND_FMT_U16,
    VSND_FMT_S18_3,
    VSND_FMT_U18_3,
    VSND_FMT_S20_3,
    VSND_FMT_U20_3,
    VSND_FMT_S24_3,
    VSND_FMT_U24_3,
    VSND_FMT_S20,
    VSND_FMT_U20,
    VSND_FMT_S24,
    VSND_FMT_U24,
    VSND_FMT_S32,
    VSND_FMT_U32,
    VSND_FMT_FLOAT,
    VSND_FMT_FLOAT64,
    VSND_FMT_DSD_U8,
    VSND_FMT_DSD_U16,
    VSND_FMT_DSD_U32,
    VSND_FMT_IEC958_SUBFRAME
};

enum {
    VSND_RATE_5512,
    VSND_RATE_8000,
    VSND_RATE_11025,
    VSND_RATE_16000,
    VSND_RATE_22050,
    VSND_RATE_32000,
    VSND_RATE_44100,
    VSND_RATE_48000,
    VSND_RATE_64000,
    VSND_RATE_88200,
    VSND_RATE_96000,
    VSND_RATE_176400,
    VSND_RATE_192000,
    VSND_RATE_384000
};

enum {
    VSND_CHMAP_NONE,
    VSND_CHMAP_NA,
    VSND_CHMAP_MONO,
    VSND_CHMAP_FL,
    VSND_CHMAP_FR,
    VSND_CHMAP_RL,
    VSND_CHMAP_RR,
    VSND_CHMAP_FC,
    VSND_CHMAP_LFE,
    VSND_CHMAP_SL,
    VSND_CHMAP_SR,
    VSND_CHMAP_RC,
    VSND_CHMAP_FLC,
    VSND_CHMAP_FRC,
    VSND_CHMAP_RLC,
    VSND_CHMAP_RRC,
    VSND_CHMAP_FLW,
    VSND_CHMAP_FRW,
    VSND_CHMAP_FLH,
    VSND_CHMAP_FCH,
    VSND_CHMAP_FRH,
    VSND_CHMAP_TC,
    VSND_CHMAP_TFL,
    VSND_CHMAP_TFR,
    VSND_CHMAP_TFC,
    VSND_CHMAP_TRL,
    VSND_CHMAP_TRR,
    VSND_CHMAP_TRC,
    VSND_CHMAP_TFLC,
    VSND_CHMAP_TFRC,
    VSND_CHMAP_TSL,
    VSND_CHMAP_TSR,
    VSND_CHMAP_LLFE,
    VSND_CHMAP_RLFE,
    VSND_CHMAP_BC,
    VSND_CHMAP_BLC,
    VSND_CHMAP_BRC
};

struct vsnd_config { vsnd_le32 jacks, streams, chmaps; };
struct vsnd_hdr { vsnd_le32 code; };
struct vsnd_event { struct vsnd_hdr hdr; vsnd_le32 data; };
struct vsnd_query { struct vsnd_hdr hdr; vsnd_le32 start_id, count, size; };
struct vsnd_info { vsnd_le32 hda_fn_nid; };
struct vsnd_jack_hdr { struct vsnd_hdr hdr; vsnd_le32 jack_id; };
struct vsnd_jack_info {
    struct vsnd_info hdr;
    vsnd_le32 features, hda_reg_defconf, hda_reg_caps;
    uint8_t connected, padding[7];
};
struct vsnd_jack_remap { struct vsnd_jack_hdr hdr; vsnd_le32 association, sequence; };
struct vsnd_pcm_hdr { struct vsnd_hdr hdr; vsnd_le32 stream_id; };
struct vsnd_pcm_info {
    struct vsnd_info hdr;
    vsnd_le32 features;
    vsnd_le64 formats, rates;
    uint8_t direction, channels_min, channels_max, padding[5];
};
struct vsnd_pcm_set_params {
    struct vsnd_pcm_hdr hdr;
    vsnd_le32 buffer_bytes, period_bytes, features;
    uint8_t channels, format, rate, padding;
};
struct vsnd_pcm_xfer { vsnd_le32 stream_id; };
struct vsnd_pcm_status { vsnd_le32 status, latency_bytes; };
struct vsnd_chmap_info {
    struct vsnd_info hdr;
    uint8_t direction, channels, positions[VSND_CHMAP_MAX_SIZE];
};

#define VSND_SIZE(tag, bytes) _Static_assert(sizeof(struct vsnd_##tag) == (bytes), #tag)
VSND_SIZE(config, 12);
VSND_SIZE(hdr, 4);
VSND_SIZE(event, 8);
VSND_SIZE(query, 16);
VSND_SIZE(info, 4);
VSND_SIZE(jack_hdr, 8);
VSND_SIZE(jack_info, 24);
VSND_SIZE(jack_remap, 16);
VSND_SIZE(pcm_hdr, 8);
VSND_SIZE(pcm_info, 32);
VSND_SIZE(pcm_set_params, 24);
VSND_SIZE(pcm_xfer, 4);
VSND_SIZE(pcm_status, 8);
VSND_SIZE(chmap_info, 24);
#undef VSND_SIZE

/* 5-A implements the following calls. Return zero or a positive errno.
 * Builders take host values and clear padding. Parsers check length and
 * device status before exposing wire records. Use vsnd_get32/64 to decode. */
struct vsnd_params {
    uint32_t buffer_bytes, period_bytes, features;
    uint8_t channels, format, rate;
};
int vsnd_build_query(struct vsnd_query *out, enum vsnd_request code,
                     uint32_t first, uint32_t count);
int vsnd_build_remap(struct vsnd_jack_remap *out, uint32_t jack,
                     uint32_t association, uint32_t sequence);
int vsnd_build_params(struct vsnd_pcm_set_params *out, uint32_t stream,
                      const struct vsnd_params *params);
int vsnd_build_control(struct vsnd_pcm_hdr *out, enum vsnd_request code, uint32_t stream);
int vsnd_build_xfer(struct vsnd_pcm_xfer *out, uint32_t stream);
int vsnd_parse_status(const void *reply, size_t length);
/* reply starts with status then count records. records borrows the reply. */
int vsnd_parse_info(enum vsnd_request query, uint32_t count, const void *reply,
                    size_t length, const void **records);
int vsnd_parse_xfer(const void *status, size_t length, uint32_t *latency_bytes);
int vsnd_parse_event(const void *event, size_t length, enum vsnd_event_code *code,
                     uint32_t *data);

#endif
