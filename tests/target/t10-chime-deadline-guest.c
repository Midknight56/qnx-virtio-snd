#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sched.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

static const size_t copy_bytes = 64 * 1024 * 1024;
static atomic_long copying;
static void *(*volatile copy_block)(void *, const void *, size_t) = memcpy;
extern char **environ;

static void check(int rc, const char *action)
{
    if (!rc)
        return;
    errno = rc;
    perror(action);
    exit(EXIT_FAILURE);
}

static void sleep_ms(unsigned ms)
{
    struct timespec left = { ms / 1000, (ms % 1000) * 1000000L };
    while (nanosleep(&left, &left) == -1) {
        if (errno != EINTR)
            check(errno, "request gap");
    }
}

static void *copy_loop(void *unused)
{
    (void)unused;
    unsigned char *a = malloc(copy_bytes);
    unsigned char *b = malloc(copy_bytes);
    if (!a || !b)
        check(ENOMEM, "load buffers");
    memset(a, 0x5a, copy_bytes);
    copy_block(b, a, copy_bytes);
    atomic_fetch_add(&copying, 1);
    for (;;) {
        copy_block(a, b, copy_bytes);
        copy_block(b, a, copy_bytes);
    }
    return NULL;
}

static void start_load(const char *ready)
{
    const long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (cpus < 1)
        check(EINVAL, "guest processor count");
    struct sched_param normal;
    if (sched_getparam(0, &normal) == -1)
        check(errno, "load priority");
    pthread_attr_t attr;
    check(pthread_attr_init(&attr), "load attributes");
    check(pthread_attr_setinheritsched(&attr, PTHREAD_EXPLICIT_SCHED), "load scheduling");
    check(pthread_attr_setschedpolicy(&attr, SCHED_OTHER), "load policy");
    check(pthread_attr_setschedparam(&attr, &normal), "load priority");
    for (long i = 0; i < cpus; ++i) {
        pthread_t thread;
        check(pthread_create(&thread, &attr, copy_loop, NULL), "load thread");
    }
    pthread_attr_destroy(&attr);
    while (atomic_load(&copying) < cpus)
        sleep_ms(10);
    char pending[256];
    int length = snprintf(pending, sizeof pending, "%s.tmp", ready);
    if (length < 0 || (size_t)length >= sizeof pending)
        check(ENAMETOOLONG, "load ready path");
    FILE *record = fopen(pending, "w");
    if (!record)
        check(errno, "load ready record");
    fprintf(record, "load threads=%ld bytes_per_buffer=%zu priority=%d\n",
            cpus, copy_bytes, normal.sched_priority);
    if (fclose(record) == EOF || rename(pending, ready) == -1)
        check(errno, "load ready record");
    for (;;)
        pause();
}

static int send_device(void)
{
    int fd = open("/dev/chime", O_WRONLY);
    if (fd == -1)
        return 0;
    const ssize_t size = write(fd, "warn", 4);
    close(fd);
    return size == 4;
}

static int send_message(void)
{
    char *args[] = { "chime", "warn", NULL };
    pid_t pid;
    if (posix_spawn(&pid, "/usr/bin/chime", NULL, NULL, args, environ) != 0)
        return 0;
    int status;
    pid_t waited;
    do {
        waited = waitpid(pid, &status, 0);
    } while (waited == -1 && errno == EINTR);
    return waited == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static int send_requests(long count)
{
    uint32_t seed = 137;
    int all_ok = 1;
    for (long i = 1; i <= count; ++i) {
        seed = seed * UINT32_C(1664525) + UINT32_C(1013904223);
        const unsigned gap = 100 + (seed >> 8) % 301;
        sleep_ms(gap);
        const int device = i % 2;
        const int ok = device ? send_device() : send_message();
        printf("request %ld %s %u %d\n", i, device ? "device" : "message", gap, ok);
        all_ok &= ok;
    }
    sleep_ms(1000);
    return all_ok ? EXIT_SUCCESS : EXIT_FAILURE;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (argc == 3 && strcmp(argv[1], "load") == 0)
        start_load(argv[2]);
    if (argc == 3 && strcmp(argv[1], "send") == 0) {
        char *end;
        const long count = strtol(argv[2], &end, 10);
        if (!*end && count > 0 && count <= 999999 && count % 2 == 0)
            return send_requests(count);
    }
    fputs("usage: chime-deadline send COUNT | load READY\n", stderr);
    return EXIT_FAILURE;
}
