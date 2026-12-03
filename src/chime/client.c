#include "chime.h"

#include <stdio.h>
#include <string.h>
#include <sys/dispatch.h>
#include <sys/neutrino.h>

int main(int argc, char **argv)
{
    enum chime_id id = argc == 2 ? chime_parse(argv[1], strlen(argv[1])) : CHIME_NONE;
    if (!id) {
        fprintf(stderr, "usage: chime ding|warn|seatbelt\n");
        return 2;
    }

    int coid = name_open(CHIME_SERVER, 0);
    if (coid == -1) {
        perror(CHIME_SERVER);
        return 1;
    }
    const struct chime_message message = { CHIME_MESSAGE_TYPE, CHIME_VERSION, id };
    const int rc = MsgSend(coid, &message, sizeof message, NULL, 0);
    if (rc == -1)
        perror("chime request");
    name_close(coid);
    return rc == -1;
}
