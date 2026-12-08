#include <cstdint>
#include <iostream>
#include <vector>
#include <random>
#include <cstring>

#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/oneapi/sample_consensus/ransac.h>

#include <pcl/sample_consensus/sac_model_plane.h>
#include <pcl/sample_consensus/ransac.h>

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

void test_sample_consensus(const float *random_input, std::size_t size)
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

  pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ>::Ptr oneapi_model (new pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ> (cloud.makeShared()));
  pcl::oneapi::RandomSampleConsensus<pcl::PointXYZ> oneapi_sac (oneapi_model);
  oneapi_sac.setProbability (probability);
  oneapi_sac.setMaxIterations (maxIterations);
  oneapi_sac.setDistanceThreshold (distanceThreshold);
  bool result = oneapi_sac.computeModel ();

  Eigen::VectorXf oneapi_coeffs;
  oneapi_sac.getModelCoefficients (oneapi_coeffs);

  // PCL CPU
  pcl::SampleConsensusModelPlane<pcl::PointXYZ>::Ptr cpu_model (new pcl::SampleConsensusModelPlane<pcl::PointXYZ> (cloud.makeShared()));
  pcl::RandomSampleConsensus<pcl::PointXYZ> cpu_sac (cpu_model);
  cpu_sac.setProbability (probability);
  cpu_sac.setMaxIterations (maxIterations);
  cpu_sac.setDistanceThreshold (distanceThreshold);
  result = cpu_sac.computeModel ();

  Eigen::VectorXf cpu_coeffs;
  cpu_sac.getModelCoefficients (cpu_coeffs);

  const float tol = 1e-0f;
  int failures = 0;

  if (abs(cpu_coeffs[0]/cpu_coeffs[3] - oneapi_coeffs[0]/oneapi_coeffs[3]) > tol)
  {
    failures++;
  }

  if (abs(cpu_coeffs[1]/cpu_coeffs[3] - oneapi_coeffs[1]/oneapi_coeffs[3]) > tol)
  {
    failures++;
  }

  if (abs(cpu_coeffs[2]/cpu_coeffs[3] - oneapi_coeffs[2]/oneapi_coeffs[3]) > tol)
  {
    failures++;
  }

  if (failures)
  {
    std::cout << "size of input=" << size << "\n";
    std::cout << "number of failures=" << failures << "\n";
    std::cout << "distance threshold=" << distanceThreshold << "\n";
    std::cout << "probability=" << probability << "\n";
    std::cout << "gpu coeffs=" << oneapi_coeffs[0]/oneapi_coeffs[3] << ","
                               << oneapi_coeffs[1]/oneapi_coeffs[3] << ","
                               << oneapi_coeffs[2]/oneapi_coeffs[3] << "\n";
    std::cout << "cpu coeffs=" << cpu_coeffs[0]/cpu_coeffs[3] << ","
                               << cpu_coeffs[1]/cpu_coeffs[3] << ","
                               << cpu_coeffs[2]/cpu_coeffs[3] << "\n";
    throw std::runtime_error("Sample Consensus mismatch between CPU and GPU");
  }
}


extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, std::size_t size)
{
  if (size > 300)
  {
    const float *random_input = reinterpret_cast<const float *>(data);

    test_sample_consensus(random_input, size);

    return 0;
  }
  else
  {
    return -1;
  }
}
