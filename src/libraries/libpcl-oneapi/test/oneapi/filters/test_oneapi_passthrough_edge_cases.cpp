#include <pcl/filters/passthrough.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace {
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<PointXYZ>
computeCpuFilter(const PointCloud<PointXYZ>::ConstPtr& input, bool negative)
{
  pcl::PassThrough<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setFilterFieldName("z");
  filter.setFilterLimits(0.0F, 1.0F);
  filter.setNegative(negative);

  PointCloud<PointXYZ> output;
  filter.filter(output);
  return output;
}

PointCloud<PointXYZ>
computeOneApiFilter(const PointCloud<PointXYZ>::ConstPtr& input, bool negative)
{
  pcl::oneapi::PassThrough<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setFilterFieldName("z");
  filter.setFilterLimits(0.0F, 1.0F);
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

PointCloud<PointXYZ>::Ptr
makeCloud()
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.0F, 0.0F, -1.0F});
  input->push_back(PointXYZ{1.0F, 0.0F, 0.0F});
  input->push_back(PointXYZ{2.0F, 0.0F, 0.5F});
  input->push_back(PointXYZ{3.0F, 0.0F, 1.0F});
  input->push_back(PointXYZ{4.0F, 0.0F, 2.0F});
  input->push_back(PointXYZ{std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.5F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;
  input->is_dense = false;
  return input;
}
} // namespace

TEST(PCL_OneAPI_PassThroughEdgeCases, EmptyInput)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  expectEqualClouds(computeCpuFilter(input, false), computeOneApiFilter(input, false));
}

TEST(PCL_OneAPI_PassThroughEdgeCases, InclusiveLimitsDiscardNonFinitePoints)
{
  const auto input = makeCloud();
  const auto cpu_output = computeCpuFilter(input, false);
  const auto oneapi_output = computeOneApiFilter(input, false);

  expectEqualClouds(cpu_output, oneapi_output);
  ASSERT_EQ(oneapi_output.size(), 3U);
}

TEST(PCL_OneAPI_PassThroughEdgeCases, NegativeSelectionDiscardNonFinitePoints)
{
  const auto input = makeCloud();
  const auto cpu_output = computeCpuFilter(input, true);
  const auto oneapi_output = computeOneApiFilter(input, true);

  expectEqualClouds(cpu_output, oneapi_output);
  ASSERT_EQ(oneapi_output.size(), 2U);
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}