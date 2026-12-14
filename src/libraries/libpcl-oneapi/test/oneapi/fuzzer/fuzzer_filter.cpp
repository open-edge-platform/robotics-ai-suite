#include <cstdint>
#include <iostream>
#include <vector>
#include <random>
#include <cstring>

#include <pcl/oneapi/filters/passthrough.h>
#include <pcl/filters/passthrough.h>

#include <pcl/oneapi/filters/voxel_grid.h>
#include <pcl/filters/voxel_grid.h>

#include <pcl/oneapi/filters/statistical_outlier_removal.h>
#include <pcl/filters/statistical_outlier_removal.h>

#include <pcl/oneapi/point_cloud.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#define IS_NAN(x) (((x) < 0) == ((x) >= 0))

pcl::PointCloud<pcl::PointXYZ> generateRandomPointCloud(size_t size)
{
  pcl::PointCloud<pcl::PointXYZ> cloud;
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_real_distribution<float> distribution(-100.0f, 100.0f); // Adjust range as needed
  for (size_t i = 0; i < size; i++) { // Assuming each point is represented by 3 floats (x, y, z)
      float x = distribution(gen);
      float y = distribution(gen);
      float z = distribution(gen);
      cloud.emplace_back(x,y,z);
  }
  return cloud;
}

void test_voxelgrid(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);

  float leaf_size = 1.0f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > leaf_size) && (random_input[i] < 10.f))
      {

        leaf_size = random_input[i];
        break;
      }
    }
  }

  pcl::oneapi::VoxelGrid<pcl::PointXYZ> vg;
  vg.setInputCloud(cloud.makeShared());
  vg.setLeafSize(leaf_size, leaf_size, leaf_size);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ>::Ptr cloud_filtered_oneapi (new pcl::oneapi::PointCloudDev<pcl::PointXYZ>);
  vg.filter(*cloud_filtered_oneapi);

  pcl::VoxelGrid<pcl::PointXYZ> vg_cpu;
  vg_cpu.setInputCloud(cloud.makeShared());
  vg_cpu.setLeafSize(leaf_size, leaf_size, leaf_size);

  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_filtered_cpu (new pcl::PointCloud<pcl::PointXYZ>);
  vg_cpu.filter(*cloud_filtered_cpu);

  if (abs(int(cloud_filtered_oneapi->size() - cloud_filtered_cpu->size())) > 1)
  {
    std::cout << "Leaf size=" << leaf_size << "\n";
    std::cout << "GPU filter size=" << cloud_filtered_oneapi->size() << "\n";
    std::cout << "CPU filter size=" << cloud_filtered_cpu->size() << "\n";
    throw std::runtime_error("Voxelgrid size mismatch");
  }
}

void test_passthrough(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);

  float upper_limit = 1.0f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.0f) && (random_input[i] < 1.f))
      {
        upper_limit = random_input[i];
        break;
      }
    }
  }

  pcl::oneapi::PassThrough<pcl::PointXYZ> ps;
  ps.setInputCloud(cloud.makeShared());
  ps.setFilterFieldName("z");
  ps.setFilterLimits(0.0, upper_limit);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ>::Ptr cloud_filtered_oneapi (new pcl::oneapi::PointCloudDev<pcl::PointXYZ>);
  ps.filter(*cloud_filtered_oneapi);

  pcl::PassThrough<pcl::PointXYZ> ps_cpu;
  ps_cpu.setInputCloud(cloud.makeShared());
  ps_cpu.setFilterFieldName("z");
  ps_cpu.setFilterLimits(0.0, upper_limit);

  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_filtered_cpu (new pcl::PointCloud<pcl::PointXYZ>);
  ps_cpu.filter(*cloud_filtered_cpu);

  if (abs(int(cloud_filtered_oneapi->size() - cloud_filtered_cpu->size())) > 1)
  {
    std::cout << "Upper limit=" << upper_limit << "\n";
    std::cout << "GPU filter size=" << cloud_filtered_oneapi->size() << "\n";
    std::cout << "CPU filter size=" << cloud_filtered_cpu->size() << "\n";
    throw std::runtime_error("Passthrough size mismatch");
  }
}

void test_statisticalremoval(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);

  float threshold = 1.0f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.0f) && (random_input[i] < 1.f))
      {
        threshold = random_input[i];
        break;
      }
    }
  }

  pcl::oneapi::StatisticalOutlierRemoval<pcl::PointXYZ> sor;
  sor.setInputCloud(cloud.makeShared());
  sor.setMeanK(50);
  sor.setStddevMulThresh(threshold);

  pcl::oneapi::PointCloudDev<pcl::PointXYZ>::Ptr cloud_filtered_oneapi (new pcl::oneapi::PointCloudDev<pcl::PointXYZ>);
  sor.filter(*cloud_filtered_oneapi);

  pcl::StatisticalOutlierRemoval<pcl::PointXYZ> sor_cpu;
  sor_cpu.setInputCloud(cloud.makeShared());
  sor_cpu.setMeanK(50);
  sor_cpu.setStddevMulThresh(threshold);

  pcl::PointCloud<pcl::PointXYZ>::Ptr cloud_filtered_cpu (new pcl::PointCloud<pcl::PointXYZ>);
  sor_cpu.filter(*cloud_filtered_cpu);

  if (abs(int(cloud_filtered_oneapi->size() - cloud_filtered_cpu->size())) > 1)
  {
    std::cout << "threshold=" << threshold << "\n";
    std::cout << "GPU filter size=" << cloud_filtered_oneapi->size() << "\n";
    std::cout << "CPU filter size=" << cloud_filtered_cpu->size() << "\n";
    throw std::runtime_error("Statistical outlier remove size mismatch");
  }
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_passthrough(random_input, size);
    test_voxelgrid(random_input, size);
    test_statisticalremoval(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
