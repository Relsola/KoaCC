#pragma once

#include <stdint.h> // int8_t 至 int64_t、uint8_t 至 uint64_t、INT32_MAX

#define internal        static
#define local_persist   static
#define global_variable static

using i8 = int8_t;
using i16 = int16_t;
using i32 = int32_t;
using i64 = int64_t;

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using u64 = uint64_t;

using f32 = float;
using f64 = double;
