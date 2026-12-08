#include <cstdint>
#include <iostream>
#include <vector>
#include <cmath>
#include <random>
#include <cstring>

#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>

pcl::PointCloud<pcl::PointXYZ> generateRandomPointCloud(size_t size)
{
  pcl::PointCloud<pcl::PointXYZ> cloud;
  std::random_device rd;
  std::mt19937 gen(rd());
  std::uniform_real_distribution<float> distribution(-1000.0f, 1000.0f); // Adjust range as needed
  for (size_t i = 0; i < size; i++) { // Assuming each point is represented by 3 floats (x, y, z)
      float x = distribution(gen);
      float y = distribution(gen);
      float z = distribution(gen);
      cloud.emplace_back(x,y,z);
  }
  return cloud;
}

void radius_search(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);

  auto test_points = generateRandomPointCloud(size*0.01f);

  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> kdtree_oneapi(false);
  kdtree_oneapi.setInputCloud(cloud.makeShared());

  std::vector<pcl::Indices> k_indices;
  std::vector<std::vector<float>> k_distances;
  kdtree_oneapi.radiusSearch(test_points.makeShared(), random_input[0], k_indices, k_distances);
}

void knn_search(const int *random_input, std::size_t size)
{
  int num_of_neighbors = random_input[size-1] <= 0 ? 5 : random_input[size-1];
  if ((num_of_neighbors == 0) || (num_of_neighbors > size))
    return;

  auto cloud = generateRandomPointCloud(size);

  auto test_points = generateRandomPointCloud(size*0.1f);

  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> kdtree_oneapi(false);
  kdtree_oneapi.setInputCloud(cloud.makeShared());

  std::vector<pcl::Indices> k_indices;
  std::vector<std::vector<float>> k_distances;
  kdtree_oneapi.nearestKSearch(test_points.makeShared(), num_of_neighbors, k_indices, k_distances);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 100)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    radius_search(random_input, size);

    const int *random_int = reinterpret_cast<const int *>(data);
    knn_search(random_int, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
