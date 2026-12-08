/*
 * Software License Agreement (BSD License)
 *
 *  Point Cloud Library (PCL) - www.pointclouds.org
 *  Copyright (c) 2011, Willow Garage, Inc.
 *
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
 */

#ifndef PCL_ONEAPI_DEVICE_MLS_HPP_
#define PCL_ONEAPI_DEVICE_MLS_HPP_

#include <pcl/oneapi/common/device/eigen.h>
#include <pcl/oneapi/surface/mls.h>

#define __device_inline__ __inline__ __attribute__((always_inline))

namespace pcl {
namespace oneapi {
namespace device {
/** \brief Data structure used to store the MLS polynomial partial derivatives */
struct PolynomialPartialDerivative {
  float z;    /**< \brief The z component of the polynomial evaluated at z(u, v). */
  float z_u;  /**< \brief The partial derivative dz/du. */
  float z_v;  /**< \brief The partial derivative dz/dv. */
  float z_uu; /**< \brief The partial derivative d^2z/du^2. */
  float z_vv; /**< \brief The partial derivative d^2z/dv^2. */
  float z_uv; /**< \brief The partial derivative d^2z/dudv. */
};

__device_inline__ void
getMLSCoordinates(const sycl::float3& pt,
                  const sycl::float3& mean,
                  const sycl::float3& u_axis,
                  const sycl::float3& v_axis,
                  const sycl::float3& plane_normal,
                  float& u,
                  float& v,
                  float& w)
{
  vec3f delta = pt - mean;
  u = delta.dot(u_axis);
  v = delta.dot(v_axis);
  w = delta.dot(plane_normal);
}

/** \brief Calculate the polynomial's first and second partial derivatives.
 * \param[in] u The u-coordinate of the point in local MLS frame.
 * \param[in] v The v-coordinate of the point in local MLS frame.
 * \return The polynomial partial derivatives at the provided uv coordinates.
 */
__device_inline__ PolynomialPartialDerivative
getPolynomialPartialDerivative(const float u,
                               const float v,
                               const int order,
                               const int map_idx,
                               const sycl::nd_item<1> it,
                               sycl::global_ptr<float>& cvec,
                               sycl::local_ptr<float>& buf)
{
  const int local_id = it.get_local_id(0);
  PolynomialPartialDerivative d = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  const int u_pow = local_id * (order + 2) * 2;
  const int v_pow = local_id * (order + 2) * 2 + order + 2;
  const int local_c_idx = v_pow + order + 2;
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  const int c_idx = map_idx * nr_coeff;

  int j = 0;
  buf[u_pow] = 1; // u_pow
  buf[v_pow] = 1; // v_pow

  for (int i = 0; i < nr_coeff; i++) {
    buf[local_c_idx + i] = cvec[c_idx + i];
  }

  for (int ui = 0; ui <= order; ++ui) {
    for (int vi = 0; vi <= order - ui; ++vi) {
      // Compute displacement along normal
      d.z += buf[u_pow + ui] * buf[v_pow + vi] * buf[local_c_idx + j];

      // Compute partial derivatives
      if (ui >= 1)
        d.z_u += buf[local_c_idx + j] * ui * buf[u_pow + ui - 1] * buf[v_pow + vi];

      if (vi >= 1)
        d.z_v += buf[local_c_idx + j] * vi * buf[u_pow + ui] * buf[v_pow + vi - 1];

      if (ui >= 1 && vi >= 1)
        d.z_uv +=
            buf[local_c_idx + j] * ui * buf[u_pow + ui - 1] * vi * buf[v_pow + vi - 1];

      if (ui >= 2)
        d.z_uu += buf[local_c_idx + j] * ui * (ui - 1) * buf[u_pow + ui - 2] *
                  buf[v_pow + vi];

      if (vi >= 2)
        d.z_vv += buf[local_c_idx + j] * vi * (vi - 1) * buf[u_pow + ui] *
                  buf[v_pow + vi - 2];

      if (ui == 0)
        buf[v_pow + vi + 1] = buf[v_pow + vi] * v;

      ++j;
    }
    buf[u_pow + ui + 1] = buf[u_pow + ui] * u;
  }
  return d;
}

/** \brief Project a point onto the MLS plane.
 * \param[in] u The u-coordinate of the point in local MLS frame.
 * \param[in] v The v-coordinate of the point in local MLS frame.
 * \return The ProjectionResults for the input data.
 */
__device_inline__ void
projectPointToMLSPlane(const sycl::float3& mean,
                       const sycl::float3& u_axis,
                       const sycl::float3& v_axis,
                       const sycl::float3& plane_normal,
                       const float u,
                       const float v,
                       MLSResult::ProjectionResults& result)
{
  result.u = u;
  result.v = v;
  result.normal = plane_normal;
  result.point = mean + u * u_axis + v * v_axis;
}

/** \brief Project a point along the MLS plane normal to the polynomial surface.
 * \param[in] u The u-coordinate of the point in local MLS frame.
 * \param[in] v The v-coordinate of the point in local MLS frame.
 * \return The ProjectionResults for the input data.
 * \note If the MLSResults does not contain polynomial data it projects the point onto
 * the mls plane.
 */
__device_inline__ void
projectPointSimpleToPolynomialSurface(const sycl::float3& mean,
                                      const sycl::float3& u_axis,
                                      const sycl::float3& v_axis,
                                      const sycl::float3& plane_normal,
                                      sycl::global_ptr<float>& cvec,
                                      sycl::local_ptr<float>& derivativeBuf,
                                      const sycl::nd_item<1> it,
                                      const int order,
                                      const int map_idx,
                                      const float u,
                                      const float v,
                                      MLSResult::ProjectionResults& result)
{
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  float w = 0.0f;

  result.u = u;
  result.v = v;
  result.normal = plane_normal;

  if ((map_idx != -1) && (sycl::isfinite(cvec[map_idx * nr_coeff]))) {
    const PolynomialPartialDerivative d =
        getPolynomialPartialDerivative(u, v, order, map_idx, it, cvec, derivativeBuf);

    w = d.z;

    vec3f normal(result.normal);
    normal -= (d.z_u * u_axis + d.z_v * v_axis);
    normal.normalize();

    result.normal = normal;
  }
  // need to move this out or only check
  result.point = mean + u * u_axis + v * v_axis + w * plane_normal;
}

/** \brief Project a point orthogonal to the polynomial surface.
 * \param[in] u The u-coordinate of the point in local MLS frame.
 * \param[in] v The v-coordinate of the point in local MLS frame.
 * \param[in] w The w-coordinate of the point in local MLS frame.
 * \return The ProjectionResults for the input data.
 * \note If the MLSResults does not contain polynomial data it projects the point onto
 * the mls plane.
 * \note If the optimization diverges it performs a simple projection on to the
 * polynomial surface.
 * \note This was implemented based on this
 * https://math.stackexchange.com/questions/1497093/shortest-distance-between-point-and-surface
 */
__device_inline__ void
projectPointOrthogonalToPolynomialSurface(const sycl::float3& mean,
                                          const sycl::float3& u_axis,
                                          const sycl::float3& v_axis,
                                          const sycl::float3& plane_normal,
                                          sycl::global_ptr<float>& cvec,
                                          sycl::local_ptr<float>& derivativeBuf,
                                          const sycl::nd_item<1> it,
                                          const int order,
                                          const float u,
                                          const float v,
                                          const float w,
                                          MLSResult::ProjectionResults& result,
                                          const int& map_idx)
{
  float gu = u;
  float gv = v;
  float gw = 0.0f;
  const int nr_coeff = (order + 1) * (order + 2) / 2;
  const int MAX_ITERATIONS = 10;

  result.normal = plane_normal;
  if ((map_idx != -1) && (sycl::isfinite(cvec[map_idx * nr_coeff]))) {
    vec3f normal = plane_normal;

    PolynomialPartialDerivative d =
        getPolynomialPartialDerivative(gu, gv, order, map_idx, it, cvec, derivativeBuf);

    gw = d.z;

    float err_total = 0.0f;
    const float dist1 = sycl::fabs(gw - w);
    float dist2;

    int iteration = 0;

    do {
      const float e1 = (gu - u) + d.z_u * gw - d.z_u * w;
      const float e2 = (gv - v) + d.z_v * gw - d.z_v * w;

      const float F1u = 1 + d.z_uu * gw + d.z_u * d.z_u - d.z_uu * w;
      const float F1v = d.z_uv * gw + d.z_u * d.z_v - d.z_uv * w;

      const float F2u = d.z_uv * gw + d.z_v * d.z_u - d.z_uv * w;
      const float F2v = 1 + d.z_vv * gw + d.z_v * d.z_v - d.z_vv * w;

      matrix2x2f J;
      J[0].x() = F1u;
      J[1].x() = F1v;
      J[0].y() = F2u;
      J[1].y() = F2v;

      const vec2f err(e1, e2);
      vec2f update = J.inverse2x2() * err;

      gu -= update.x();
      gv -= update.y();

      d = getPolynomialPartialDerivative(
          gu, gv, order, map_idx, it, cvec, derivativeBuf);
      gw = d.z;
      dist2 =
          sycl::sqrt((gu - u) * (gu - u) + (gv - v) * (gv - v) + (gw - w) * (gw - w));

      err_total = sycl::sqrt(e1 * e1 + e2 * e2);

      if ((iteration > MAX_ITERATIONS) ||
          (sycl::fabs(e1 * e1) < std::numeric_limits<float>::min()) ||
          (sycl::fabs(e2 * e2) < std::numeric_limits<float>::min()))
        break;

      iteration++;

    } while ((err_total > 1e-8f) && (dist2 < dist1));

    if (dist2 > dist1) // the optimization was diverging reset the coordinates for
                       // simple projection
    {
      gu = u;
      gv = v;
      d = getPolynomialPartialDerivative(u, v, order, map_idx, it, cvec, derivativeBuf);
      gw = d.z;
    }

    normal.data -= (d.z_u * u_axis + d.z_v * v_axis);
    normal.normalize();

    result.u = gu;
    result.v = gv;
    result.normal = normal;
  }
  result.point = mean + gu * u_axis + gv * v_axis + gw * plane_normal;
}

}; // namespace device
}; // namespace oneapi
}; // namespace pcl

#endif // PCL_ONEAPI_DEVICE_MLS_HPP_
