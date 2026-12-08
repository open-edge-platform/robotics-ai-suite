#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/point_cloud.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

#include <array>

namespace {

using pcl::oneapi::DEVICE_MEMORY;
using pcl::oneapi::DeviceArray;
using pcl::oneapi::HOST_MEMORY;
using pcl::oneapi::PointCloudDev;
using pcl::oneapi::SHARED_MEMORY;

TEST(OneAPICommon, DefaultQueueIsStable)
{
  auto& first = pcl::oneapi::getDefaultQueue();
  auto& second = pcl::oneapi::getDefaultQueue();

  EXPECT_EQ(&first, &second);
  EXPECT_TRUE(first.get_device().is_cpu() || first.get_device().is_gpu());
}

TEST(OneAPICommon, AllocatesExpectedUsmKinds)
{
  auto& queue = pcl::oneapi::getDefaultQueue();
  const auto context = queue.get_context();

  DeviceArray<int> shared(4, SHARED_MEMORY);
  DeviceArray<int> device(4, DEVICE_MEMORY);
  DeviceArray<int> host(4, HOST_MEMORY);

  EXPECT_EQ(sycl::get_pointer_type(shared.ptr(), context), sycl::usm::alloc::shared);
  EXPECT_EQ(sycl::get_pointer_type(device.ptr(), context), sycl::usm::alloc::device);
  EXPECT_EQ(sycl::get_pointer_type(host.ptr(), context), sycl::usm::alloc::host);
}

TEST(OneAPICommon, AllocatesUsmInCallerQueueContext)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  DeviceArray<int> shared(4, &caller_queue);
  DeviceArray<int> device;
  device.create(4, DEVICE_MEMORY, &caller_queue);
  DeviceArray<int> host;
  host.create(4, HOST_MEMORY, &caller_queue);

  const auto context = caller_queue.get_context();
  EXPECT_EQ(&shared.getQueue(), &caller_queue);
  EXPECT_EQ(&device.getQueue(), &caller_queue);
  EXPECT_EQ(&host.getQueue(), &caller_queue);
  EXPECT_EQ(sycl::get_pointer_type(shared.ptr(), context), sycl::usm::alloc::shared);
  EXPECT_EQ(sycl::get_pointer_type(device.ptr(), context), sycl::usm::alloc::device);
  EXPECT_EQ(sycl::get_pointer_type(host.ptr(), context), sycl::usm::alloc::host);
}

TEST(OneAPICommon, NullQueueUsesDefaultForAllocation)
{
  auto& queue = pcl::oneapi::getDefaultQueue();

  DeviceArray<int> constructed(4, nullptr);
  DeviceArray<int> created;
  created.create(4, nullptr);
  DeviceArray<int> device;
  device.create(4, DEVICE_MEMORY, nullptr);
  DeviceArray<int> host;
  host.create(4, HOST_MEMORY, nullptr);

  EXPECT_EQ(&constructed.getQueue(), &queue);
  EXPECT_EQ(&created.getQueue(), &queue);
  EXPECT_EQ(&device.getQueue(), &queue);
  EXPECT_EQ(&host.getQueue(), &queue);
}

TEST(OneAPICommon, NullQueueUsesDefaultForTwoDimensionalAllocation)
{
  auto& queue = pcl::oneapi::getDefaultQueue();

  pcl::oneapi::DeviceArray2D<int> constructed(2, 2, nullptr);
  pcl::oneapi::DeviceArray2D<int> created;
  created.create(2, 2, nullptr);
  pcl::oneapi::DeviceArray2D<int> device;
  device.create(2, 2, DEVICE_MEMORY, nullptr);

  EXPECT_EQ(&constructed.getQueue(), &queue);
  EXPECT_EQ(&created.getQueue(), &queue);
  EXPECT_EQ(&device.getQueue(), &queue);
}

