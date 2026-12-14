#include <pcl/oneapi/sample_consensus/ransac.h>
#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

namespace {

TEST(OneAPISampleConsensus, FindsPlaneInliers)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  cloud->points = {{0.0F, 0.0F, 0.0F},
                   {1.0F, 0.0F, 0.0F},
                   {0.0F, 1.0F, 0.0F},
                   {1.0F, 1.0F, 0.0F},
                   {0.0F, 0.0F, 1.0F}};
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;

  auto model =
      pcl::make_shared<pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ>>(cloud);
  pcl::oneapi::RandomSampleConsensus<pcl::PointXYZ> ransac(model, 0.01);
  ransac.setMaxIterations(100);

  ASSERT_TRUE(ransac.computeModel());

  pcl::Indices inliers;
  ransac.getInliers(inliers);
  EXPECT_EQ(inliers.size(), 4U);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}