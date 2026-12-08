#include <cstdint>
#include <iostream>
#include <vector>
#include <random>
#include <cstring>

#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/segmentation/sac_segmentation.h>

//#include <pcl/oneapi/point_cloud.h>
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

void test_segmentation(const float *random_input, std::size_t size)
{
  auto cloud = generateRandomPointCloud(size);

  float probability = 0.95f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.8) &&
          (random_input[i] < 1))
      {

        probability = random_input[i];
        break;
      }
    }
  }

  float distanceThreshold = 0.05f;
  for (int i = 0; i < size; i++)
  {
    if (!IS_NAN(random_input[i]))
    {
      if ((random_input[i] > 0.05f) &&
          (random_input[i] < 0.5f))
      {

        distanceThreshold = random_input[i];
        break;
      }
    }
  }

  int maxIterations = 1000;

  pcl::ModelCoefficients::Ptr oneapi_coeffs (new pcl::ModelCoefficients);
  pcl::oneapi::PointIndicesDev::Ptr oneapi_inliers (new pcl::oneapi::PointIndicesDev);
  pcl::oneapi::SACSegmentation<pcl::PointXYZ> oneapi_seg;
  oneapi_seg.setOptimizeCoefficients (true);
  oneapi_seg.setModelType (pcl::SACMODEL_PLANE);
  oneapi_seg.setMethodType (pcl::SAC_RANSAC);
  oneapi_seg.setProbability(probability);
  oneapi_seg.setMaxIterations(maxIterations);
  oneapi_seg.setDistanceThreshold (distanceThreshold);
  oneapi_seg.setInputCloud (cloud.makeShared());
  oneapi_seg.segment (*oneapi_inliers, *oneapi_coeffs);
  oneapi_seg.segment(*oneapi_inliers, *oneapi_coeffs);

  //CPU PCL segmentation
  pcl::ModelCoefficients::Ptr cpu_coeffs (new pcl::ModelCoefficients);
  pcl::PointIndices::Ptr inliers (new pcl::PointIndices);
  pcl::SACSegmentation<pcl::PointXYZ> cpu_seg;
  cpu_seg.setOptimizeCoefficients (true);
  cpu_seg.setModelType (pcl::SACMODEL_PLANE);
  cpu_seg.setMethodType (pcl::SAC_RANSAC);
  cpu_seg.setProbability(probability);
  cpu_seg.setMaxIterations(maxIterations);
  cpu_seg.setDistanceThreshold (distanceThreshold);
  cpu_seg.setInputCloud (cloud.makeShared());
  cpu_seg.segment (*inliers, *cpu_coeffs);

  const float tol = 1e-0f;
  int failures = 0;

  if (abs(cpu_coeffs->values[0]/cpu_coeffs->values[3] - oneapi_coeffs->values[0]/oneapi_coeffs->values[3]) > tol)
  {
    failures++;
  }

  if (abs(cpu_coeffs->values[1]/cpu_coeffs->values[3] - oneapi_coeffs->values[1]/oneapi_coeffs->values[3]) > tol)
  {
    failures++;
  }

  if (abs(cpu_coeffs->values[2]/cpu_coeffs->values[3] - oneapi_coeffs->values[2]/oneapi_coeffs->values[3]) > tol)
  {
    failures++;
  }

  if (failures)
  {
    std::cout << "size=" << size << "\n";
    std::cout << "gpu coeffs 3=" << oneapi_coeffs->values[3] << "\n";
    std::cout << "cpu coeffs 3=" << cpu_coeffs->values[3] << "\n";
    std::cout << "oneapi coeffs=" << oneapi_coeffs->values[0]/oneapi_coeffs->values[3] << "," 
                               << oneapi_coeffs->values[1]/oneapi_coeffs->values[3] << "," 
                               << oneapi_coeffs->values[2]/oneapi_coeffs->values[3] << "\n";
    std::cout << "cpu coeffs=" << cpu_coeffs->values[0]/cpu_coeffs->values[3] << "," 
                               << cpu_coeffs->values[1]/cpu_coeffs->values[3] << "," 
                               << cpu_coeffs->values[2]/cpu_coeffs->values[3] << "\n";
    std::cout << "number of failures=" << failures << "\n";
    throw std::runtime_error("Segmentation mismatch between CPU and GPU");
  }
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_segmentation(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
