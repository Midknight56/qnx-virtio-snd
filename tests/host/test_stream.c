#include "check.h"

int main(void)
{
    CHECK(0 && "5-B stream pending");
    return 0;
}
