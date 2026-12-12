#define _POSIX_C_SOURCE 200809L /* setenv */
#include "check.h"
#include "transport.h"
#include <errno.h>
#include <string.h>

#define MODERN (UINT64_C(1) << 32)
#define PACKED (UINT64_C(1) << 34)

static const enum vsnd_queue queues[] = {
    VSND_CONTROLQ, VSND_EVENTQ, VSND_TXQ, VSND_RXQ
};

#ifdef __QNXNTO__

#include <pthread.h>
#include <semaphore.h>
#include <sys/mman.h>
#include <time.h>

struct irq_check {
    struct vsnd_transport *transport;
    pthread_t submitter;
    sem_t called;
    unsigned causes;
    bool separate_thread;
};

static void record_irq(void *ctx, unsigned causes)
{
    struct irq_check *irq = ctx;
    irq->causes = causes;
    irq->separate_thread = !pthread_equal(irq->submitter, pthread_self());
    vsnd_irq_ack(irq->transport, causes);
    sem_post(&irq->called);
}

static int check_control(struct vsnd_transport *t, struct irq_check *irq,
                         const struct vsnd_segment *segments, void *tag,
                         struct vsnd_hdr *reply, struct vsnd_pcm_info info[2])
{
    memset(reply, 0, sizeof *reply);
    memset(info, 0, 2 * sizeof *info);
    CHECK(vsnd_add(t, VSND_CONTROLQ, segments, 2, tag) == 0);
    CHECK(vsnd_notify(t, VSND_CONTROLQ) == 0);
    struct timespec deadline;
    CHECK(clock_gettime(CLOCK_REALTIME, &deadline) == 0);
    deadline.tv_sec += 5;
    CHECK(sem_timedwait(&irq->called, &deadline) == 0);
    CHECK(irq->causes == 1 && irq->separate_thread);
    void *cookie;
    uint32_t written;
    CHECK(vsnd_used(t, VSND_CONTROLQ, &cookie, &written) == 0);
    CHECK(cookie == tag);
    /* Some device revisions return only the status header length. */
    CHECK(written == sizeof *reply || written == sizeof *reply + 2 * sizeof *info);
    CHECK(vsnd_get32(reply->code) == VSND_S_OK);
    CHECK(info[0].direction != info[1].direction);
    CHECK(vsnd_get64(info[0].formats) && vsnd_get64(info[1].formats));
    printf("control: buffer returned with its cookie and queue callback, %u bytes used\n",
           written);
    CHECK(vsnd_used(t, VSND_CONTROLQ, &cookie, &written) == EAGAIN);
    return 0;
}

