#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <cmath>
#include <cstdint>

int
main()
{
  const auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  caller_queue.wait_and_throw();

  auto input = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  input->points = {{-1.0F, 0.0F, 0.0F}, {0.5F, 0.0F, 0.0F}, {2.0F, 0.0F, 0.0F}};
  input->width = static_cast<std::uint32_t>(input->points.size());
  input->height = 1;

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> device_input(input, &caller_queue);
  pcl::oneapi::PassThrough<pcl::PointXYZ> pass_through;
  pass_through.setQueue(caller_queue);
  pass_through.setInputCloud(device_input.makeShared());
  pass_through.setFilterFieldName("x");
  pass_through.setFilterLimits(0.0F, 1.0F);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> device_filtered;
  pass_through.filter(device_filtered);

  pcl::oneapi::VoxelGrid<pcl::PointXYZ> voxel_grid;
  voxel_grid.setQueue(caller_queue);
  voxel_grid.setInputCloud(device_filtered.makeShared());
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ> device_output;
  voxel_grid.filter(device_output);

  if (&device_input.points.getQueue() != &caller_queue ||
      &device_filtered.points.getQueue() != &caller_queue ||
      &device_output.points.getQueue() != &caller_queue)
    return 1;

  pcl::PointCloud<pcl::PointXYZ> output;
  device_output.download(output);
  return output.size() != 1U || std::fabs(output.front().x - 0.5F) > 1.0e-6F ? 2 : 0;
}