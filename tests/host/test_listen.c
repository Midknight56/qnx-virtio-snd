#include "check.h"

#include <stdlib.h>

int main(void)
{
    CHECK(system("python3 -B ../target/t7_test_wer.py") == 0);
    CHECK(system("python3 -B ../target/t7_test_record.py") == 0);
    return 0;
}