static int guest_check(struct vsnd_transport *t, struct irq_check *irq)
{
    uint64_t accepted;
    CHECK(vsnd_features(t, MODERN | PACKED, &accepted) == 0);
    CHECK(accepted == MODERN);
    uint16_t actual[4];
    CHECK(vsnd_ready(t) != 0);
    for (unsigned i = 0; i < sizeof queues / sizeof queues[0]; ++i) {
        CHECK(vsnd_make_queue(t, queues[i], 16, &actual[i]) == 0);
        CHECK(actual[i] == 16);
    }
    printf("queues: control=%u event=%u playback=%u capture=%u\n",
           actual[0], actual[1], actual[2], actual[3]);

    struct vsnd_counts config;
    CHECK(vsnd_config(t, &config) == 0);
    CHECK(config.jacks == 0 && config.streams == 2 && config.chmaps == 0);
    printf("config: jacks=0 streams=2 chmaps=0\n");
    CHECK(vsnd_ready(t) == 0);

    CHECK(sem_init(&irq->called, 0, 0) == 0);
    CHECK(vsnd_irq_attach(t, record_irq, irq) == 0);

    enum { AREA = 4096 };
    struct message {
        struct vsnd_query query;
        struct vsnd_hdr reply;
        struct vsnd_pcm_info info[2];
    };
    struct message *msg = mmap(NULL, AREA, PROT_READ | PROT_WRITE,
                               MAP_ANON | MAP_PHYS | MAP_PRIVATE, -1, 0);
    CHECK(msg != MAP_FAILED);
    CHECK(mlock(msg, AREA) == 0);
    off64_t physical;
    size_t contiguous;
    CHECK(mem_offset64(msg, NOFD, sizeof *msg, &physical, &contiguous) == 0);
    CHECK(contiguous >= sizeof *msg);
    struct vsnd_segment segments[] = {
        { (uint64_t)physical, sizeof msg->query, false },
        { (uint64_t)physical + offsetof(struct message, reply),
          sizeof msg->reply + sizeof msg->info, true }
    };
    msg->query = (struct vsnd_query){
        { vsnd_put32(VSND_PCM_INFO) }, vsnd_put32(0), vsnd_put32(2),
        vsnd_put32(sizeof msg->info[0])
    };
    for (unsigned i = 0; i < 2; ++i)
        CHECK(check_control(t, irq, segments, msg, &msg->reply, msg->info) == 0);

    /* Leave an event buffer with the device when resetting. */
    CHECK(vsnd_add(t, VSND_EVENTQ, &segments[1], 1, msg) == 0);
    CHECK(vsnd_notify(t, VSND_EVENTQ) == 0);
    CHECK(!vsnd_needs_reset(t));
    CHECK(vsnd_reset(t) == 0);
    CHECK(vsnd_features(t, MODERN, &accepted) == 0 && accepted == MODERN);
    for (unsigned i = 0; i < sizeof queues / sizeof queues[0]; ++i)
        CHECK(vsnd_make_queue(t, queues[i], 16, &actual[i]) == 0);
    CHECK(vsnd_ready(t) == 0);
    void *cookie;
    uint32_t written;
    CHECK(vsnd_used(t, VSND_EVENTQ, &cookie, &written) == EAGAIN);
    CHECK(vsnd_irq_attach(t, record_irq, irq) == 0);
    CHECK(check_control(t, irq, segments, msg, &msg->reply, msg->info) == 0);
    vsnd_irq_detach(t);
    CHECK(munmap(msg, AREA) == 0);
    CHECK(sem_destroy(&irq->called) == 0);
    puts("reset: callback detached, pending buffer released, four queues rebuilt");
    return 0;
}

#else

#include <assert.h>
#include <stdint.h>
#include <stdlib.h>

enum {
    _NTO_TCTL_IO_LEVEL = 1, _NTO_IO_LEVEL_1 = 1,
    VIRTIO_DT_SOUND = 25, VFF_VERSION_100 = 2, VIRTIO_F_VERSION_1 = 32,
    VIRTIO_PCI_ISR_STATUS_QUEUE = 1, VIRTIO_PCI_ISR_STATUS_CONFIG = 2,
    VQ_INVALID_ID = 65535
};

struct viod_intr_info { struct viod_intr_info *next; unsigned vector; };
struct viod {
    struct viod_intr_info *intrs;
    unsigned version, num_queues, feature[4];
};
struct device_read_section { unsigned offset, elsize; };
typedef struct {
    unsigned num, index, readable, writable, head, filled, free_count, used;
    struct vsnd_segment descriptors[8];
    uint32_t written;
    bool staged, published;
} vq_t;

static struct viod device;
static vq_t rings[4];
static unsigned created, notify_mask, resets, shutdowns, starts;
static bool started;

int ThreadCtl(int cmd, void *level)
{
    assert(cmd == _NTO_TCTL_IO_LEVEL && (uintptr_t)level == _NTO_IO_LEVEL_1);
    return 0;
}

static bool pci_absent;
static unsigned mmio_calls, mmio_slot_found = ~0u;
static uint64_t mmio_location;
static unsigned mmio_irq;

struct viod *viod_find_pci(unsigned type, unsigned instance, unsigned flags)
{
    assert(type == VIRTIO_DT_SOUND && instance == 0 && flags == VFF_VERSION_100);
    if (pci_absent)
        return NULL;
    device = (struct viod){ .version = flags, .num_queues = 4 };
    return &device;
}

/* Slots are 0x200 apart from 0x0a000000; only slot mmio_slot_found holds a sound device. */
struct viod *viod_find_mmio(unsigned type, uint64_t location, unsigned flags, size_t cfg_size,
                            unsigned intr)
{
    assert(type == VIRTIO_DT_SOUND && flags == VFF_VERSION_100 && cfg_size == 12);
    ++mmio_calls;
    if ((location - 0x0a000000u) / 0x200 != mmio_slot_found)
        return NULL;
    mmio_location = location;
    mmio_irq = intr;
    device = (struct viod){ .version = flags, .num_queues = 4 };
    return &device;
}

