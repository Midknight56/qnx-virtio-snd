#include "chime.h"

#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void check_requests(void)
{
    assert(chime_parse("ding", 4) == CHIME_DING);
    assert(chime_parse("warn\n", 5) == CHIME_WARN);
    assert(chime_parse("seatbelt\n", 9) == CHIME_SEATBELT);
    assert(chime_parse("ding\0", 5) == CHIME_NONE);
    assert(chime_parse("ding\n\n", 6) == CHIME_NONE);
    assert(chime_parse("dingwarn", 8) == CHIME_NONE);
    assert(chime_parse("", 0) == CHIME_NONE);

    struct chime_message message = { CHIME_MESSAGE_TYPE, CHIME_VERSION, CHIME_WARN };
    assert(chime_decode(&message, sizeof message) == CHIME_WARN);
    assert(chime_decode(&message, sizeof message - 1) == CHIME_NONE);
    assert(chime_decode(&message, sizeof message + 1) == CHIME_NONE);
    message.type++;
    assert(chime_decode(&message, sizeof message) == CHIME_NONE);
    message.type--;
    message.version++;
    assert(chime_decode(&message, sizeof message) == CHIME_NONE);
    message.version--;
    message.id = 256;
    assert(chime_decode(&message, sizeof message) == CHIME_NONE);
    puts("PASS chime request parsing and message bounds");
}

static unsigned check_tone(enum chime_id id, unsigned offset, unsigned ms, unsigned hz)
{
    const unsigned frames = CHIME_RATE * ms / 1000;
    unsigned crossings = 0;
    int16_t previous = 0;
    double squares = 0;
    for (unsigned i = 0; i < frames; ++i) {
        const int16_t sample = chime_sample(id, offset + i);
        if (previous < 0 && sample >= 0)
            ++crossings;
        squares += (double)sample * sample;
        previous = sample;
    }
    const double cycles = hz * ms / 1000.0;
    assert(fabs(crossings - cycles) <= 1.0);
    assert(sqrt(squares / frames) > 5000);
    return offset + frames;
}

static unsigned check_silence(enum chime_id id, unsigned offset, unsigned ms)
{
    const unsigned frames = CHIME_RATE * ms / 1000;
    for (unsigned i = 0; i < frames; ++i)
        assert(chime_sample(id, offset + i) == 0);
    return offset + frames;
}

static void check_end(enum chime_id id, unsigned end)
{
    assert(chime_frames(id) == end);
    assert(chime_sample(id, end) == 0);
    assert(chime_sample(id, end + 1) == 0);
}

int main(void)
{
    check_requests();
    check_end(CHIME_DING, check_tone(CHIME_DING, 0, 200, 880));
    unsigned end = check_tone(CHIME_WARN, 0, 160, 1100);
    end = check_silence(CHIME_WARN, end, 100);
    check_end(CHIME_WARN, check_tone(CHIME_WARN, end, 200, 660));
    end = 0;
    for (unsigned i = 0; i < 4; ++i) {
        if (i)
            end = check_silence(CHIME_SEATBELT, end, 120);
        end = check_tone(CHIME_SEATBELT, end, 200, 550);
    }
    check_end(CHIME_SEATBELT, end);
    check_end(CHIME_NONE, 0);
    puts("PASS tone pitch, length, gaps and end");
    return 0;
}
