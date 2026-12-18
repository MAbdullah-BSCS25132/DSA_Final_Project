#include "check.h"

int main() {
    test_binaryfile();
    test_shared_ds();

    // Add this person's own unit tests here (one test file per structure / module).
    if (g_failures == 0) std::printf("ALL TESTS PASSED\n");
    return g_failures == 0 ? 0 : 1;
}

