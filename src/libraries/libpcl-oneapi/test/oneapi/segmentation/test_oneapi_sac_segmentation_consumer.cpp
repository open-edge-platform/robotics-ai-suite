#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

namespace {

TEST(OneAPISegmentation, SegmentsPlaneInliers)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  cloud->points = {{0.0F, 0.0F, 0.0F},
                   {1.0F, 0.0F, 0.0F},
                   {0.0F, 1.0F, 0.0F},
                   {1.0F, 1.0F, 0.0F},
                   {0.0F, 0.0F, 1.0F}};
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;

  pcl::oneapi::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setModelType(pcl::oneapi::SACMODEL_PLANE);
  segmentation.setMethodType(pcl::oneapi::SAC_RANSAC);
  segmentation.setDistanceThreshold(0.01);
  segmentation.setMaxIterations(100);
  segmentation.setInputCloud(cloud);

  pcl::oneapi::PointIndicesDev inliers;
  pcl::ModelCoefficients coefficients;
  segmentation.segment(inliers, coefficients);

  EXPECT_EQ(inliers.indices.size(), 4U);
  EXPECT_EQ(coefficients.values.size(), 4U);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}