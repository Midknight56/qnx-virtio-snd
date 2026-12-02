#include "check.h"
#include <stdlib.h>

int main(void)
{
    CHECK(system("python3 ../target/test_wavcheck.py") == 0);
    return 0;
}