int viod_features(struct viod *dev)
{
    assert(dev == &device && dev->feature[0] == 0 && dev->feature[1] == 1);
    return 0;
}

int viod_read_atomic_device_cfg(struct viod *dev, unsigned n,
                                const struct device_read_section *fields, void *data)
{
    assert(dev == &device && n == 3);
    for (unsigned i = 0; i < n; ++i)
        assert(fields[i].offset == 4 * i && fields[i].elsize == 4);
    *(struct vsnd_config *)data = (struct vsnd_config){
        vsnd_put32(0), vsnd_put32(2), vsnd_put32(0)
    };
    return 0;
}

int viod_reset(const struct viod *dev)
{
    assert(dev == &device);
    ++resets;
    started = false;
    return 0;
}

void viod_shutdown(struct viod *dev)
{
    assert(dev == &device);
    created = 0;
    memset(rings, 0, sizeof rings);
    started = false;
    ++shutdowns;
}

uint16_t viod_queue_max_size(const struct viod *dev, unsigned index)
{
    assert(dev == &device && index < 4);
    return 8;
}

vq_t *viod_vq_create(struct viod *dev, unsigned index, uint16_t entries)
{
    assert(dev == &device && index < 4 && entries == 8 && !started);
    assert(!(created & (1u << index)));
    created |= 1u << index;
    rings[index] = (vq_t){ .num = entries, .index = index, .free_count = entries,
                           .head = 2, .used = VQ_INVALID_ID };
    return &rings[index];
}

int viod_start(const struct viod *dev)
{
    assert(dev == &device && created == 15 && !started);
    started = true;
    ++starts;
    return 0;
}

bool vq_empty(vq_t *vq) { return vq->used == VQ_INVALID_ID; }
bool viod_needs_reset(const struct viod *dev) { return dev != &device; }

unsigned vq_alloc_chain(vq_t *vq, unsigned *desc, unsigned readable, unsigned writable)
{
    if (readable + writable > vq->free_count)
        return VQ_INVALID_ID;
    assert(!vq->staged && !vq->published);
    vq->readable = readable;
    vq->writable = writable;
    vq->filled = 0;
    vq->free_count -= readable + writable;
    *desc = vq->head;
    return vq->head;
}

unsigned vq_desc_set(const vq_t *vq, unsigned desc, uint64_t physical, uint32_t bytes)
{
    vq_t *ring = &rings[vq->index];
    unsigned i = ring->filled++;
    assert(desc == ring->head + i && i < ring->readable + ring->writable);
    ring->descriptors[i] = (struct vsnd_segment){ physical, bytes, i >= ring->readable };
    return i + 1 == ring->readable + ring->writable ? VQ_INVALID_ID : desc + 1;
}

void vq_put_to_device(vq_t *vq, unsigned head, bool notify)
{
    assert(head == vq->head && !notify);
    assert(vq->filled == vq->readable + vq->writable);
    vq->staged = true;
}

void vq_notify(vq_t *vq)
{
    assert(started && vq->staged);
    vq->staged = false;
    vq->published = true;
    notify_mask |= 1u << vq->index;
}

unsigned vq_get_from_device(vq_t *vq, uint32_t *written)
{
    if (vq->used != VQ_INVALID_ID)
        *written = vq->written;
    unsigned used = vq->used;
    vq->used = VQ_INVALID_ID;
    return used;
}

void vq_release_chain(vq_t *vq, unsigned head)
{
    assert(head == vq->head && vq->published);
    vq->published = false;
    vq->free_count += vq->readable + vq->writable;
}

enum { TEST_IRQ_ID = 7 };
static unsigned interrupt_status, interrupt_while_masked, interrupt_unmasks;

int InterruptUnmask(int reserved, int id)
{
    assert(reserved == 0 && id == TEST_IRQ_ID);
    ++interrupt_unmasks;
    interrupt_status |= interrupt_while_masked;
    interrupt_while_masked = 0;
    return 0;
}

void vsnd_irq_detach(struct vsnd_transport *t) { assert(t); }

unsigned viod_isr_status(const struct viod *dev, const struct viod_intr_info *intr)
{
    assert(dev == &device && intr == device.intrs);
    unsigned status = interrupt_status;
    interrupt_status = 0;
    return status;
}

#define VSND_TRANSPORT_HOST_TEST
#include "../../src/qnx/transport_hyp.c"

