#pragma once

#include <pcl/oneapi/utils/sycl_compat.hpp>

#include <limits>

template <bool Test, class T1, class T2>
using conditional_t = typename std::conditional<Test, T1, T2>::type;

/**
 * \brief A simple "NULL" marker type
 */
struct NullType {
  using value_type = NullType;

  template <typename T>
  PCL_ONEAPI_ALWAYS_INLINE NullType&
  operator=(const T&)
  {
    return *this;
  }

  PCL_ONEAPI_ALWAYS_INLINE bool
  operator==(const NullType&)
  {
    return true;
  }

  PCL_ONEAPI_ALWAYS_INLINE bool
  operator!=(const NullType&)
  {
    return false;
  }
};

/**
 *  * \brief Allows for the treatment of an integral constant as a type at compile-time
 * (e.g., to achieve static call dispatch based on constant integral values)
 *   */
template <int A>
struct Int2Type {
  enum { VALUE = A };
};

/******************************************************************************
 * Size and alignment
 ******************************************************************************/

/// Structure alignment
template <typename T>
struct AlignBytes {
  struct Pad {
    T val;
    char byte;
  };

  enum {
    /// The true  alignment of T in bytes
    ALIGN_BYTES = sizeof(Pad) - sizeof(T)
  };

  /// The "truly aligned" type
  typedef T Type;
};

// Specializations where host C++ compilers (e.g., 32-bit Windows) may disagree
// with device C++ compilers (EDG) on types passed as template parameters through
// kernel functions

#define __CUB_ALIGN_BYTES(t, b)                                                        \
  template <>                                                                          \
  struct AlignBytes<t> {                                                               \
    enum { ALIGN_BYTES = b };                                                          \
    typedef PCL_ONEAPI_ALIGN(b) t Type;                                                \
  };

__CUB_ALIGN_BYTES(sycl::short4, 8)
__CUB_ALIGN_BYTES(sycl::ushort4, 8)
__CUB_ALIGN_BYTES(sycl::int2, 8)
__CUB_ALIGN_BYTES(sycl::uint2, 8)
__CUB_ALIGN_BYTES(long long, 8)
__CUB_ALIGN_BYTES(unsigned long long, 8)
__CUB_ALIGN_BYTES(sycl::float2, 8)
__CUB_ALIGN_BYTES(double, 8)
#ifdef _WIN32
__CUB_ALIGN_BYTES(sycl::long2, 8)
__CUB_ALIGN_BYTES(sycl::ulong2, 8)
#else
__CUB_ALIGN_BYTES(sycl::long2, 16)
__CUB_ALIGN_BYTES(sycl::ulong2, 16)
#endif
__CUB_ALIGN_BYTES(sycl::int4, 16)
__CUB_ALIGN_BYTES(sycl::uint4, 16)
__CUB_ALIGN_BYTES(sycl::float4, 16)
__CUB_ALIGN_BYTES(sycl::long4, 16)
__CUB_ALIGN_BYTES(sycl::ulong4, 16)
__CUB_ALIGN_BYTES(sycl::double2, 16)
__CUB_ALIGN_BYTES(sycl::double4, 16)

// clang-format off
template <typename T> struct AlignBytes<volatile T> : AlignBytes<T> {};
template <typename T> struct AlignBytes<const T> : AlignBytes<T> {};
template <typename T> struct AlignBytes<const volatile T> : AlignBytes<T> {};
// clang-format on

/// Unit-words of data movement
template <typename T>
struct UnitWord {
  enum { ALIGN_BYTES = AlignBytes<T>::ALIGN_BYTES };

  template <typename Unit>
  struct IsMultiple {
    enum {
      UNIT_ALIGN_BYTES = AlignBytes<Unit>::ALIGN_BYTES,
      IS_MULTIPLE = (sizeof(T) % sizeof(Unit) == 0) &&
                    (int(ALIGN_BYTES) % int(UNIT_ALIGN_BYTES) == 0)
    };
  };

  /// Biggest shuffle word that T is a whole multiple of and is not larger than
  /// the alignment of T
  using ShuffleWord = conditional_t<
      IsMultiple<int>::IS_MULTIPLE,
      unsigned int,
      conditional_t<IsMultiple<short>::IS_MULTIPLE, unsigned short, unsigned char>>;

