#include <cstdint>
#include <iostream>
#include <vector>
#include <random>
#include <cstring>

#include <pcl/oneapi/features/normal_3d.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>

#include <pcl/features/normal_3d.h>
#include <pcl/search/search.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#define IS_NAN(x) (((x) < 0) == ((x) >= 0))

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

void compare_result(pcl::PointCloud<pcl::Normal>& a, pcl::PointCloud<pcl::Normal>& b,
    float precision)
{
  if (a.size() != b.size())
  {
    throw std::runtime_error("Moving least squares size mismatch compare between CPU and oneapi version");
  }

  const int accepted_mismatch_range = (int)(a.size() * 0.03);

  std::vector<std::pair<sycl::float4, sycl::float4>> mismatch_pair;

  // Verification
  for (int i = 0; i < a.size(); ++i)
  {
    if ((abs(a[i].normal_x - b[i].normal_x) >= precision) ||
        (abs(a[i].normal_y - b[i].normal_y) >= precision) ||
        (abs(a[i].normal_z - b[i].normal_z) >= precision) ||
        (abs(a[i].curvature - b[i].curvature) >= precision))
    {
      sycl::float4 expectedResult = {a[i].normal_x, a[i].normal_y, a[i].normal_z, a[i].curvature};
      sycl::float4 actualResult = {b[i].normal_x, b[i].normal_y, b[i].normal_z, b[i].curvature};

      auto it = std::find_if(mismatch_pair.begin(), mismatch_pair.end(),
          [&expectedResult, &actualResult](const std::pair<sycl::float4, sycl::float4>& element)
          {
            return ((element.first.x() == expectedResult.x()) &&
                    (element.first.y() == expectedResult.y()) &&
                    (element.first.z() == expectedResult.z()) &&
                    (element.first.w() == expectedResult.w()) &&
                    (element.second.x() == actualResult.x()) &&
                    (element.second.y() == actualResult.y()) &&
                    (element.second.z() == actualResult.z()) &&
                    (element.second.w() == actualResult.w()));
          });

      if (it == mismatch_pair.end())
      {
        mismatch_pair.push_back(std::pair<sycl::float4, sycl::float4>(expectedResult,
              actualResult));
      }
    }
  }

  if (mismatch_pair.size() > accepted_mismatch_range)
  {
    throw std::runtime_error("Moving least squares has more data mismatch compare between CPU and oneapi version");
  }
}

void test_normals_knn(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);
  auto test_points = generateRandomPointCloud(size * 0.2);
  auto query_size = test_points.size();

  int k = 1;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 1.0f) &&
          (random_input[i] < 50.0f))
      {

        k = (int)random_input[i];
        break;
      }
    }
  }

  // OneAPI
  pcl::oneapi::NormalEstimation<pcl::PointXYZ, pcl::Normal> ne_device;
  ne_device.setSearchMethod (pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr (new pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>));
  ne_device.setInputCloud(cloud.makeShared());
  ne_device.setKSearch(k);

  pcl::PointCloud<pcl::Normal> normals_oneapi;
  ne_device.compute(normals_oneapi);

  // CPU
  pcl::NormalEstimation<pcl::PointXYZ, pcl::Normal> ne;
  ne.setSearchMethod (pcl::search::KdTree<pcl::PointXYZ>::Ptr (new pcl::search::KdTree<pcl::PointXYZ>));
  ne.setInputCloud (cloud.makeShared());
  ne.setKSearch(k);

  pcl::PointCloud<pcl::Normal> normals;
  ne.compute (normals);
  compare_result(normals, normals_oneapi, 1e-02);
}

void test_normals_radius(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);
  auto test_points = generateRandomPointCloud(size * 0.2);
  auto query_size = test_points.size();

  float radius = 0.1f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.1f) &&
          (random_input[i] < 50.0f))
      {

        radius = random_input[i];
        break;
      }
    }
  }

  // OneAPI
  pcl::oneapi::NormalEstimation<pcl::PointXYZ, pcl::Normal> ne_device;
  ne_device.setSearchMethod (pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr (new pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>));
  ne_device.setInputCloud(cloud.makeShared());
  ne_device.setSearchSurface(test_points.makeShared());
  ne_device.setRadiusSearch (radius);

  pcl::PointCloud<pcl::Normal> normals_oneapi;
  ne_device.compute(normals_oneapi);

  // CPU
  pcl::NormalEstimation<pcl::PointXYZ, pcl::Normal> ne;
  ne.setSearchMethod (pcl::search::KdTree<pcl::PointXYZ>::Ptr (new pcl::search::KdTree<pcl::PointXYZ>));
  ne.setInputCloud (cloud.makeShared());
  ne.setSearchSurface(test_points.makeShared());
  ne.setRadiusSearch (radius);

  pcl::PointCloud<pcl::Normal> normals;
  ne.compute (normals);
  compare_result(normals, normals_oneapi, 1e-02);
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_normals_knn(random_input, size);

    test_normals_radius(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
