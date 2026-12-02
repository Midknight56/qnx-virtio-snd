#include "check.h"
#include "vsnd_proto.h"
#include "vsnd_stream.h"
#include "transport.h"
#include <string.h>

int main(void)
{
    vsnd_le32 field = vsnd_put32(0x12345678);
    const unsigned char wire[] = {0x78, 0x56, 0x34, 0x12};
    CHECK(memcmp(&field, wire, sizeof wire) == 0);
    CHECK(vsnd_get32(field) == 0x12345678);
    CHECK(vsnd_get64(vsnd_put64(UINT64_C(0x8000000000000001))) == UINT64_C(0x8000000000000001));
    CHECK(sizeof(struct vsnd_pcm_info) == 32);
    CHECK(sizeof(struct vsnd_chmap_info) == 24);
    CHECK(sizeof(struct vsnd_pcm_set_params) == 24);
    CHECK(VSND_PCM_STOP == 0x105 && VSND_S_IO_ERR == 0x8003);
    CHECK(VSND_FMT_S32 == 17 && VSND_RATE_48000 == 7);
    puts("PASS foundation wire contracts");
    return 0;
}
