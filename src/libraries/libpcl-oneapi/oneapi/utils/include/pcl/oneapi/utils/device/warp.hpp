#include <pcl/oneapi/utils/sycl_compat.hpp>
/*
 * Software License Agreement (BSD License)
 *
 *  Copyright (c) 2011, Willow Garage, Inc.
 *  All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted provided that the following conditions
 *  are met:
 *
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of Willow Garage, Inc. nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
 *
 *  THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
 *  "AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT
 *  LIMITED TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS
 *  FOR A PARTICULAR PURPOSE ARE DISCLAIMED. IN NO EVENT SHALL THE
 *  COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT,
 *  INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING,
 *  BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
 *  LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
 *  CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 *  LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN
 *  ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
 *  POSSIBILITY OF SUCH DAMAGE.
 *
 *  Author: Anatoly Baskeheev, Itseez Ltd, (myname.mysurname@mycompany.com)
 */

#ifndef PCL_DEVICE_UTILS_WARP_HPP_
#define PCL_DEVICE_UTILS_WARP_HPP_

namespace pcl {
namespace oneapi {
namespace device {
struct Warp {
  enum { LOG_WARP_SIZE = 3, WARP_SIZE = 1 << LOG_WARP_SIZE, STRIDE = WARP_SIZE };

  /** \brief Returns the warp lane ID of the calling thread. */
  static PCL_ONEAPI_ALWAYS_INLINE unsigned int
  laneId(sycl::nd_item<3>& item_ct1)
  {
    unsigned int ret;
    // asm("mov.u32 %0, %laneid;" : "=r"(ret) );
    ret = item_ct1.get_sub_group().get_local_linear_id();
    return ret;
  }

  static PCL_ONEAPI_ALWAYS_INLINE int
  laneMaskLe()
  {
    unsigned int ret = 0;
    // TODO:Lina: This function is not called and comment it for now.
    // asm("mov.u32 %0, %lanemask_le;" : "=r"(ret));
    return ret;
  }

  static PCL_ONEAPI_ALWAYS_INLINE int
  laneMaskLt(sycl::nd_item<3>& item_ct1)
  {
    unsigned int ret;
    // asm("mov.u32 %0, %lanemask_lt;" : "=r"(ret) );
    unsigned int lane;
    lane = item_ct1.get_sub_group().get_local_linear_id();
    ret = (1 << (lane)) - 1;
    return ret;
  }
  static PCL_ONEAPI_ALWAYS_INLINE unsigned int
  id(sycl::nd_item<3>& item_ct1)
  {
    int tid = item_ct1.get_local_id(0) * item_ct1.get_local_range().get(2) *
                  item_ct1.get_local_range().get(1) +
              item_ct1.get_local_id(1) * item_ct1.get_local_range().get(2) +
              item_ct1.get_local_id(2);
    return tid >> LOG_WARP_SIZE;
  }

  static PCL_ONEAPI_ALWAYS_INLINE int
  binaryInclScan(int ballot_mask)
  {
    return sycl::popcount(Warp::laneMaskLe() & ballot_mask);
  }

  static PCL_ONEAPI_ALWAYS_INLINE int
  binaryExclScan(int ballot_mask, sycl::nd_item<3>& item_ct1)
  {
    return sycl::popcount(Warp::laneMaskLt(item_ct1) & ballot_mask);
  }

  template <typename It, typename T>
  static PCL_ONEAPI_ALWAYS_INLINE void
  fill(It beg, It end, const T& value, sycl::nd_item<3>& item_ct1)
  {
    for (It t = beg + laneId(item_ct1); t < end; t += STRIDE)
      *t = value;
  }

  template <typename InIt, typename OutIt>
  static PCL_ONEAPI_ALWAYS_INLINE OutIt
  copy(InIt beg, InIt end, OutIt out, sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    InIt t = beg + lane;
    OutIt o = out + lane;

    for (; t < end; t += STRIDE, o += STRIDE)
      *o = *t;
    return o;
  }

  template <typename InIt, typename OutIt>
  static PCL_ONEAPI_ALWAYS_INLINE OutIt
  copy(InIt beg, InIt end, OutIt out, unsigned int lane)
  {
    // landID shoudn't come from CUDA assembly code, so the caller should specify
    // laneID.
    //  unsigned int lane = laneId();
    InIt t = beg + lane;
    OutIt o = out + lane;

    for (; t < end; t += STRIDE, o += STRIDE)
      *o = *t;
    return o;
  }

  template <typename InIt, typename OutIt, class UnOp>
  static PCL_ONEAPI_ALWAYS_INLINE OutIt
  transform(InIt beg, InIt end, OutIt out, UnOp op, sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    InIt t = beg + lane;
    OutIt o = out + lane;
    for (InIt t = beg + laneId(item_ct1); t < end; t += STRIDE, o += STRIDE)
      *o = op(*t);
    return o;
  }

  template <typename InIt1, typename InIt2, typename OutIt, class BinOp>
  static PCL_ONEAPI_ALWAYS_INLINE OutIt
  transform(InIt1 beg1,
            InIt1 end1,
            InIt2 beg2,
            OutIt out,
            BinOp op,
            sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    InIt1 t1 = beg1 + lane;
    InIt2 t2 = beg2 + lane;
    OutIt o = out + lane;

    for (; t1 < end1; t1 += STRIDE, t2 += STRIDE, o += STRIDE)
      *o = op(*t1, *t2);
    return o;
  }

  template <typename OutIt, typename T>
  static PCL_ONEAPI_ALWAYS_INLINE void
  yota(OutIt beg, OutIt end, T value, sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    value += lane;

    for (OutIt t = beg + lane; t < end; t += STRIDE, value += STRIDE)
      *t = value;
  }

  template <typename T, class BinOp>
  static PCL_ONEAPI_ALWAYS_INLINE void
  reduce(volatile T* buffer, BinOp op, sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    T val = buffer[lane];

    if (lane < 16) {
      buffer[lane] = val = op(val, buffer[lane + 16]);
      buffer[lane] = val = op(val, buffer[lane + 8]);
      buffer[lane] = val = op(val, buffer[lane + 4]);
      buffer[lane] = val = op(val, buffer[lane + 2]);
      buffer[lane] = val = op(val, buffer[lane + 1]);
    }
  }

  template <typename T, class BinOp>
  static PCL_ONEAPI_ALWAYS_INLINE T
  reduce(volatile T* buffer, T init, BinOp op, sycl::nd_item<3>& item_ct1)
  {
    unsigned int lane = laneId(item_ct1);
    T val = buffer[lane] = init;

    if (lane < 16) {
      buffer[lane] = val = op(val, buffer[lane + 16]);
      buffer[lane] = val = op(val, buffer[lane + 8]);
      buffer[lane] = val = op(val, buffer[lane + 4]);
      buffer[lane] = val = op(val, buffer[lane + 2]);
      buffer[lane] = val = op(val, buffer[lane + 1]);
    }
    return buffer[0];
  }
};
} // namespace device
} // namespace oneapi
} // namespace pcl

#endif /* PCL_DEVICE_UTILS_WARP_HPP_ */
