#include <pcl/common/transforms.h>
#include <pcl/filters/passthrough.h>
#include <pcl/filters/voxel_grid.h>
#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/common/transforms.h>
#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

namespace {
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<PointXYZ>::Ptr
makeCloud()
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.1F, 0.1F, -1.0F});
  input->push_back(PointXYZ{0.1F, 0.1F, 0.1F});
  input->push_back(PointXYZ{0.3F, 0.3F, 0.3F});
  input->push_back(PointXYZ{1.1F, 1.1F, 0.2F});
  input->push_back(PointXYZ{1.3F, 1.3F, 0.4F});
  input->push_back(PointXYZ{2.0F, 2.0F, 2.0F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;
  return input;
}

PointCloud<PointXYZ>
computeCpuPipeline(const PointCloud<PointXYZ>::ConstPtr& input)
{
  pcl::PassThrough<PointXYZ> pass_through;
  pass_through.setInputCloud(input);
  pass_through.setFilterFieldName("z");
  pass_through.setFilterLimits(0.0F, 1.0F);

  PointCloud<PointXYZ> filtered;
  pass_through.filter(filtered);

  pcl::VoxelGrid<PointXYZ> voxel_grid;
  voxel_grid.setInputCloud(filtered.makeShared());
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

  PointCloud<PointXYZ> output;
  voxel_grid.filter(output);
  return output;
}

PointCloud<PointXYZ>
computeOneApiPipeline(const PointCloud<PointXYZ>::ConstPtr& input)
{
  auto device_input = pcl::oneapi::PointCloudDev<PointXYZ>(input).makeShared();

  pcl::oneapi::PassThrough<PointXYZ> pass_through;
  pass_through.setInputCloud(device_input);
  pass_through.setFilterFieldName("z");
  pass_through.setFilterLimits(0.0F, 1.0F);

  auto device_filtered = pcl::oneapi::PointCloudDev<PointXYZ>::Ptr(
      new pcl::oneapi::PointCloudDev<PointXYZ>);
  pass_through.filter(*device_filtered);

  pcl::oneapi::VoxelGrid<PointXYZ> voxel_grid;
  voxel_grid.setInputCloud(device_filtered);
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

  pcl::oneapi::PointCloudDev<PointXYZ> device_output;
  voxel_grid.filter(device_output);

  PointCloud<PointXYZ> output;
  device_output.download(output);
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

TEST(PCL_OneAPI_FilterPipeline, PassThroughThenVoxelGrid)
{
  const auto input = makeCloud();
  const auto cpu_output = computeCpuPipeline(input);
  const auto oneapi_output = computeOneApiPipeline(input);

  expectEqualClouds(cpu_output, oneapi_output);
  EXPECT_EQ(oneapi_output.size(), 2U);
}

TEST(PCL_OneAPI_FilterPipeline, UsesCallerOwnedQueue)
{
  const auto input = makeCloud();
  sycl::queue caller_queue(pcl::oneapi::getDefaultQueue().get_context(),
                           pcl::oneapi::getDefaultQueue().get_device());

  auto device_input =
      pcl::oneapi::PointCloudDev<PointXYZ>(input, &caller_queue).makeShared();
  pcl::oneapi::PassThrough<PointXYZ> pass_through;
  pass_through.setQueue(caller_queue);
  pass_through.setInputCloud(device_input);
  pass_through.setFilterFieldName("z");
  pass_through.setFilterLimits(0.0F, 1.0F);

  auto device_filtered = pcl::oneapi::PointCloudDev<PointXYZ>::Ptr(
      new pcl::oneapi::PointCloudDev<PointXYZ>);
  pass_through.filter(*device_filtered);

  pcl::oneapi::VoxelGrid<PointXYZ> voxel_grid;
  voxel_grid.setQueue(caller_queue);
  voxel_grid.setInputCloud(device_filtered);
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

  pcl::oneapi::PointCloudDev<PointXYZ> device_output;
  voxel_grid.filter(device_output);
  caller_queue.wait_and_throw();

  PointCloud<PointXYZ> output;
  device_output.download(output);
  EXPECT_EQ(&pass_through.getQueue(), &caller_queue);
  EXPECT_EQ(&voxel_grid.getQueue(), &caller_queue);
  EXPECT_EQ(&device_input->points.getQueue(), &caller_queue);
  EXPECT_EQ(&device_filtered->points.getQueue(), &caller_queue);
  EXPECT_EQ(&device_output.points.getQueue(), &caller_queue);
  expectEqualClouds(computeCpuPipeline(input), output);
}

TEST(PCL_OneAPI_FilterPipeline, UsesCallerOwnedUsmInput)
{
  const auto input = makeCloud();
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  auto* const caller_memory =
      sycl::malloc_shared<PointXYZ>(input->size(), caller_queue);
  ASSERT_NE(caller_memory, nullptr);
  std::copy(input->begin(), input->end(), caller_memory);

  {
    auto device_input = pcl::oneapi::PointCloudDev<PointXYZ>::Ptr(
        new pcl::oneapi::PointCloudDev<PointXYZ>);
    device_input->adopt(caller_memory, input->size(), 1, caller_queue);

    pcl::oneapi::PassThrough<PointXYZ> pass_through;
    pass_through.setQueue(caller_queue);
    pass_through.setInputCloud(device_input);
    pass_through.setFilterFieldName("z");
    pass_through.setFilterLimits(0.0F, 1.0F);

    pcl::oneapi::PointCloudDev<PointXYZ> filtered_dev;
    pass_through.filter(filtered_dev);

    pcl::oneapi::VoxelGrid<PointXYZ> voxel_grid;
    voxel_grid.setQueue(caller_queue);
    voxel_grid.setInputCloud(filtered_dev.makeShared());
    voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

    pcl::oneapi::PointCloudDev<PointXYZ> output_dev;
    voxel_grid.filter(output_dev);

    PointCloud<PointXYZ> output;
    output_dev.download(output);
    EXPECT_EQ(&device_input->points.getQueue(), &caller_queue);
    EXPECT_EQ(&filtered_dev.points.getQueue(), &caller_queue);
    EXPECT_EQ(&output_dev.points.getQueue(), &caller_queue);
    expectEqualClouds(computeCpuPipeline(input), output);
  }

  sycl::free(caller_memory, caller_queue);
}

TEST(PCL_OneAPI_FilterPipeline, RejectsInputFromDifferentQueueContext)
{
  const auto input = makeCloud();
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::context input_context(default_queue.get_device());
  sycl::queue input_queue(input_context, default_queue.get_device());
  auto device_input =
      pcl::oneapi::PointCloudDev<PointXYZ>(input, &input_queue).makeShared();

  pcl::oneapi::PassThrough<PointXYZ> pass_through;
  pass_through.setQueue(default_queue);
  pass_through.setInputCloud(device_input);
  pass_through.setFilterFieldName("z");
  pass_through.setFilterLimits(0.0F, 1.0F);

  pcl::oneapi::PointCloudDev<PointXYZ> output;
  EXPECT_THROW(pass_through.filter(output), std::invalid_argument);
}

TEST(PCL_OneAPI_FilterPipeline, AsyncDeviceMemoryPipelineWithTransform)
{
  const auto input = makeCloud();
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  auto device_input = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>();
  device_input->points.create(input->size(), pcl::oneapi::DEVICE_MEMORY, &q);
  device_input->width = input->width;
  device_input->height = input->height;
  device_input->is_dense = true;
  sycl::event upload_ev = q.memcpy(device_input->points.ptr(),
                                   input->points.data(),
                                   input->size() * sizeof(PointXYZ));

  pcl::oneapi::PassThrough<PointXYZ> pass_through;
  pass_through.setQueue(q);
  pass_through.setInputCloud(device_input);
  pass_through.setFilterFieldName("z");
  pass_through.setFilterLimits(0.0F, 1.0F);

  auto device_filtered = pcl::make_shared<pcl::oneapi::PointCloudDev<PointXYZ>>();
  sycl::event pt_ev = pass_through.filterAsync(*device_filtered, {upload_ev});
  EXPECT_EQ(sycl::get_pointer_type(device_filtered->points.ptr(), q.get_context()),
            sycl::usm::alloc::device);

  pcl::oneapi::VoxelGrid<PointXYZ> voxel_grid;
  voxel_grid.setQueue(q);
  voxel_grid.setInputCloud(device_filtered);
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);

  pcl::oneapi::PointCloudDev<PointXYZ> device_downsampled;
  sycl::event vg_ev = voxel_grid.filterAsync(device_downsampled, {pt_ev});
  EXPECT_EQ(sycl::get_pointer_type(device_downsampled.points.ptr(), q.get_context()),
            sycl::usm::alloc::device);

  Eigen::Affine3f tf = Eigen::Affine3f::Identity();
  tf.translation() << 1.5F, -0.5F, 0.25F;
  pcl::oneapi::PointCloudDev<PointXYZ> device_transformed;
  sycl::event tf_ev = pcl::oneapi::transformPointCloud(
      device_downsampled, device_transformed, tf, q, {vg_ev});

  PointCloud<PointXYZ> actual(device_transformed.size(), 1);
  q.memcpy(actual.points.data(),
           device_transformed.points.ptr(),
           device_transformed.size() * sizeof(PointXYZ),
           {tf_ev})
      .wait_and_throw();

  const auto cpu_downsampled = computeCpuPipeline(input);
  PointCloud<PointXYZ> expected;
  pcl::transformPointCloud(cpu_downsampled, expected, tf);

  expectEqualClouds(expected, actual);
}

TEST(PCL_OneAPI_FilterPipeline, VoxelGridCustomStridedLidarPointStruct)
{
  struct alignas(16) CustomLidarPoint {
    PCL_ADD_POINT4D;
    float intensity;
    double timestamp;
    std::uint16_t ring;
  };
  static_assert(sizeof(CustomLidarPoint) % sizeof(float) == 0);

  const auto input = makeCloud();
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue q(default_queue.get_context(), default_queue.get_device());

  const std::size_t n = input->size();
  std::vector<CustomLidarPoint> h_pts(n);
  for (std::size_t i = 0; i < n; ++i) {
    h_pts[i].x = (*input)[i].x;
    h_pts[i].y = (*input)[i].y;
    h_pts[i].z = (*input)[i].z;
    h_pts[i].intensity = static_cast<float>(i);
    h_pts[i].timestamp = 42.0 + 1e-3 * static_cast<double>(i);
    h_pts[i].ring = static_cast<std::uint16_t>(i);
  }

  CustomLidarPoint* d_pts = sycl::malloc_device<CustomLidarPoint>(n, q);
  ASSERT_NE(d_pts, nullptr);
  sycl::event up_ev = q.memcpy(d_pts, h_pts.data(), n * sizeof(CustomLidarPoint));

  pcl::oneapi::VoxelGrid<PointXYZ> voxel_grid;
  voxel_grid.setQueue(q);
  voxel_grid.setLeafSize(1.0F, 1.0F, 1.0F);
  voxel_grid.setFilterFieldName("z");
  voxel_grid.setFilterLimits(0.0, 1.0);

  pcl::oneapi::PointCloudDev<PointXYZ> device_out;
  sycl::event vg_ev = voxel_grid.filterAsync(reinterpret_cast<const float*>(d_pts),
                                             n,
                                             device_out,
                                             sizeof(CustomLidarPoint),
                                             {up_ev});

  PointCloud<PointXYZ> actual(device_out.size(), 1);
  q.memcpy(actual.points.data(),
           device_out.points.ptr(),
           device_out.size() * sizeof(PointXYZ),
           {vg_ev})
      .wait_and_throw();

  expectEqualClouds(computeCpuPipeline(input), actual);

  EXPECT_THROW(
      voxel_grid.filter(reinterpret_cast<const float*>(d_pts), n, device_out, 8),
      std::invalid_argument);

  sycl::free(d_pts, q);
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}