TEST(OneAPICommon, NullQueueUsesDefaultForPatternFill)
{
  auto& queue = pcl::oneapi::getDefaultQueue();
  DeviceArray<int> filled(4, nullptr, 17, true);

  EXPECT_EQ(&filled.getQueue(), &queue);
  EXPECT_EQ(filled.ptr()[0], 17);
  EXPECT_EQ(filled.ptr()[1], 17);
  EXPECT_EQ(filled.ptr()[3], 17);
}

TEST(OneAPICommon, PreservesCallerQueueAcrossMemoryLifecycle)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  DeviceArray<int> source;
  source.create(4, DEVICE_MEMORY, &caller_queue);
  DeviceArray<int> copied(source);
  DeviceArray<int> assigned;
  assigned = source;
  DeviceArray<int> transferred;
  source.copyTo(transferred);
  source.resize(8);

  EXPECT_EQ(&source.getQueue(), &caller_queue);
  EXPECT_EQ(&copied.getQueue(), &caller_queue);
  EXPECT_EQ(&assigned.getQueue(), &caller_queue);
  EXPECT_EQ(&transferred.getQueue(), &caller_queue);
  EXPECT_EQ(sycl::get_pointer_type(source.ptr(), caller_queue.get_context()),
            sycl::usm::alloc::device);

  DeviceArray<int> swapped;
  source.swap(swapped);
  EXPECT_EQ(&swapped.getQueue(), &caller_queue);
}

TEST(OneAPICommon, PreservesCallerQueueAcrossTwoDimensionalMemoryLifecycle)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  pcl::oneapi::DeviceArray2D<int> source;
  source.create(2, 2, DEVICE_MEMORY, &caller_queue);
  pcl::oneapi::DeviceArray2D<int> copied(source);
  pcl::oneapi::DeviceArray2D<int> assigned;
  assigned = source;
  pcl::oneapi::DeviceArray2D<int> transferred;
  source.copyTo(transferred);

  EXPECT_EQ(&source.getQueue(), &caller_queue);
  EXPECT_EQ(&copied.getQueue(), &caller_queue);
  EXPECT_EQ(&assigned.getQueue(), &caller_queue);
  EXPECT_EQ(&transferred.getQueue(), &caller_queue);

  pcl::oneapi::DeviceArray2D<int> swapped;
  source.swap(swapped);
  EXPECT_EQ(&swapped.getQueue(), &caller_queue);
}

TEST(OneAPICommon, AdoptsCallerOwnedUsmWithoutFreeingIt)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  int* const caller_memory = sycl::malloc_shared<int>(4, caller_queue);
  ASSERT_NE(caller_memory, nullptr);

  {
    DeviceArray<int> adopted;
    adopted.adopt(caller_memory, 4, caller_queue);
    adopted.ptr()[0] = 7;

    EXPECT_EQ(adopted.ptr(), caller_memory);
    EXPECT_EQ(&adopted.getQueue(), &caller_queue);
    EXPECT_EQ(adopted.size(), 4U);
  }

  EXPECT_EQ(caller_memory[0], 7);
  sycl::free(caller_memory, caller_queue);
}

TEST(OneAPICommon, PointCloudAdoptsCallerOwnedUsmWithoutFreeingIt)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  auto* const caller_memory = sycl::malloc_shared<pcl::PointXYZ>(2, caller_queue);
  ASSERT_NE(caller_memory, nullptr);

  {
    PointCloudDev<pcl::PointXYZ> cloud;
    cloud.adopt(caller_memory, 2, 1, caller_queue);
    cloud.points.ptr()[0] = pcl::PointXYZ{1.0F, 2.0F, 3.0F};

    EXPECT_EQ(cloud.points.ptr(), caller_memory);
    EXPECT_EQ(&cloud.points.getQueue(), &caller_queue);
    EXPECT_EQ(cloud.width, 2U);
    EXPECT_EQ(cloud.height, 1U);
  }

  EXPECT_FLOAT_EQ(caller_memory[0].x, 1.0F);
  sycl::free(caller_memory, caller_queue);
}

