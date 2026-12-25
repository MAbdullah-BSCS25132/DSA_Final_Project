#include "check.h"
void test_stack();
void test_mock_engine();
void test_sha256();
void test_auth();
void test_config();
void test_rooms();
void test_docs();

int main() {
    test_binaryfile();
    test_shared_ds();
    test_stack();
    test_mock_engine();
    test_sha256();
    test_auth();
    test_config();
    test_rooms();
    test_docs();
    // Add more platform tests here (one test file per structure / module).
    if (g_failures == 0) std::printf("ALL TESTS PASSED\n");
    return g_failures == 0 ? 0 : 1;
}
