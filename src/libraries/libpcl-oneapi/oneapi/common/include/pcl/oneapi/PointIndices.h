#pragma once

#include <ostream>

// Include the correct Header path here
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/types.h>
#include <pcl/PCLHeader.h>
#include <pcl/PointIndices.h>

namespace pcl {
namespace oneapi {
struct PointIndicesDev {
  using Ptr = shared_ptr<::pcl::oneapi::PointIndicesDev>;
  using ConstPtr = shared_ptr<const ::pcl::oneapi::PointIndicesDev>;

  PointIndicesDev() {}

  ::pcl::PCLHeader header;

  ::pcl::PointIndices::Ptr
  getPointIndices()
  {
    ::pcl::PointIndices pti;

    pti.header = header;
    pti.indices.resize(indices.size());
    indices.download(pti.indices);

    return std::make_shared<::pcl::PointIndices>(pti);
  }

  using IndicesDev = pcl::oneapi::DeviceArray<index_t>;
  IndicesDev indices;
}; // struct PointIndices

using PointIndicesDevPtr = PointIndicesDev::Ptr;
using PointIndicesDevConstPtr = PointIndicesDev::ConstPtr;

inline std::ostream&
operator<<(std::ostream& s, const PointIndicesDev& v)
{
  s << "header: " << std::endl;
  s << "  " << v.header;
  s << "indices[]" << std::endl;
  for (std::size_t i = 0; i < v.indices.size(); ++i) {
    s << "  indices[" << i << "]: ";
    s << "  " << v.indices[i] << std::endl;
  }
  return (s);
}
} // namespace oneapi
} // namespace pcl
