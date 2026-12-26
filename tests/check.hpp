#pragma once
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::printf("FAILED %s:%d: %s\n", __FILE__, __LINE__, #x); std::exit(1); } } while (0)
#define CHECK_EQ(a, b) do { const auto va = (a); const auto vb = (b); if (!(va == vb)) { std::printf("FAILED %s:%d: %s == %s (%lld, %lld)\n", __FILE__, __LINE__, #a, #b, (long long)va, (long long)vb); std::exit(1); } } while (0)
