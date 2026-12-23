#include "check.h"

void test_stack();

int main() {
    test_stack();

    if (g_failures == 0)
        std::printf("STACK TESTS PASSED\n");

    return g_failures == 0 ? 0 : 1;
}