  /// Biggest volatile word that T is a whole multiple of and is not larger than
  /// the alignment of T
  using VolatileWord = conditional_t<IsMultiple<long long>::IS_MULTIPLE,
                                     unsigned long long,
                                     ShuffleWord>;

  /// Biggest memory-access word that T is a whole multiple of and is not larger
  /// than the alignment of T
  using DeviceWord = conditional_t<IsMultiple<std::uint64_t>::IS_MULTIPLE,
                                   std::uint64_t,
                                   VolatileWord>;

  /// Biggest texture reference word that T is a whole multiple of and is not
  /// larger than the alignment of T
  using TextureWord = conditional_t<
      IsMultiple<sycl::int4>::IS_MULTIPLE,
      sycl::uint4,
      conditional_t<IsMultiple<sycl::int2>::IS_MULTIPLE, sycl::uint2, ShuffleWord>>;
};

// float2 specialization workaround (for SM10-SM13)
template <>
struct UnitWord<sycl::float2> {
  typedef int ShuffleWord;
  typedef unsigned long long VolatileWord;
  typedef unsigned long long DeviceWord;
  typedef sycl::float2 TextureWord;
};

// float4 specialization workaround (for SM10-SM13)
template <>
struct UnitWord<sycl::float4> {
  typedef int ShuffleWord;
  typedef unsigned long long VolatileWord;
  typedef std::uint64_t DeviceWord;
  typedef sycl::float4 TextureWord;
};

// char2 specialization workaround (for SM10-SM13)
template <>
struct UnitWord<sycl::char2> {
  typedef unsigned short ShuffleWord;
  typedef unsigned short VolatileWord;
  typedef unsigned short DeviceWord;
  typedef unsigned short TextureWord;
};

// clang-format off
template <typename T> struct UnitWord<volatile T> : UnitWord<T> {};
template <typename T> struct UnitWord<const T> : UnitWord<T> {};
template <typename T> struct UnitWord<const volatile T> : UnitWord<T> {};
// clang-format on

/******************************************************************************
 * Wrapper types
 ******************************************************************************/

/**
 * \brief A storage-backing wrapper that allows types with non-trivial constructors to
 * be aliased in unions
 */
template <typename T>
struct Uninitialized {
  /// Biggest memory-access word that T is a whole multiple of and is not larger than
  /// the alignment of T
  typedef typename UnitWord<T>::DeviceWord DeviceWord;

  static constexpr std::size_t DATA_SIZE = sizeof(T);
  static constexpr std::size_t WORD_SIZE = sizeof(DeviceWord);
  static constexpr std::size_t WORDS = DATA_SIZE / WORD_SIZE;

  /// Backing storage
  DeviceWord storage[WORDS];

  /// Alias
  PCL_ONEAPI_ALWAYS_INLINE T&
  Alias()
  {
    return reinterpret_cast<T&>(*this);
  }
};

enum Category { NOT_A_NUMBER, SIGNED_INTEGER, UNSIGNED_INTEGER, FLOATING_POINT };

/**
 * \brief Basic type traits
 */
template <Category _CATEGORY,
          bool _PRIMITIVE,
          bool _NULL_TYPE,
          typename _UnsignedBits,
          typename T>
struct BaseTraits {
  /// Category
  static const Category CATEGORY = _CATEGORY;
  enum {
    PRIMITIVE = _PRIMITIVE,
    NULL_TYPE = _NULL_TYPE,
  };
};

/**
 * Basic type traits (unsigned primitive specialization)
 */
template <typename _UnsignedBits, typename T>
struct BaseTraits<UNSIGNED_INTEGER, true, false, _UnsignedBits, T> {
  typedef _UnsignedBits UnsignedBits;

  static const Category CATEGORY = UNSIGNED_INTEGER;
  static const UnsignedBits LOWEST_KEY = UnsignedBits(0);
  static const UnsignedBits MAX_KEY = UnsignedBits(-1);

  enum {
    PRIMITIVE = true,
    NULL_TYPE = false,
  };

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleIn(UnsignedBits key)
  {
    return key;
  }

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleOut(UnsignedBits key)
  {
    return key;
  }

  static PCL_ONEAPI_ALWAYS_INLINE T
  Max()
  {
    UnsignedBits retval_bits = MAX_KEY;
    T retval;
    memcpy(&retval, &retval_bits, sizeof(T));
    return retval;
  }

