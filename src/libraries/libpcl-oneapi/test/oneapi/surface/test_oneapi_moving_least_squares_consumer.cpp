#include <pcl/oneapi/surface/mls.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

namespace {

TEST(OneAPISurface, SmoothsPlanarPointCloud)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  for (int x = 0; x < 3; ++x) {
    for (int y = 0; y < 3; ++y) {
      cloud->points.emplace_back(static_cast<float>(x), static_cast<float>(y), 0.0F);
    }
  }
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;

  pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointXYZ> smoothing;
  smoothing.setInputCloud(cloud);
  smoothing.setSearchRadius(2.0);

  pcl::PointCloud<pcl::PointXYZ> output;
  smoothing.process(output);

  EXPECT_EQ(output.size(), cloud->size());
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}