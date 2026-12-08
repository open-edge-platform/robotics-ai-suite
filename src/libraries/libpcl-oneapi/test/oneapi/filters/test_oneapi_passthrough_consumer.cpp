#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

#include <array>

namespace {

TEST(OneAPIFilters, PassThroughFiltersFieldRange)
{
  using Point = pcl::PointXYZ;
  auto input = pcl::make_shared<pcl::PointCloud<Point>>();
  input->points = {{-1.0F, 0.0F, 0.0F}, {0.5F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
  input->width = static_cast<std::uint32_t>(input->points.size());
  input->height = 1;

  pcl::oneapi::PassThrough<Point> filter;
  filter.setInputCloud(input);
  filter.setFilterFieldName("x");
  filter.setFilterLimits(0.0F, 1.0F);

  pcl::oneapi::PointCloudDev<Point> output;
  filter.filter(output);

  ASSERT_EQ(output.size(), 1U);
  EXPECT_FLOAT_EQ(output.points[0].x, 0.5F);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}