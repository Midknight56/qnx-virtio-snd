#include "vsnd_proto.h"

#include <errno.h>
#include <string.h>

static uint32_t info_size(enum vsnd_request code)
{
    switch (code) {
    case VSND_JACK_INFO:
        return sizeof(struct vsnd_jack_info);
    case VSND_PCM_INFO:
        return sizeof(struct vsnd_pcm_info);
    case VSND_CHMAP_INFO:
        return sizeof(struct vsnd_chmap_info);
    default:
        return 0;
    }
}

static struct vsnd_pcm_hdr pcm_header(enum vsnd_request code, uint32_t stream)
{
    return (struct vsnd_pcm_hdr){
        .hdr.code = vsnd_put32(code),
        .stream_id = vsnd_put32(stream)
    };
}

int vsnd_build_query(struct vsnd_query *out, enum vsnd_request code,
                     uint32_t first, uint32_t count)
{
    uint32_t size = info_size(code);
    if (!out || !size)
        return EINVAL;

    *out = (struct vsnd_query){
        .hdr.code = vsnd_put32(code),
        .start_id = vsnd_put32(first),
        .count = vsnd_put32(count),
        .size = vsnd_put32(size)
    };
    return 0;
}

int vsnd_build_remap(struct vsnd_jack_remap *out, uint32_t jack,
                     uint32_t association, uint32_t sequence)
{
    if (!out)
        return EINVAL;

    *out = (struct vsnd_jack_remap){
        .hdr.hdr.code = vsnd_put32(VSND_JACK_REMAP),
        .hdr.jack_id = vsnd_put32(jack),
        .association = vsnd_put32(association),
        .sequence = vsnd_put32(sequence)
    };
    return 0;
}

int vsnd_build_params(struct vsnd_pcm_set_params *out, uint32_t stream,
                      const struct vsnd_params *params)
{
    if (!out || !params)
        return EINVAL;

    *out = (struct vsnd_pcm_set_params){
        .hdr = pcm_header(VSND_PCM_SET_PARAMS, stream),
        .buffer_bytes = vsnd_put32(params->buffer_bytes),
        .period_bytes = vsnd_put32(params->period_bytes),
        .features = vsnd_put32(params->features),
        .channels = params->channels,
        .format = params->format,
        .rate = params->rate,
        .padding = 0
    };
    return 0;
}

int vsnd_build_control(struct vsnd_pcm_hdr *out, enum vsnd_request code, uint32_t stream)
{
    if (!out)
        return EINVAL;

    switch (code) {
    case VSND_PCM_PREPARE:
    case VSND_PCM_RELEASE:
    case VSND_PCM_START:
    case VSND_PCM_STOP:
        *out = pcm_header(code, stream);
        return 0;
    default:
        return EINVAL;
    }
}

int vsnd_build_xfer(struct vsnd_pcm_xfer *out, uint32_t stream)
{
    if (!out)
        return EINVAL;

    out->stream_id = vsnd_put32(stream);
    return 0;
}

int vsnd_parse_status(const void *reply, size_t length)
{
    struct vsnd_hdr header;
    if (!reply)
        return EINVAL;
    if (length < sizeof header)
        return EMSGSIZE;
    memcpy(&header, reply, sizeof header);

    switch (vsnd_get32(header.code)) {
    case VSND_S_OK:
        return 0;
    case VSND_S_BAD_MSG:
        return EINVAL;
    case VSND_S_NOT_SUPP:
        return ENOTSUP;
    case VSND_S_IO_ERR:
        return EIO;
    default:
        return EPROTO;
    }
}

int vsnd_parse_info(enum vsnd_request query, uint32_t count, const void *reply,
                    size_t length, const void **records)
{
    uint32_t size = info_size(query);
    if (!records || !size)
        return EINVAL;

    int error = vsnd_parse_status(reply, length);
    if (error)
        return error;

    /* Divide the available bytes before comparing the count to avoid overflow. */
    if (count > (length - sizeof(struct vsnd_hdr)) / size)
        return EMSGSIZE;

    *records = (const unsigned char *)reply + sizeof(struct vsnd_hdr);
    return 0;
}

int vsnd_parse_xfer(const void *status, size_t length, uint32_t *latency_bytes)
{
    struct vsnd_pcm_status reply;
    if (!status || !latency_bytes)
        return EINVAL;
    if (length < sizeof reply)
        return EMSGSIZE;

    int error = vsnd_parse_status(status, length);
    if (error)
        return error;

    memcpy(&reply, status, sizeof reply);
    *latency_bytes = vsnd_get32(reply.latency_bytes);
    return 0;
}

int vsnd_parse_event(const void *event, size_t length, enum vsnd_event_code *code,
                     uint32_t *data)
{
    struct vsnd_event message;
    if (!event || !code || !data)
        return EINVAL;
    if (length < sizeof message)
        return EMSGSIZE;
    memcpy(&message, event, sizeof message);

    uint32_t event_code = vsnd_get32(message.hdr.code);
    switch (event_code) {
    case VSND_EVT_JACK_CONNECTED:
    case VSND_EVT_JACK_DISCONNECTED:
    case VSND_EVT_PCM_PERIOD_ELAPSED:
    case VSND_EVT_PCM_XRUN:
        *code = (enum vsnd_event_code)event_code;
        *data = vsnd_get32(message.data);
        return 0;
    default:
        return EPROTO;
    }
}
