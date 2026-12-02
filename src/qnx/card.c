#include "transport.h"
#include <inttypes.h>
#include <snd/audio_driver.h>

/* io-snd passes the hardware context back to destroy. */
struct hw_context { struct vsnd_transport *transport; };

void dll_version(int *major, int *minor, const char **date)
{
    *major = ADO_MAJOR_VERSION;
    *minor = 1;
    *date = __DATE__;
}

int32_t card_dll_destroy(HW_CONTEXT_T *hw)
{
    if (hw) {
        vsnd_close(hw->transport);
        free(hw);
    }
    return 0;
}

int32_t card_dll_init(HW_CONTEXT_T **hwc, ado_card_t *card)
{
    *hwc = NULL;
    struct hw_context *hw = calloc(1, sizeof *hw);
    if (!hw)
        return -1;
    struct vsnd_counts counts;
    const uint64_t modern = UINT64_C(1) << 32;
    uint64_t accepted = 0;
    const char *stage = "find";
    int error = vsnd_find(0, &hw->transport);
    if (!error) {
        stage = "features";
        error = vsnd_features(hw->transport, modern, &accepted);
        if (!error && !(accepted & modern))
            error = ENOTSUP;
    }
    if (!error) {
        stage = "config";
        error = vsnd_config(hw->transport, &counts);
    }
    if (error) {
        ado_error_fmt("vsnd: %s error %d", stage, error);
        card_dll_destroy(hw);
        return -1;
    }

    ado_card_set_shortname(card, "Virtio Sound");
    ado_card_set_longname(card, "Virtio Sound PCI", 0);
    *hwc = hw;
    slogf(_SLOG_SETCODE(_SLOGC_AUDIO, 0), _SLOG_INFO,
          "vsnd: jacks=%" PRIu32 " streams=%" PRIu32 " chmaps=%" PRIu32,
          counts.jacks, counts.streams, counts.chmaps);
    return 0;
}
