#include <pcl/filters/statistical_outlier_removal.h>
#include <pcl/oneapi/filters/statistical_outlier_removal.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace {
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<PointXYZ>
computeCpuFilter(const PointCloud<PointXYZ>::ConstPtr& input, int mean_k = 2)
{
  pcl::StatisticalOutlierRemoval<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setMeanK(mean_k);
  filter.setStddevMulThresh(1.0);

  PointCloud<PointXYZ> output;
  filter.filter(output);
  return output;
}

PointCloud<PointXYZ>
computeOneApiFilter(const PointCloud<PointXYZ>::ConstPtr& input, int mean_k = 2)
{
  pcl::oneapi::StatisticalOutlierRemoval<PointXYZ> filter;
  filter.setInputCloud(input);
  filter.setMeanK(mean_k);
  filter.setStddevMulThresh(1.0);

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
    if (std::isnan(expected[index].x))
      EXPECT_TRUE(std::isnan(actual[index].x)) << "at index " << index;
    else
      EXPECT_FLOAT_EQ(actual[index].x, expected[index].x) << "at index " << index;
    EXPECT_FLOAT_EQ(actual[index].y, expected[index].y) << "at index " << index;
    EXPECT_FLOAT_EQ(actual[index].z, expected[index].z) << "at index " << index;
  }
}

PointCloud<PointXYZ>::Ptr
makeCloud(bool include_non_finite)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.0F, 0.0F, 0.0F});
  input->push_back(PointXYZ{0.1F, 0.0F, 0.0F});
  input->push_back(PointXYZ{0.0F, 0.1F, 0.0F});
  input->push_back(PointXYZ{0.1F, 0.1F, 0.0F});
  input->push_back(PointXYZ{10.0F, 10.0F, 10.0F});
  if (include_non_finite)
    input->push_back(PointXYZ{std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F});

  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;
  input->is_dense = !include_non_finite;
  return input;
}
} // namespace

TEST(PCL_OneAPI_StatisticalOutlierRemovalEdgeCases, EmptyInput)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);

  EXPECT_TRUE(computeCpuFilter(input).empty());
  EXPECT_TRUE(computeOneApiFilter(input).empty());
}

TEST(PCL_OneAPI_StatisticalOutlierRemovalEdgeCases, SingletonInput)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.0F, 0.0F, 0.0F});
  input->width = 1;
  input->height = 1;

  expectEqualClouds(computeCpuFilter(input), computeOneApiFilter(input));
}

TEST(PCL_OneAPI_StatisticalOutlierRemovalEdgeCases, MeanKExceedsCloudSize)
{
  const auto input = makeCloud(false);
  const auto cpu_output = computeCpuFilter(input, 20);
  const auto oneapi_output = computeOneApiFilter(input, 20);

  expectEqualClouds(cpu_output, oneapi_output);
}

TEST(PCL_OneAPI_StatisticalOutlierRemovalEdgeCases, RemovesDistantOutlier)
{
  const auto input = makeCloud(false);
  const auto cpu_output = computeCpuFilter(input);
  const auto oneapi_output = computeOneApiFilter(input);

  expectEqualClouds(cpu_output, oneapi_output);
  EXPECT_EQ(oneapi_output.size(), 4U);
}

TEST(PCL_OneAPI_StatisticalOutlierRemovalEdgeCases, MatchesNonFinitePointBehavior)
{
  const auto input = makeCloud(true);
  const auto cpu_output = computeCpuFilter(input);
  const auto oneapi_output = computeOneApiFilter(input);

  expectEqualClouds(cpu_output, oneapi_output);
  ASSERT_EQ(oneapi_output.size(), 5U);
  EXPECT_TRUE(std::isnan(oneapi_output.back().x));
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}