#include "transport.h"
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <sys/neutrino.h>
#include <virtio_drvr.h>

struct vsnd_transport { struct viod *device; };

int vsnd_find(unsigned instance, struct vsnd_transport **out)
{
    *out = NULL;
    if (ThreadCtl(_NTO_TCTL_IO_LEVEL, (void *)_NTO_IO_LEVEL_1) == -1)
        return errno;
    struct vsnd_transport *t = calloc(1, sizeof *t);
    if (!t)
        return ENOMEM;
    errno = 0;
    t->device = viod_find_pci(VIRTIO_DT_SOUND, instance, VFF_VERSION_100);
    if (!t->device) {
        int error = errno ? errno : ENODEV;
        free(t);
        return error;
    }
    *out = t;
    return 0;
}

static int result(int value)
{
    return value < 0 ? (errno ? errno : EIO) : value;
}

int vsnd_features(struct vsnd_transport *t, uint64_t wanted, uint64_t *accepted)
{
    memset(t->device->feature, 0, sizeof t->device->feature);
    t->device->feature[0] = (uint32_t)wanted;
    t->device->feature[1] = (uint32_t)(wanted >> 32);
    int error = result(viod_features(t->device));
    if (error)
        return error;
    *accepted = ((uint64_t)t->device->feature[1] << 32) | t->device->feature[0];
    return 0;
}

int vsnd_config(struct vsnd_transport *t, struct vsnd_counts *out)
{
    const struct device_read_section fields[] = {
        {offsetof(struct vsnd_config, jacks), 4},
        {offsetof(struct vsnd_config, streams), 4},
        {offsetof(struct vsnd_config, chmaps), 4}
    };
    struct vsnd_config config;
    int error = result(viod_read_atomic_device_cfg(t->device, 3, fields, &config));
    if (error)
        return error;
    out->jacks = vsnd_get32(config.jacks);
    out->streams = vsnd_get32(config.streams);
    out->chmaps = vsnd_get32(config.chmaps);
    return 0;
}

int vsnd_reset(struct vsnd_transport *t)
{
    return result(viod_reset(t->device));
}

void vsnd_close(struct vsnd_transport *t)
{
    if (t) {
        viod_shutdown(t->device);
        free(t);
    }
}
