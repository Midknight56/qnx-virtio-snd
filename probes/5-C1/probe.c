#include <errno.h>
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <gulliver.h>
#include <sys/neutrino.h>
#include <virtio_drvr.h>

static void print_features(const char *label, const struct viod *device)
{
    printf("%s=", label);
    for (unsigned i = 0; i < VIOD_MAX_FEATURE_WORDS; ++i) {
        printf("%s0x%08x", i == 0 ? "" : " ", device->feature[i]);
    }
    putchar('\n');
}

static void report_error(const char *call, int error)
{
    fprintf(stderr, "%s: %d (%s)\n", call, error, strerror(error));
}

int main(void)
{
    if (ThreadCtl(_NTO_TCTL_IO_LEVEL, (void *)_NTO_IO_LEVEL_1) == -1) {
        report_error("ThreadCtl", errno);
        return 1;
    }

    errno = 0;
    struct viod *device = viod_find_pci(VIRTIO_DT_SOUND, 0, VFF_VERSION_100);
    if (device == NULL) {
        fprintf(stderr, "viod_find_pci: NULL, errno=%d (%s)\n",
                errno, strerror(errno));
        return 1;
    }

    int status = 1;
    if (device->version != VFF_VERSION_100) {
        fprintf(stderr, "unexpected transport flag: 0x%x\n", device->version);
        goto shutdown;
    }
    puts("transport=modern");

    /* The library intersects the request with the offer. No queues start. */
    memset(device->feature, 0xff, sizeof(device->feature));
    int error = viod_features(device);
    print_features("offered", device);
    if (error != 0) {
        report_error("viod_features (read offer)", error);
        goto shutdown;
    }

    error = viod_reset(device);
    if (error != 0) {
        report_error("viod_reset", error);
        goto shutdown;
    }
    memset(device->feature, 0, sizeof(device->feature));
    device->feature[VIRTIO_F_VERSION_1 / 32] = 1u << (VIRTIO_F_VERSION_1 % 32);
    error = viod_features(device);
    if (error != 0) {
        report_error("viod_features (version bit)", error);
        goto shutdown;
    }
    if (device->feature[VIRTIO_F_VERSION_1 / 32] == 0) {
        fputs("viod_features: version bit missing\n", stderr);
        goto shutdown;
    }
    print_features("accepted", device);

    uint32_t counts[3];
    for (unsigned i = 0; i < 3; ++i) {
        error = viod_read_device_cfg(device, i * sizeof(counts[i]),
                                     &counts[i], sizeof(counts[i]));
        if (error != 0) {
            fprintf(stderr, "config field %u: ", i);
            report_error("viod_read_device_cfg", error);
            goto shutdown;
        }
        counts[i] = ENDIAN_LE32(counts[i]);
    }
    printf("jacks=%" PRIu32 " streams=%" PRIu32 " chmaps=%" PRIu32 "\n",
           counts[0], counts[1], counts[2]);
    status = 0;

shutdown:
    viod_shutdown(device);
    return status;
}
