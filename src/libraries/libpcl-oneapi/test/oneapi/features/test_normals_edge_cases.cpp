#include <pcl/features/normal_3d.h>
#include <pcl/oneapi/features/normal_3d.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/search/kdtree.h>
#include <pcl/point_cloud.h>

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

namespace {
using pcl::Normal;
using pcl::PointCloud;
using pcl::PointXYZ;

PointCloud<Normal>
computeCpuNormals(const PointCloud<PointXYZ>::ConstPtr& input, int k)
{
  pcl::NormalEstimation<PointXYZ, Normal> estimator;
  estimator.setInputCloud(input);
  estimator.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  estimator.setKSearch(k);

  PointCloud<Normal> output;
  estimator.compute(output);
  return output;
}

PointCloud<Normal>
computeOneApiNormals(const PointCloud<PointXYZ>::ConstPtr& input, int k)
{
  pcl::oneapi::NormalEstimation<PointXYZ, Normal> estimator;
  estimator.setInputCloud(input);
  estimator.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  estimator.setKSearch(k);

  PointCloud<Normal> output;
  estimator.compute(output);
  return output;
}

PointCloud<Normal>
computeCpuNormals(const PointCloud<PointXYZ>::ConstPtr& input, float radius)
{
  pcl::NormalEstimation<PointXYZ, Normal> estimator;
  estimator.setInputCloud(input);
  estimator.setSearchMethod(
      pcl::search::KdTree<PointXYZ>::Ptr(new pcl::search::KdTree<PointXYZ>));
  estimator.setRadiusSearch(radius);

  PointCloud<Normal> output;
  estimator.compute(output);
  return output;
}

PointCloud<Normal>
computeOneApiNormals(const PointCloud<PointXYZ>::ConstPtr& input, float radius)
{
  pcl::oneapi::NormalEstimation<PointXYZ, Normal> estimator;
  estimator.setInputCloud(input);
  estimator.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  estimator.setRadiusSearch(radius);

  PointCloud<Normal> output;
  estimator.compute(output);
  return output;
}

bool
hasInvalidNormal(const Normal& normal)
{
  return std::isnan(normal.normal_x) || std::isnan(normal.normal_y) ||
         std::isnan(normal.normal_z) || std::isnan(normal.curvature);
}

PointCloud<PointXYZ>::Ptr
makePlanarCloud()
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{-1.0F, -1.0F, 0.0F});
  input->push_back(PointXYZ{1.0F, -1.0F, 0.0F});
  input->push_back(PointXYZ{-1.0F, 1.0F, 0.0F});
  input->push_back(PointXYZ{1.0F, 1.0F, 0.0F});
  input->push_back(PointXYZ{0.0F, 0.0F, 0.0F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->height = 1;
  return input;
}

void
expectMatchingValidity(const PointCloud<Normal>& cpu_output,
                       const PointCloud<Normal>& oneapi_output)
{
  ASSERT_EQ(oneapi_output.size(), cpu_output.size());
  for (std::size_t index = 0; index < cpu_output.size(); ++index)
    EXPECT_EQ(hasInvalidNormal(oneapi_output[index]),
              hasInvalidNormal(cpu_output[index]))
        << "at index " << index;
}
} // namespace

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, EmptyInput)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);

  const auto cpu_output = computeCpuNormals(input, 32);
  const auto oneapi_output = computeOneApiNormals(input, 32);

  EXPECT_TRUE(cpu_output.empty());
  EXPECT_TRUE(oneapi_output.empty());
}

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, SinglePointWithOversizedK)
{
  const auto input = PointCloud<PointXYZ>::Ptr(new PointCloud<PointXYZ>);
  input->push_back(PointXYZ{0.0F, 0.0F, 0.0F});
  input->width = 1;
  input->height = 1;

  PointCloud<Normal> cpu_output;
  ASSERT_NO_THROW(cpu_output = computeCpuNormals(input, 32));

  PointCloud<Normal> oneapi_output;
  ASSERT_NO_THROW(oneapi_output = computeOneApiNormals(input, 32));

  ASSERT_EQ(cpu_output.size(), 1U);
  ASSERT_EQ(oneapi_output.size(), cpu_output.size());
  EXPECT_EQ(hasInvalidNormal(oneapi_output.front()),
            hasInvalidNormal(cpu_output.front()));
}

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, RadiusNeighborhood)
{
  const auto input = makePlanarCloud();

  const auto cpu_output = computeCpuNormals(input, 3.0F);
  const auto oneapi_output = computeOneApiNormals(input, 3.0F);

  expectMatchingValidity(cpu_output, oneapi_output);
}

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, RadiusTooSmallForNeighborhood)
{
  const auto input = makePlanarCloud();

  const auto cpu_output = computeCpuNormals(input, 0.01F);
  const auto oneapi_output = computeOneApiNormals(input, 0.01F);

  expectMatchingValidity(cpu_output, oneapi_output);
}

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, NonFiniteInput)
{
  const auto input = makePlanarCloud();
  input->push_back(PointXYZ{std::numeric_limits<float>::quiet_NaN(), 0.0F, 0.0F});
  input->width = static_cast<std::uint32_t>(input->size());
  input->is_dense = false;

  const auto cpu_output = computeCpuNormals(input, 3.0F);
  const auto oneapi_output = computeOneApiNormals(input, 3.0F);

  expectMatchingValidity(cpu_output, oneapi_output);
}

TEST(PCL_FeaturesOneAPI_NormalEstimationEdgeCases, UsesCallerOwnedQueue)
{
  const auto input = makePlanarCloud();
  auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());

  pcl::oneapi::NormalEstimation<PointXYZ, Normal> estimator;
  estimator.setQueue(caller_queue);
  estimator.setInputCloud(input);
  estimator.setSearchMethod(
      pcl::oneapi::KdTreeFLANN<PointXYZ>::Ptr(new pcl::oneapi::KdTreeFLANN<PointXYZ>));
  estimator.setKSearch(3);

  PointCloud<Normal> output;
  ASSERT_NO_THROW(estimator.compute(output));
  caller_queue.wait();

  EXPECT_EQ(&estimator.getQueue(), &caller_queue);
  EXPECT_EQ(&estimator.getSearchMethod()->getQueue(), &caller_queue);
  EXPECT_EQ(output.size(), input->size());
}

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}