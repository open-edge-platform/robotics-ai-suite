#include <pcl/oneapi/registration/correspondence_estimation.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

namespace {

TEST(OneAPIRegistration, FindsNearestTargetCorrespondences)
{
  auto source = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  source->points = {{0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
  source->width = static_cast<std::uint32_t>(source->points.size());
  source->height = 1;

  auto target = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  target->points = {{0.1F, 0.0F, 0.0F}, {1.9F, 0.0F, 0.0F}};
  target->width = static_cast<std::uint32_t>(target->points.size());
  target->height = 1;

  pcl::oneapi::registration::CorrespondenceEstimation<pcl::PointXYZ, pcl::PointXYZ>
      estimation;
  estimation.setInputSource(source);
  estimation.setInputTarget(target);

  pcl::Correspondences correspondences;
  estimation.determineCorrespondences(correspondences);

  ASSERT_EQ(correspondences.size(), 2U);
  EXPECT_EQ(correspondences[0].index_match, 0);
  EXPECT_EQ(correspondences[1].index_match, 1);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}