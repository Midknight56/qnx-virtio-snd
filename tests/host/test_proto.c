#include "check.h"
#include "vsnd_proto.h"

#include <errno.h>
#include <string.h>

static int check_queries(void)
{
    const struct {
        enum vsnd_request code;
        uint8_t code_bytes[4];
        size_t size;
    } queries[] = {
        {VSND_JACK_INFO, {0x01, 0x00}, sizeof(struct vsnd_jack_info)},
        {VSND_PCM_INFO, {0x00, 0x01}, sizeof(struct vsnd_pcm_info)},
        {VSND_CHMAP_INFO, {0x00, 0x02}, sizeof(struct vsnd_chmap_info)}
    };

    for (size_t i = 0; i < sizeof queries / sizeof queries[0]; ++i) {
        struct vsnd_query query;
        uint8_t expected[] = {
            0, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 2, 0, 0, 0,
            (uint8_t)queries[i].size, 0, 0, 0
        };
        memcpy(expected, queries[i].code_bytes, sizeof queries[i].code_bytes);
        memset(&query, 0xff, sizeof query);
        CHECK(vsnd_build_query(&query, queries[i].code, 0x12345678, 2) == 0);
        CHECK(memcmp(&query, expected, sizeof query) == 0);
    }

    struct vsnd_query query;
    CHECK(vsnd_build_query(&query, VSND_PCM_START, 0, 1) == EINVAL);
    CHECK(vsnd_build_query(NULL, VSND_PCM_INFO, 0, 1) == EINVAL);
    return 0;
}

static int check_commands(void)
{
    struct vsnd_jack_remap remap;
    const uint8_t remap_bytes[] = {
        2, 0, 0, 0, 0xef, 0xcd, 0xab, 0x89, 0x0a, 0, 0, 0, 0x0b, 0, 0, 0
    };
    CHECK(vsnd_build_remap(&remap, 0x89abcdef, 10, 11) == 0);
    CHECK(memcmp(&remap, remap_bytes, sizeof remap) == 0);
    CHECK(vsnd_build_remap(NULL, 0, 0, 0) == EINVAL);

    struct vsnd_pcm_set_params message;
    const struct vsnd_params params = {0x1234, 0x234, 0x104, 2, VSND_FMT_S16, VSND_RATE_48000};
    const uint8_t params_bytes[] = {
        0x01, 0x01, 0, 0, 0x78, 0x56, 0x34, 0x12,
        0x34, 0x12, 0, 0, 0x34, 0x02, 0, 0, 0x04, 0x01, 0, 0, 2, 5, 7, 0
    };
    memset(&message, 0xff, sizeof message);
    CHECK(vsnd_build_params(&message, 0x12345678, &params) == 0);
    CHECK(memcmp(&message, params_bytes, sizeof message) == 0);
    CHECK(vsnd_build_params(&message, 0, NULL) == EINVAL);
    CHECK(vsnd_build_params(NULL, 0, &params) == EINVAL);

    const enum vsnd_request commands[] = {
        VSND_PCM_PREPARE, VSND_PCM_RELEASE, VSND_PCM_START, VSND_PCM_STOP
    };
    struct vsnd_pcm_hdr control;
    for (size_t i = 0; i < sizeof commands / sizeof commands[0]; ++i) {
        const uint8_t control_bytes[] = {
            (uint8_t)(2 + i), 1, 0, 0, 0x78, 0x56, 0x34, 0x12
        };
        CHECK(vsnd_build_control(&control, commands[i], 0x12345678) == 0);
        CHECK(memcmp(&control, control_bytes, sizeof control) == 0);
    }
    CHECK(vsnd_build_control(&control, VSND_PCM_SET_PARAMS, 0) == EINVAL);
    CHECK(vsnd_build_control(NULL, VSND_PCM_START, 0) == EINVAL);

    struct vsnd_pcm_xfer xfer;
    const uint8_t xfer_bytes[] = {0xef, 0xcd, 0xab, 0x89};
    CHECK(vsnd_build_xfer(&xfer, 0x89abcdef) == 0);
    CHECK(memcmp(&xfer, xfer_bytes, sizeof xfer) == 0);
    CHECK(vsnd_build_xfer(NULL, 0) == EINVAL);
    return 0;
}

