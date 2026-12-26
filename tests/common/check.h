#pragma once
#include <cstdio>

inline int g_failures = 0;

#define CHECK(c) do { if (!(c)) { std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); ++g_failures; } } while (0)

void test_binaryfile();
void test_shared_ds();
