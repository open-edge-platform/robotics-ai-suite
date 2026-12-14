#include <pcl/filters/voxel_grid.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

namespace {
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<PointXYZ>
computeCpuFilter(const PointCloud<PointXYZ>::ConstPtr& input)
{
  pcl::VoxelGrid<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setLeafSize(1.0F, 1.0F, 1.0F);

  PointCloud<PointXYZ> output;
  filter.filter(output);
  return output;
}

PointCloud<PointXYZ>
computeOneApiFilter(const PointCloud<PointXYZ>::ConstPtr& input)
{
  pcl::oneapi::VoxelGrid<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setLeafSize(1.0F, 1.0F, 1.0F);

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
    EXPECT_NEAR(actual[index].x, expected[index].x, 1.0e-5F) << "at index " << index;
    EXPECT_NEAR(actual[index].y, expected[index].y, 1.0e-5F) << "at index " << index;
    EXPECT_NEAR(actual[index].z, expected[index].z, 1.0e-5F) << "at index " << index;
  }
}
} // namespace

TEST(PCL_OneAPI_VoxelGridEdgeCases, EmptyInput)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  expectEqualClouds(computeCpuFilter(input), computeOneApiFilter(input));
}

TEST(PCL_OneAPI_VoxelGridEdgeCases, VoxelCentroids)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.1F, 0.1F, 0.1F});
  input->push_back(PointXYZ{0.3F, 0.3F, 0.3F});
  input->push_back(PointXYZ{1.1F, 1.1F, 1.1F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;

  const auto cpu_output = computeCpuFilter(input);
  const auto oneapi_output = computeOneApiFilter(input);

  expectEqualClouds(cpu_output, oneapi_output);
  ASSERT_EQ(oneapi_output.size(), 2U);
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}