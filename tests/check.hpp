#pragma once
#include <cstdlib>
#include <iostream>
// Optional reproducer context (used by seeded property tests).
inline thread_local const char* check_context = nullptr;
#define CHECK(expr) do { if(!(expr)) {std::cerr << __FILE__ << ':' << __LINE__ << ": CHECK failed: " #expr << '\n'; if (check_context) std::cerr << check_context << '\n'; std::abort();} } while(false)
