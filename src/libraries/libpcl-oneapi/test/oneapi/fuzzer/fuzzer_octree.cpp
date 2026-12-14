#include <cstdint>
#include <iostream>
#include <vector>
#include <cmath>
#include <random>
#include <cstring>

#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/octree/octree_search.h>

//#include <pcl/oneapi/point_cloud.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

struct PriorityPair
{
    int index;
    float dist2;

    bool operator<(const PriorityPair& other) const { return dist2 < other.dist2; }

    bool operator==(const PriorityPair& other) const { return dist2 == other.dist2 && index == other.index; }
};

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

void test_approx_nearest_search(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);
  auto test_points = generateRandomPointCloud(size * 0.2);
  auto query_size = test_points.size();

  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(cloud.points);

  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(test_points.points);

  pcl::oneapi::NeighborIndices result_device(query_size, 1);
  pcl::oneapi::Octree::ResultSqrDists dists_device;

  // oneAPI search
  octree_device.approxNearestSearch(queries_device, result_device, dists_device);

  pcl::Indices result_cpu(test_points.size());
  std::vector<float> dists_cpu(query_size);

  // search on host
  for (unsigned int idx = 0; idx < query_size; idx++)
  {
    // define a search point
    pcl::PointXYZ searchPoint (test_points.points[idx]);

    // execute octree approx nearest search
    octree_device.approxNearestSearchHost(searchPoint, result_cpu[idx], dists_cpu[idx]);
  }

  // compare results
  // For some dataset, the host have slightly different output compare to oneapi version.
  int index_failure = 0;
  int distance_failure = 0;

  for (size_t i = 0; i < query_size; ++i)
  {
    if (result_device.data[i] != result_cpu[i])
    {
       index_failure++;
    }

    if (abs(dists_device[i] - dists_cpu[i]) > 1e-2)
    {
       distance_failure++;
       //std::cout << "Mismatch at index=" << i << " expected=" << dists_pcl[i] << " actual=" << dists_device[i] << "\n";
    }

    if (distance_failure > query_size * 0.1)
    {
       //EXPECT_TRUE(failure < query_size * 0.0001);
       break;
    }
  }

  if (index_failure)
  {
    throw std::runtime_error("Index mismatch for Octree Approximate Nearest search");
  }


  if (distance_failure > query_size * 0.1)
  {
    throw std::runtime_error("Exceed error threshold for Octree Approximate Nearest search");
  }
}

void test_knn_search(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);
  auto test_points = generateRandomPointCloud(size * 0.2);
  auto query_size = test_points.size();

  pcl::oneapi::Octree::PointCloud cloud_device;
  cloud_device.upload(cloud.points);

  pcl::oneapi::Octree octree_device;
  octree_device.setCloud(cloud_device);
  octree_device.build();

  pcl::oneapi::Octree::Queries queries_device;
  queries_device.upload(test_points.points);

  pcl::oneapi::NeighborIndices result_device;
  pcl::oneapi::Octree::ResultSqrDists result_sqr_distance_device;

  int k = 10;

  // oneAPI search
  octree_device.nearestKSearchBatch(queries_device, k, result_device, result_sqr_distance_device);

  //build host octree
  const float host_octree_resolution = 25.f;
  pcl::octree::OctreePointCloudSearch<pcl::PointXYZ> octree_host(host_octree_resolution);
  octree_host.setInputCloud(cloud.makeShared());
  octree_host.addPointsFromInputCloud();

  //prepare output buffers on host
  std::vector<pcl::Indices > result_host(query_size);
  std::vector<std::vector<float> >  dists_host(query_size);
  for(std::size_t i = 0; i < query_size; i++)
  {
    result_host[i].reserve(k);
    dists_host[i].reserve(k);
  }

  // search on host
  for (unsigned int i = 0; i < query_size; i++)
  {
    pcl::PointXYZ searchPoint (test_points.points[i]);

    // execute octree approx nearest search
    octree_host.nearestKSearch(searchPoint, k, result_host[i], dists_host[i]);
  }

  //verify results
  int index_failure = 0;
  for(std::size_t i = 0; i < query_size; ++i)
  {
    const auto&   results_host_cur = result_host[i];
    std::vector<float>&   dists_host_cur = dists_host[i];

    int beg = i * k;
    int end = beg + k;

    const auto beg_dist2 = result_sqr_distance_device + beg;
    const auto end_dist2 = result_sqr_distance_device + end;

    const std::vector<int> result_gpu_cur (result_device.data + beg, result_device.data + end);
    const std::vector<float> dists_gpu_cur (beg_dist2, end_dist2);

    std::vector<PriorityPair> pairs_host;
    std::vector<PriorityPair> pairs_gpu;
    for(int n = 0; n < k; ++n)
    {
      PriorityPair host;
      host.index = results_host_cur[n];
      host.dist2 = dists_host_cur[n];
      pairs_host.push_back(host);

      PriorityPair gpu;
      gpu.index = result_gpu_cur[n];
      gpu.dist2 = dists_gpu_cur[n];
      pairs_gpu.push_back(gpu);
    }

    std::sort(pairs_host.begin(),  pairs_host.end());
    std::sort(pairs_gpu.begin(), pairs_gpu.end());

    while (pairs_host.size ())
    {
      if (pairs_host.back().index != pairs_gpu.back().index)
      {
        index_failure++;
      }

      pairs_host.pop_back();
      pairs_gpu.pop_back();
    }
  }

  if (index_failure > query_size * 0.1)
  {
    throw std::runtime_error("Exceed error threshold for Octree Approximate Nearest search");
  }
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_approx_nearest_search(random_input, size);

    test_knn_search(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
