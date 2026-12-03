#include <alsa/asoundlib.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    if (strcmp(argv[1], "pause") == 0) {
        struct timespec delay = { .tv_nsec = 120000000 };
        while (nanosleep(&delay, &delay) != 0)
            if (errno != EINTR)
                return 1;
        return 0;
    }
    if (strcmp(argv[1], "deny") != 0 || getuid() == 0)
        return 2;

    int fd = open("/dev/snd/pcmC0D0p", O_WRONLY);
    if (fd >= 0) {
        close(fd);
        fputs("Direct playback node opened by another user\n", stderr);
        return 1;
    }
    if (errno != EACCES && errno != EPERM) {
        fprintf(stderr, "Expected access denial at playback node, got %d\n", errno);
        return 1;
    }

    snd_pcm_t *pcm;
    int rc = snd_pcm_open(&pcm, "hw:0,0", SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
    if (rc == 0)
        snd_pcm_close(pcm);
    if (rc != -EACCES && rc != -EPERM) {
        fprintf(stderr, "Expected access denial in playback library, got %d\n", rc);
        return 1;
    }
    puts("PASS direct and library playback opens refused for another user");
    return 0;
}
