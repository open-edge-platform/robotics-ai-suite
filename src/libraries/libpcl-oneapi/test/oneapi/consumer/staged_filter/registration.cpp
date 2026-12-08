#include <pcl/oneapi/registration/correspondence_estimation.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <cstdint>

int
main()
{
  using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

  auto source = pcl::make_shared<PointCloud>();
  source->points = {{0.0F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
  source->width = static_cast<std::uint32_t>(source->size());
  source->height = 1;

  auto target = pcl::make_shared<PointCloud>();
  target->points = {{0.1F, 0.0F, 0.0F}, {1.9F, 0.0F, 0.0F}};
  target->width = static_cast<std::uint32_t>(target->size());
  target->height = 1;

  pcl::oneapi::registration::CorrespondenceEstimation<pcl::PointXYZ, pcl::PointXYZ>
      estimation;
  estimation.setInputSource(source);
  estimation.setInputTarget(target);

  pcl::Correspondences correspondences;
  estimation.determineCorrespondences(correspondences);
  return correspondences.size() == 2U && correspondences[0].index_match == 0 &&
                 correspondences[1].index_match == 1
             ? 0
             : 1;
}