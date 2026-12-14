#include <pcl/filters/extract_indices.h>
#include <pcl/oneapi/filters/extract_indices.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

namespace {
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<PointXYZ>::Ptr
makeCloud()
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  for (int index = 0; index < 5; ++index)
    input->push_back(PointXYZ{static_cast<float>(index), 0.0F, 0.0F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;
  return input;
}

PointCloud<PointXYZ>
computeCpuFilter(const PointCloud<PointXYZ>::ConstPtr& input,
                 const pcl::IndicesPtr& indices,
                 bool negative)
{
  pcl::ExtractIndices<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setIndices(indices);
  filter.setNegative(negative);

  PointCloud<PointXYZ> output;
  filter.filter(output);
  return output;
}

PointCloud<PointXYZ>
computeOneApiFilter(const PointCloud<PointXYZ>::ConstPtr& input,
                    const pcl::IndicesPtr& indices,
                    bool negative)
{
  pcl::oneapi::ExtractIndices<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setIndices(indices);
  filter.setNegative(negative);

  PointCloud<PointXYZ> output;
  filter.filter(output);
  return output;
}

void
expectEqualClouds(const PointCloud<PointXYZ>& expected,
                  const PointCloud<PointXYZ>& actual)
{
  ASSERT_EQ(actual.size(), expected.size());
  for (std::size_t index = 0; index < expected.size(); ++index) {
    EXPECT_FLOAT_EQ(actual[index].x, expected[index].x) << "at index " << index;
    EXPECT_FLOAT_EQ(actual[index].y, expected[index].y) << "at index " << index;
    EXPECT_FLOAT_EQ(actual[index].z, expected[index].z) << "at index " << index;
  }
}
} // namespace

TEST(PCL_OneAPI_ExtractIndicesEdgeCases, SelectedAndNegativeCloudOutput)
{
  const auto input = makeCloud();
  const auto indices = pcl::IndicesPtr(new pcl::Indices{3, 1});

  expectEqualClouds(computeCpuFilter(input, indices, false),
                    computeOneApiFilter(input, indices, false));
  expectEqualClouds(computeCpuFilter(input, indices, true),
                    computeOneApiFilter(input, indices, true));
}

TEST(PCL_OneAPI_ExtractIndicesEdgeCases, EmptySelection)
{
  const auto input = makeCloud();
  const auto indices = pcl::IndicesPtr(new pcl::Indices);

  expectEqualClouds(computeCpuFilter(input, indices, false),
                    computeOneApiFilter(input, indices, false));
  expectEqualClouds(computeCpuFilter(input, indices, true),
                    computeOneApiFilter(input, indices, true));
}

TEST(PCL_OneAPI_ExtractIndicesEdgeCases, DeviceIndicesOutput)
{
  const auto input = makeCloud();
  const auto indices = pcl::IndicesPtr(new pcl::Indices{3, 1});

  pcl::oneapi::ExtractIndices<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setIndices(indices);

  pcl::oneapi::IndicesDev device_indices;
  filter.filter(device_indices);

  pcl::Indices actual(device_indices.size());
  device_indices.download(actual.data());
  EXPECT_EQ(actual, *indices);
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}