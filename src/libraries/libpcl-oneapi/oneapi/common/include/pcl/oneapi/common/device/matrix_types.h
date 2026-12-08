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
 */

#ifndef PCL_ONEAPI_DEVICE_MATRIX_TYPES_H_
#define PCL_ONEAPI_DEVICE_MATRIX_TYPES_H_

#include <pcl/oneapi/common/device/vector_types.h>

#ifndef __device_inline__
#define __device_inline__ __inline__ __attribute__((always_inline))
#endif

namespace pcl {
namespace oneapi {
namespace device {
template <typename T, int rows, typename RT = float>
struct GenericMatrix {
  T data[rows];

  __device_inline__ void
  setZero()
  {
    for (int i = 0; i < rows; i++) {
      data[i] = (T)(0.0);
    }
  }

  __device_inline__ T
  getFactor2x2(T& rowA, T& rowB)
  {
    T factor;
    factor.x() = rowA.y() * rowB.z() - rowA.z() * rowB.y();
    factor.y() = rowA.x() * rowB.z() - rowA.z() * rowB.x();
    factor.z() = rowA.x() * rowB.y() - rowA.y() * rowB.x();

    return factor;
  }

  __device_inline__ GenericMatrix<T, rows, RT>
  inverse2x2()
  {
    GenericMatrix<T, rows, RT> m;

    RT det = data[0].x() * data[1].y() - data[0].y() * data[1].x();
    if (det != 0.0f) {
      m.data[0] = {data[1].y(), data[1].x() * -1};
      m.data[1] = {data[0].y() * -1, data[0].x()};
      m.data[0] /= det;
      m.data[1] /= det;
    }
    return m;
  }

  __device_inline__ GenericMatrix<T, rows, RT>
  inverse3x3()
  {
    GenericMatrix<T, rows, RT> m;
    // Find cofactor
    T factor0 = getFactor2x2(data[1], data[2]);
    T factor1 = getFactor2x2(data[0], data[2]);
    T factor2 = getFactor2x2(data[0], data[1]);

    factor0 *= {1, -1, 1};
    factor1 *= {-1, 1, -1};
    factor2 *= {1, -1, 1};

    // Get Determinate
    T detA = data[0] * factor0;
    RT det = detA.x() + detA.y() + detA.z();

    // Transpose
    if (det != 0.0f) {
      T factorT0 = {factor0.x(), factor1.x(), factor2.x()};
      T factorT1 = {factor0.y(), factor1.y(), factor2.y()};
      T factorT2 = {factor0.z(), factor1.z(), factor2.z()};

      m.data[0] = factorT0 / det;
      m.data[1] = factorT1 / det;
      m.data[2] = factorT2 / det;
    }

    return m;
  }

  // TO be implement
  __device_inline__ void
  inverse4x4(GenericMatrix<T, rows, RT>& rhs)
  {
    (void)rhs;
  }

  __device_inline__ RT
  trace3x3()
  {
    return data[0].x() + data[1].y() + data[2].z();
  }

  __device_inline__ GenericVector<T, RT>
  operator*(const GenericVector<sycl::float3, RT>& rhs)
  {
    T s0 = data[0] * rhs.data.x();
    T s1 = data[1] * rhs.data.y();
    T s2 = data[2] * rhs.data.z();

    GenericVector<T, RT> nvec(
        s0.x() + s0.y() + s0.z(), s1.x() + s1.y() + s1.z(), s2.x() + s2.y() + s2.z());

    return nvec;
  }

  __device_inline__ GenericVector<T, RT>
  operator*(const GenericVector<sycl::float2, RT>& rhs)
  {
    GenericVector<T, RT> nvec(data[0].x() * rhs.data.x() + data[0].y() * rhs.data.y(),
                              data[1].x() * rhs.data.x() + data[1].y() * rhs.data.y());

    return nvec;
  }

  __device_inline__ T&
  operator[](int i)
  {
    return data[i];
  }
  __device_inline__ const T&
  operator[](int i) const
  {
    return data[i];
  }
};
}; // namespace device
}; // namespace oneapi
}; // namespace pcl

using matrix2x2f = pcl::oneapi::device::GenericMatrix<sycl::float2, 2>;
using matrix3x3f = pcl::oneapi::device::GenericMatrix<sycl::float3, 3>;
using matrix4x4f = pcl::oneapi::device::GenericMatrix<sycl::float4, 4>;

#endif