  static PCL_ONEAPI_ALWAYS_INLINE T
  Lowest()
  {
    UnsignedBits retval_bits = LOWEST_KEY;
    T retval;
    memcpy(&retval, &retval_bits, sizeof(T));
    return retval;
  }
};

/**
 * Basic type traits (signed primitive specialization)
 */
template <typename _UnsignedBits, typename T>
struct BaseTraits<SIGNED_INTEGER, true, false, _UnsignedBits, T> {
  typedef _UnsignedBits UnsignedBits;

  static const Category CATEGORY = SIGNED_INTEGER;
  static const UnsignedBits HIGH_BIT = UnsignedBits(1)
                                       << ((sizeof(UnsignedBits) * 8) - 1);
  static const UnsignedBits LOWEST_KEY = HIGH_BIT;
  static const UnsignedBits MAX_KEY = UnsignedBits(-1) ^ HIGH_BIT;

  enum {
    PRIMITIVE = true,
    NULL_TYPE = false,
  };

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleIn(UnsignedBits key)
  {
    //  out << "high bit=" << HIGH_BIT << "\n";
    return key ^ HIGH_BIT;
  };

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleOut(UnsignedBits key)
  {
    return key ^ HIGH_BIT;
  };

  static PCL_ONEAPI_ALWAYS_INLINE T
  Max()
  {
    UnsignedBits retval = MAX_KEY;
    return reinterpret_cast<T&>(retval);
  }

  static PCL_ONEAPI_ALWAYS_INLINE T
  Lowest()
  {
    UnsignedBits retval = LOWEST_KEY;
    return reinterpret_cast<T&>(retval);
  }
};

template <typename _T>
struct FpLimits;

template <>
struct FpLimits<float> {
  static PCL_ONEAPI_ALWAYS_INLINE float
  Max()
  {
    return std::numeric_limits<float>::max();
  }

  static PCL_ONEAPI_ALWAYS_INLINE float
  Lowest()
  {
    return std::numeric_limits<float>::min();
  }
};

/*
 * Basic type traits (fp primitive specialization)
 */
template <typename _UnsignedBits, typename T>
struct BaseTraits<FLOATING_POINT, true, false, _UnsignedBits, T> {
  typedef _UnsignedBits UnsignedBits;

  static const Category CATEGORY = FLOATING_POINT;
  static const UnsignedBits HIGH_BIT = UnsignedBits(1)
                                       << ((sizeof(UnsignedBits) * 8) - 1);
  static const UnsignedBits LOWEST_KEY = UnsignedBits(-1);
  static const UnsignedBits MAX_KEY = UnsignedBits(-1) ^ HIGH_BIT;

  enum {
    PRIMITIVE = true,
    NULL_TYPE = false,
  };

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleIn(UnsignedBits key)
  {
    UnsignedBits mask = (key & HIGH_BIT) ? UnsignedBits(-1) : HIGH_BIT;
    return key ^ mask;
  };

  static PCL_ONEAPI_ALWAYS_INLINE UnsignedBits
  TwiddleOut(UnsignedBits key)
  {
    UnsignedBits mask = (key & HIGH_BIT) ? HIGH_BIT : UnsignedBits(-1);
    return key ^ mask;
  };

  static PCL_ONEAPI_ALWAYS_INLINE T
  Max()
  {
    return FpLimits<T>::Max();
  }

  static PCL_ONEAPI_ALWAYS_INLINE T
  Lowest()
  {
    return FpLimits<T>::Lowest();
  }
};

template <typename T>
struct NumericTraits : BaseTraits<NOT_A_NUMBER, false, false, T, T> {};
template <>
struct NumericTraits<float>
: BaseTraits<FLOATING_POINT, true, false, unsigned int, float> {};
template <>
struct NumericTraits<int> : BaseTraits<SIGNED_INTEGER, true, false, unsigned int, int> {
};
template <>
struct NumericTraits<unsigned int>
: BaseTraits<UNSIGNED_INTEGER, true, false, unsigned int, unsigned int> {};
/**
 *  * \brief Type traits
 *   */
template <typename T>
struct Traits : NumericTraits<typename std::remove_cv<T>::type> {};

/**
 * \brief Statically determine log2(N), rounded up.
 *
 * For example:
 *     Log2<8>::VALUE   // 3
 *     Log2<3>::VALUE   // 2
 */
template <int N, int CURRENT_VAL = N, int COUNT = 0>
struct Log2 {
  /// Static logarithm value
  enum { VALUE = Log2<N, (CURRENT_VAL >> 1), COUNT + 1>::VALUE }; // Inductive case
};

