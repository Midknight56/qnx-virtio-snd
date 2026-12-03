#ifndef VSND_CHIME_H
#define VSND_CHIME_H

#include <stddef.h>
#include <stdint.h>

#define CHIME_DEVICE "/dev/chime"
#define CHIME_SERVER "chimed"

enum {
    CHIME_RATE = 48000,
    CHIME_MESSAGE_TYPE = 0x5143,
    CHIME_VERSION = 1,
    CHIME_TEXT_MAX = 9,
    CHIME_UID = 51700,
    CHIME_GID = 51700
};

enum chime_id { CHIME_NONE, CHIME_DING, CHIME_WARN, CHIME_SEATBELT };

struct chime_message {
    uint16_t type;
    uint16_t version;
    uint32_t id;
};

enum chime_id chime_parse(const char *text, size_t size);
enum chime_id chime_decode(const struct chime_message *msg, size_t size);
const char *chime_name(enum chime_id id);
unsigned chime_frames(enum chime_id id);
int16_t chime_sample(enum chime_id id, unsigned frame);

#endif
