#include "chime.h"

#include <math.h>
#include <string.h>

struct segment {
    unsigned hz;
    unsigned ms;
};

struct pattern {
    const char *name;
    struct segment segments[7];
    unsigned count;
};

static const struct pattern patterns[] = {
    [CHIME_DING] = { "ding", {{880, 200}}, 1 },
    [CHIME_WARN] = { "warn", {{1100, 160}, {0, 100}, {660, 200}}, 3 },
    [CHIME_SEATBELT] = {
        "seatbelt", {{550, 200}, {0, 120}, {550, 200}, {0, 120},
                     {550, 200}, {0, 120}, {550, 200}}, 7
    }
};

const char *chime_name(enum chime_id id)
{
    return id >= CHIME_DING && id <= CHIME_SEATBELT ? patterns[id].name : NULL;
}

enum chime_id chime_parse(const char *text, size_t size)
{
    if (size && text[size - 1] == '\n')
        --size;
    for (enum chime_id id = CHIME_DING; id <= CHIME_SEATBELT; ++id) {
        const char *name = chime_name(id);
        if (strlen(name) == size && memcmp(text, name, size) == 0)
            return id;
    }
    return CHIME_NONE;
}

enum chime_id chime_decode(const struct chime_message *msg, size_t size)
{
    if (size != sizeof *msg || msg->type != CHIME_MESSAGE_TYPE ||
        msg->version != CHIME_VERSION || msg->id < CHIME_DING || msg->id > CHIME_SEATBELT)
        return CHIME_NONE;
    return (enum chime_id)msg->id;
}

unsigned chime_frames(enum chime_id id)
{
    if (!chime_name(id))
        return 0;
    const struct pattern *pattern = &patterns[id];
    unsigned frames = 0;
    for (unsigned i = 0; i < pattern->count; ++i)
        frames += pattern->segments[i].ms * (CHIME_RATE / 1000);
    return frames;
}

int16_t chime_sample(enum chime_id id, unsigned frame)
{
    if (!chime_name(id))
        return 0;
    const struct pattern *pattern = &patterns[id];
    const unsigned ramp = CHIME_RATE / 500;
    for (unsigned i = 0; i < pattern->count; ++i) {
        const struct segment *segment = &pattern->segments[i];
        const unsigned frames = segment->ms * (CHIME_RATE / 1000);
        if (frame >= frames) {
            frame -= frames;
            continue;
        }
        if (!segment->hz)
            return 0;
        const unsigned last = frames - 1 - frame;
        const unsigned edge = frame < last ? frame : last;
        const double gain = edge < ramp ? (double)edge / ramp : 1.0;
        const double phase = 6.283185307179586 * segment->hz * frame / CHIME_RATE;
        return (int16_t)(8192 * gain * sin(phase));
    }
    return 0;
}