static int check_replies(void)
{
    uint8_t storage[] = {0xff, 0, 0x80, 0, 0, 0xef, 0xcd, 0xab, 0x89};
    uint8_t *reply = storage + 1;
    size_t length = sizeof storage - 1;
    uint32_t latency = 0;
    CHECK(vsnd_parse_status(reply, 4) == 0);
    CHECK(vsnd_parse_xfer(reply, length, &latency) == 0);
    CHECK(latency == 0x89abcdef);

    latency = 42;
    CHECK(vsnd_parse_status(reply, 3) == EMSGSIZE);
    CHECK(vsnd_parse_xfer(reply, length - 1, &latency) == EMSGSIZE);
    CHECK(latency == 42);
    CHECK(vsnd_parse_status(NULL, length) == EINVAL);
    CHECK(vsnd_parse_xfer(reply, length, NULL) == EINVAL);

    const int errors[] = {EINVAL, ENOTSUP, EIO, EPROTO};
    for (size_t i = 0; i < sizeof errors / sizeof errors[0]; ++i) {
        reply[0] = (uint8_t)(i + 1);
        CHECK(vsnd_parse_status(reply, length) == errors[i]);
        CHECK(vsnd_parse_xfer(reply, length, &latency) == errors[i]);
        CHECK(latency == 42);
    }
    return 0;
}

static int check_info(void)
{
    const struct {
        enum vsnd_request code;
        size_t size;
    } queries[] = {
        {VSND_JACK_INFO, sizeof(struct vsnd_jack_info)},
        {VSND_PCM_INFO, sizeof(struct vsnd_pcm_info)},
        {VSND_CHMAP_INFO, sizeof(struct vsnd_chmap_info)}
    };
    uint8_t reply[sizeof(struct vsnd_hdr) + 2 * sizeof(struct vsnd_pcm_info)] = {
        0, 0x80, 0, 0, 0x78, 0x56, 0x34, 0x12
    };
    const void *records = NULL;
    for (size_t i = 0; i < sizeof queries / sizeof queries[0]; ++i) {
        size_t capacity = sizeof(struct vsnd_hdr) + 2 * queries[i].size;
        CHECK(vsnd_parse_info(queries[i].code, 2, reply, capacity, &records) == 0);
        CHECK(records == reply + sizeof(struct vsnd_hdr));
        vsnd_le32 node;
        memcpy(&node, records, sizeof node);
        CHECK(vsnd_get32(node) == 0x12345678);

        records = reply;
        CHECK(vsnd_parse_info(queries[i].code, 2, reply, capacity - 1, &records) == EMSGSIZE);
        CHECK(vsnd_parse_info(queries[i].code, UINT32_MAX, reply, capacity, &records) == EMSGSIZE);
        CHECK(records == reply);
    }
    CHECK(vsnd_parse_info(VSND_PCM_INFO, 0, reply, 4, &records) == 0);
    CHECK(records == reply + 4);
    CHECK(vsnd_parse_info(VSND_PCM_INFO, 0, reply, 3, &records) == EMSGSIZE);
    CHECK(vsnd_parse_info(VSND_PCM_PREPARE, 1, reply, sizeof reply, &records) == EINVAL);
    CHECK(vsnd_parse_info(VSND_PCM_INFO, 1, reply, sizeof reply, NULL) == EINVAL);
    records = NULL;
    reply[0] = 3;
    CHECK(vsnd_parse_info(VSND_PCM_INFO, 1, reply, 4, &records) == EIO);
    CHECK(records == NULL);
    return 0;
}

static int check_events(void)
{
    const struct {
        enum vsnd_event_code code;
        uint8_t low, high;
    } events[] = {
        {VSND_EVT_JACK_CONNECTED, 0, 0x10}, {VSND_EVT_JACK_DISCONNECTED, 1, 0x10},
        {VSND_EVT_PCM_PERIOD_ELAPSED, 0, 0x11}, {VSND_EVT_PCM_XRUN, 1, 0x11}
    };
    enum vsnd_event_code code = VSND_EVT_JACK_CONNECTED;
    uint32_t data = 0;
    uint8_t event[] = {0, 0, 0, 0, 0x78, 0x56, 0x34, 0x12};

    for (size_t i = 0; i < sizeof events / sizeof events[0]; ++i) {
        event[0] = events[i].low;
        event[1] = events[i].high;
        CHECK(vsnd_parse_event(event, sizeof event, &code, &data) == 0);
        CHECK(code == events[i].code);
        CHECK(data == 0x12345678);
    }

    data = 42;
    event[0] = 2;
    CHECK(vsnd_parse_event(event, sizeof event - 1, &code, &data) == EMSGSIZE);
    CHECK(vsnd_parse_event(event, sizeof event, &code, &data) == EPROTO);
    CHECK(code == VSND_EVT_PCM_XRUN);
    CHECK(data == 42);
    CHECK(vsnd_parse_event(event, sizeof event, NULL, &data) == EINVAL);
    CHECK(vsnd_parse_event(event, sizeof event, &code, NULL) == EINVAL);
    return 0;
}

int main(void)
{
    if (check_queries() || check_commands() || check_replies() ||
        check_info() || check_events())
        return 1;
    puts("Protocol checks passed");
    return 0;
}