template <int N, int COUNT>
struct Log2<N, 0, COUNT> {
  enum {
    VALUE = (1 << (COUNT - 1) < N) ? // Base case
                COUNT
                                   : COUNT - 1
  };
};

/**
 * \brief Returns the row-major linear thread identifier for a multidimensional thread
 * block
 */
__inline__ __attribute__((always_inline)) int
RowMajorTid(int block_dim_x, int block_dim_y, sycl::nd_item<2> item_ct1)
{
  // get_local_linear_id will able to locate the correct id
  (void)block_dim_x;
  (void)block_dim_y;
  return item_ct1.get_local_linear_id();
}

/**
 *  * CTA barrier
 *   */
PCL_ONEAPI_ALWAYS_INLINE void
CTA_SYNC(sycl::nd_item<2>& item_ct1)
{
  sycl::group_barrier(item_ct1.get_group());
}

/**
 * CTA barrier with predicate
 */
PCL_ONEAPI_ALWAYS_INLINE int
CTA_SYNC_AND(int p, sycl::nd_item<2>& item_ct1)
{
  return (sycl::group_barrier(item_ct1.get_group()),
          sycl::all_of_group(item_ct1.get_group(), p));
}

/**
 * CTA barrier with predicate
 */
PCL_ONEAPI_ALWAYS_INLINE int
CTA_SYNC_OR(int p, sycl::nd_item<2>& item_ct1)
{
  return (sycl::group_barrier(item_ct1.get_group()),
          sycl::any_of_group(item_ct1.get_group(), p));
}

PCL_ONEAPI_ALWAYS_INLINE void
SUBGROUP_SYNC(sycl::nd_item<2> item_ct1)
{
  sycl::group_barrier(item_ct1.get_sub_group());
}

PCL_ONEAPI_ALWAYS_INLINE unsigned int
LaneId(sycl::nd_item<2>& item_ct1)
{
  return item_ct1.get_sub_group().get_local_id()[0];
}

template <typename UnsignedBits>
PCL_ONEAPI_ALWAYS_INLINE unsigned int
BFE(UnsignedBits source, unsigned int bit_start, unsigned int num_bits)
{
  const unsigned long MASK = (1ull << num_bits) - 1;
  return (source >> bit_start) & MASK;
}

/**
 * Compute a 32b mask of threads having the same least-significant
 */
template <typename T>
PCL_ONEAPI_ALWAYS_INLINE T
MatchAny(T label, int warp_size, sycl::nd_item<2>& item_ct1)
{
  T mask = 0;
  sycl::sub_group sg = item_ct1.get_sub_group();

#pragma unroll
  for (auto i = 0; i < warp_size; i++) {
    const T temp = sycl::select_from_group(sg, label, i);
    mask |= (temp == label ? 1u : 0u) << i;
  }
  return mask;
}

/**
 *  * \brief Statically determine if N is a power-of-two
 *   */
template <int N>
struct PowerOfTwo {
  enum { VALUE = ((N & (N - 1)) == 0) };
};

#define ONEAPI_MAX(a, b) (((b) > (a)) ? (b) : (a))
#define ONEAPI_MIN(a, b) (((b) < (a)) ? (b) : (a))

/*
template<typename T1, typename T2>
static inline T1 divUp(const T1 total, const T2 grain) { return (total + grain - 1) /
grain; }

template<typename T1, typename T2>
static inline T1 align(const T1 total, const T2 grain) { return divUp(total, grain) *
grain; }
*/

template <int NOMINAL_4B_BLOCK_THREADS,
          int NOMINAL_4B_ITEMS_PER_THREAD,
          int SUBGROUP,
          typename T>
struct RegBoundScaling {
  enum {
    ITEMS_PER_THREAD =
        ONEAPI_MAX(1, NOMINAL_4B_ITEMS_PER_THREAD * 4 / ONEAPI_MAX(4, sizeof(T))),
    BLOCK_THREADS =
        ONEAPI_MIN(NOMINAL_4B_BLOCK_THREADS,
                   (((1024 * 48) / (sizeof(T) * ITEMS_PER_THREAD)) + 31) / 32 * 32),
    SUBGROUP_THREADS = 1 << SUBGROUP,
    LOG_SUBGROUP = SUBGROUP,
  };
};