struct cause_check { unsigned calls, causes; };

static void record_causes(void *ctx, unsigned causes)
{
    struct cause_check *check = ctx;
    ++check->calls;
    check->causes = causes;
}

static int host_interrupt_check(struct vsnd_transport *t)
{
    struct cause_check check = {0};
    t->irq_fn = record_causes;
    t->irq_ctx = &check;
    const unsigned flags[] = { 0x01, 0x02, 0x03 };
    for (unsigned i = 0; i < sizeof flags / sizeof flags[0]; ++i) {
        interrupt_status = flags[i] | 0x80;
        deliver_interrupt(t, TEST_IRQ_ID);
        CHECK(check.calls == i + 1 && check.causes == flags[i]);
    }
    deliver_interrupt(t, TEST_IRQ_ID);
    CHECK(check.calls == 3);

    /* An edge can arrive after the status read while the vector is masked. */
    interrupt_status = VIRTIO_PCI_ISR_STATUS_CONFIG;
    interrupt_while_masked = VIRTIO_PCI_ISR_STATUS_QUEUE;
    deliver_interrupt(t, TEST_IRQ_ID);
    CHECK(check.calls == 4 && check.causes == 3);
    CHECK(interrupt_unmasks == 5 && interrupt_status == 0);

    t->irq_fn = NULL;
    t->irq_ctx = NULL;
    puts("interrupt causes: queue, config, both, and an edge during rearm");
    return 0;
}

static int host_check(struct vsnd_transport *t)
{
    uint16_t actual;
    uint64_t accepted;
    CHECK(vsnd_features(t, MODERN | PACKED, &accepted) == 0 && accepted == MODERN);
    CHECK(vsnd_make_queue(t, (enum vsnd_queue)4, 16, &actual) == EINVAL);
    const unsigned order[] = { 3, 0, 2, 1 };
    for (unsigned i = 0; i < 4; ++i) {
        CHECK(vsnd_ready(t) != 0 && !started);
        CHECK(vsnd_make_queue(t, queues[order[i]], 16, &actual) == 0 && actual == 8);
        CHECK(created & (1u << order[i]));
    }
    CHECK(vsnd_ready(t) == 0 && starts == 1);

    int tag0, tag3;
    const struct vsnd_segment segments[] = { { 0x1000, 8, false },
        { 0x2000, 32, true }, { 0x4000, 4, true } };
    const struct vsnd_segment bad[] = { segments[1], segments[0] };
    CHECK(vsnd_add(t, VSND_CONTROLQ, bad, 2, &tag0) == EINVAL);
    CHECK(!rings[0].published && rings[0].free_count == 8);
    CHECK(vsnd_add(t, VSND_RXQ, segments, 3, &tag3) == 0);
    CHECK(rings[3].readable == 1 && rings[3].writable == 2);
    for (unsigned i = 0; i < 3; ++i) {
        CHECK(rings[3].descriptors[i].physical == segments[i].physical);
        CHECK(rings[3].descriptors[i].bytes == segments[i].bytes);
        CHECK(rings[3].descriptors[i].device_writes == segments[i].device_writes);
    }
    CHECK(vsnd_add(t, VSND_CONTROLQ, segments, 2, &tag0) == 0);
    CHECK(rings[0].staged && rings[3].staged && !notify_mask);
    CHECK(vsnd_notify(t, VSND_RXQ) == 0 && notify_mask == 8);
    CHECK(vsnd_notify(t, VSND_CONTROLQ) == 0 && notify_mask == 9);
    rings[3].free_count = 0;
    CHECK(vsnd_add(t, VSND_RXQ, segments, 3, &tag0) == EAGAIN);
    rings[3].free_count = 5;
    void *cookie;
    uint32_t written;
    rings[3].used = rings[3].head;
    rings[3].written = 36;
    CHECK(vsnd_used(t, VSND_CONTROLQ, &cookie, &written) == EAGAIN);
    CHECK(vsnd_used(t, VSND_RXQ, &cookie, &written) == 0);
    CHECK(cookie == &tag3 && written == 36 && rings[3].free_count == 8);
    CHECK(vsnd_used(t, VSND_RXQ, &cookie, &written) == EAGAIN);
    rings[0].used = 8;
    CHECK(vsnd_used(t, VSND_CONTROLQ, &cookie, &written) == EPROTO);
    CHECK(vsnd_needs_reset(t));
    CHECK(vsnd_reset(t) == 0 && resets == 1 && shutdowns == 1 && created == 0);
    CHECK(vsnd_features(t, MODERN, &accepted) == 0);
    for (unsigned i = 0; i < 4; ++i)
        CHECK(vsnd_make_queue(t, queues[i], 16, &actual) == 0);
    CHECK(vsnd_ready(t) == 0 && starts == 2);
    CHECK(vsnd_used(t, VSND_CONTROLQ, &cookie, &written) == EAGAIN);
    puts("transport host: four queue indices, descriptor order, cookie and reset");
    CHECK(host_interrupt_check(t) == 0);
    return 0;
}