TEST(OneAPICommon, PointCloudUsesCallerQueueForConstructionAndCreation)
{
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  auto input = pcl::make_shared<pcl::PointCloud<pcl::PointXYZ>>();
  input->points = {{1.0F, 2.0F, 3.0F}, {4.0F, 5.0F, 6.0F}};
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;

  PointCloudDev<pcl::PointXYZ> uploaded(input, &caller_queue);
  PointCloudDev<pcl::PointXYZ> created;
  created.create(2, 1, &caller_queue);

  EXPECT_EQ(&uploaded.points.getQueue(), &caller_queue);
  EXPECT_EQ(&created.points.getQueue(), &caller_queue);
  EXPECT_EQ(sycl::get_pointer_type(uploaded.points.ptr(), caller_queue.get_context()),
            sycl::usm::alloc::shared);
  EXPECT_EQ(uploaded.width, input->width);
  EXPECT_EQ(uploaded.height, input->height);
}

TEST(OneAPICommon, PointCloudUsesDefaultForNullQueue)
{
  auto& queue = pcl::oneapi::getDefaultQueue();

  PointCloudDev<pcl::PointXYZ> constructed(2, nullptr);
  PointCloudDev<pcl::PointXYZ> created;
  created.create(2, 1, nullptr);

  EXPECT_EQ(&constructed.points.getQueue(), &queue);
  EXPECT_EQ(&created.points.getQueue(), &queue);
}

TEST(OneAPICommon, TransfersAndCopiesUsmMemory)
{
  const std::array<int, 4> input{1, 2, 3, 4};
  std::array<int, 4> output{};

  DeviceArray<int> source(input.data(), input.size());
  DeviceArray<int> copy;
  source.copyTo(copy);
  source.clear();

  copy.download(output.data());
  EXPECT_EQ(output, input);
}

TEST(OneAPICommon, BoundsPartialTransfers)
{
  const std::array<int, 4> input{1, 2, 3, 4};
  const std::array<int, 2> replacement{8, 9};
  std::array<int, 4> output{};

  DeviceArray<int> memory(input.data(), input.size());
  EXPECT_TRUE(memory.upload(replacement.data(), 1, replacement.size()));
  EXPECT_FALSE(memory.upload(replacement.data(), 3, replacement.size()));
  memory.download(output.data());

  EXPECT_EQ(output, (std::array<int, 4>{1, 8, 9, 4}));
}

TEST(OneAPICommon, TransfersTwoDimensionalRowsWithStride)
{
  constexpr int rows = 2;
  constexpr int columns = 2;
  constexpr int stride = 3;
  const std::array<int, rows * stride> input{1, 2, -1, 3, 4, -1};
  std::array<int, rows * stride> output{0, 0, -2, 0, 0, -2};

  pcl::oneapi::DeviceArray2D<int> memory;
  memory.upload(input.data(), stride * sizeof(int), rows, columns);
  memory.download(output.data(), stride * sizeof(int));

  EXPECT_EQ(output[0], 1);
  EXPECT_EQ(output[1], 2);
  EXPECT_EQ(output[2], -2);
  EXPECT_EQ(output[3], 3);
  EXPECT_EQ(output[4], 4);
  EXPECT_EQ(output[5], -2);
}

TEST(OneAPICommon, RowPointersUsePhysicalStride)
{
  std::array<int, 12> storage{};
  pcl::oneapi::DeviceArray2D<int> memory(3, 2, storage.data(), 4 * sizeof(int));

  EXPECT_EQ(memory.ptr(1), storage.data() + 4);
  EXPECT_EQ(memory.ptr(2), storage.data() + 8);
  const auto& const_memory = memory;
  EXPECT_EQ(const_memory.ptr(1), storage.data() + 4);
  EXPECT_EQ(const_memory.ptr(2), storage.data() + 8);

  memory.ptr(1)[0] = 42;
  EXPECT_EQ(storage[4], 42);
  EXPECT_EQ(storage[2], 0);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}