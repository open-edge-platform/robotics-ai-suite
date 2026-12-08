#include <cstdint>
#include <iostream>
#include <vector>
#include <random>
#include <cstring>

#include <pcl/oneapi/surface/mls.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>

#include <pcl/surface/mls.h>
#include <pcl/search/kdtree.h>
//#include <pcl/oneapi/point_cloud.h>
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

void compare_result(pcl::PointCloud<pcl::PointNormal>& a, pcl::PointCloud<pcl::PointNormal>& b,
    float radius, float precision)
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
#ifdef DEBUG_MLS
      if (abs(a[i].normal_x - b[i].normal_x) >= precision)
      {
        std::cout << "Failed for x at i= " << i << " with radius=" << radius
          << " Expected result=" << a[i].normal_x  << " Actual result=" << b[i].normal_x << "\n";
      }

      if (abs(a[i].normal_y - b[i].normal_y) >= precision)
      {
        std::cout << "Failed for y at i= " << i << " with radius=" << radius
          << " Expected result=" << a[i].normal_y  << " Actual result=" << b[i].normal_y << "\n";
      }

      if (abs(a[i].normal_z - b[i].normal_z) >= precision)
      {
        std::cout << "Failed for z at i= " << i << " with radius=" << radius
          << " Expected result=" << a[i].normal_z  << " Actual result=" << b[i].normal_z << "\n";
      }

      if (abs(a[i].curvature - b[i].curvature) >= precision)
      {
        std::cout << "Failed for curvature at i= " << i << " with radius=" << radius
          << " Expected result=" << a[i].curvature  << " Actual result=" << b[i].curvature << "\n";
      }
#endif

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

void test_moving_least_squares(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);
  auto test_points = generateRandomPointCloud(size * 0.2);
  auto query_size = test_points.size();

  float radius = 0.1f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.1) &&
          (random_input[i] < 10.f))
      {

        radius = random_input[i];
        break;
      }
    }
  }

  int polynomial_order = 2;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 2.0f) &&
          (random_input[i] < 5.0f))
      {

        polynomial_order = (int)random_input[i];
        break;
      }
    }
  }

  pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls_oneapi;
  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr tree_oneapi (new pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>);

  mls_oneapi.setComputeNormals (true);
  mls_oneapi.setInputCloud (cloud.makeShared());
  mls_oneapi.setSearchMethod (tree_oneapi);
  mls_oneapi.setProjectionMethod(pcl::oneapi::MLSResult::NONE);
  mls_oneapi.setPolynomialOrder (polynomial_order);
  mls_oneapi.setSearchRadius (radius);

  pcl::PointCloud<pcl::PointNormal> mls_points_oneapi;
  mls_oneapi.process (mls_points_oneapi);

  pcl::MovingLeastSquares<pcl::PointXYZ, pcl::PointNormal> mls;
  pcl::search::KdTree<pcl::PointXYZ>::Ptr tree (new pcl::search::KdTree<pcl::PointXYZ>);

  mls.setComputeNormals (true);
  mls.setInputCloud (cloud.makeShared());
  mls.setSearchMethod (tree);
  mls.setProjectionMethod(pcl::MLSResult::NONE);
  mls.setPolynomialOrder (polynomial_order);
  mls.setSearchRadius (radius);

  pcl::PointCloud<pcl::PointNormal> mls_points;
  mls.process (mls_points);

  compare_result(mls_points, mls_points_oneapi, radius, 1e-02);
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_moving_least_squares(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
