#pragma once

#include <sycl/sycl.hpp>

#if defined(_MSC_VER)
#define PCL_ONEAPI_ALIGN(n) __declspec(align(n))
#define PCL_ONEAPI_ALWAYS_INLINE __forceinline
#else
#define PCL_ONEAPI_ALIGN(n) __attribute__((aligned(n)))
#define PCL_ONEAPI_ALWAYS_INLINE __inline__ __attribute__((always_inline))
#endif