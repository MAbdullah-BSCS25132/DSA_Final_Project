#include "check.h"

void test_stack();
void test_mock_engine();
void test_sha256();
void test_auth();
void test_config();
void test_rooms();
void test_docs();
void test_ratelimiter();
void test_answercache();
void test_worker();
void test_json();
void test_quiz();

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
    test_ratelimiter();
    test_answercache();
    test_worker();
    test_json();
    test_quiz();

    if (g_failures == 0) std::printf("ALL TESTS PASSED\n");
    return g_failures == 0 ? 0 : 1;
}
