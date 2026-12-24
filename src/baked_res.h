#pragma once
#include <cstddef>
struct BakedResEntry { const char* name; const unsigned char* data; size_t size; };
const BakedResEntry* GetBakedResources(int& outCount);