/* Without PCI, VSND_MMIO="base:irq[:count]" names the virtio-mmio slots to search. */
static int host_mmio_check(void)
{
    struct vsnd_transport *t;
    pci_absent = true;
    mmio_slot_found = 5;
    mmio_calls = 0;
    mmio_location = 0;
    mmio_irq = 0;

    CHECK(unsetenv("VSND_MMIO") == 0);
    CHECK(vsnd_find(0, &t) == ENODEV && mmio_calls == 0);

    const char *malformed[] = { "", "0x0a000000", "0x0a000000:", "0x0a000000:48:0",
                                "0x0a000000:48:65", "0x0a000000:48:4x", "zz:48", "0x0a000000::4",
                                "0x0a000000:-48", " 0x0a000000:48", "0x0a000000:48:",
                                "0x0a000000:4294967295:2", "99999999999999999999:48",
                                "0x0a000000:18446744073709551615:2", "0x0a000000:4294967296",
                                "0xffffffffffffffff:48:2", "0x:48", "0x0a000000:08x",
                                "0x0a000000:48:0x" };
    for (unsigned i = 0; i < sizeof malformed / sizeof malformed[0]; ++i) {
        CHECK(setenv("VSND_MMIO", malformed[i], 1) == 0);
        CHECK(vsnd_find(0, &t) == ENODEV);
    }
    CHECK(mmio_calls == 0);

    CHECK(setenv("VSND_MMIO", "0x0a000000:48:4", 1) == 0);
    CHECK(vsnd_find(0, &t) == ENODEV && mmio_calls == 4);

    mmio_calls = 0;
    CHECK(setenv("VSND_MMIO", "0x0a000000:48:32", 1) == 0);
    CHECK(vsnd_find(0, &t) == 0 && mmio_calls == 6);
    CHECK(mmio_location == 0x0a000a00u && mmio_irq == 53);
    vsnd_close(t);

    CHECK(setenv("VSND_MMIO", "0x0a000a00:53", 1) == 0);
    CHECK(vsnd_find(0, &t) == 0 && mmio_location == 0x0a000a00u && mmio_irq == 53);
    vsnd_close(t);

    /* A leading 0 is decimal: "053" is interrupt 53, not octal 43. */
    CHECK(setenv("VSND_MMIO", "0X0A000A00:053", 1) == 0);
    CHECK(vsnd_find(0, &t) == 0 && mmio_location == 0x0a000a00u && mmio_irq == 53);
    vsnd_close(t);

    /* The last slot's interrupt may be exactly UINT_MAX. */
    mmio_calls = 0;
    mmio_slot_found = 1;
    CHECK(setenv("VSND_MMIO", "0x0a000000:4294967294:2", 1) == 0);
    CHECK(vsnd_find(0, &t) == 0 && mmio_calls == 2);
    CHECK(mmio_location == 0x0a000200u && mmio_irq == 4294967295u);
    vsnd_close(t);

    CHECK(unsetenv("VSND_MMIO") == 0);
    pci_absent = false;
    puts("transport mmio: no PCI device, slots searched as VSND_MMIO names them, bad values ignored");
    return 0;
}

#endif

int main(void)
{
    struct vsnd_transport *t;
    CHECK(vsnd_find(0, &t) == 0);
#ifdef __QNXNTO__
    struct irq_check irq = { .transport = t, .submitter = pthread_self() };
    int error = guest_check(t, &irq);
#else
    int error = host_check(t);
#endif
    vsnd_close(t);
    if (error == 0)
        puts("transport close: done");
#ifndef __QNXNTO__
    if (error == 0)
        error = host_mmio_check();
#endif
    return error;
}
