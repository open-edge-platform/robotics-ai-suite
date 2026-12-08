#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/containers/device_array.h>
#include <pcl/oneapi/features/normal_3d.h>
#include <pcl/oneapi/kdtree/kdtree_flann.h>
#include <pcl/oneapi/octree/octree.hpp>
#include <pcl/oneapi/sample_consensus/ransac.h>
#include <pcl/oneapi/sample_consensus/sac_model_plane.h>
#include <pcl/oneapi/search/kdtree.h>
#include <pcl/oneapi/segmentation/sac_segmentation.h>
#include <pcl/oneapi/surface/mls.h>
#include <pcl/oneapi/surface_omp/gp3.h>
#include <pcl/search/kdtree.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace {

using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

PointCloud::Ptr
makePlanarCloud()
{
  auto cloud = pcl::make_shared<PointCloud>();
  cloud->points = {{0.0F, 0.0F, 0.0F},
                   {1.0F, 0.0F, 0.0F},
                   {0.0F, 1.0F, 0.0F},
                   {1.0F, 1.0F, 0.0F},
                   {0.0F, 0.0F, 1.0F}};
  cloud->width = static_cast<std::uint32_t>(cloud->size());
  cloud->height = 1;
  return cloud;
}

PointCloud::Ptr
makeSearchCloud()
{
  auto cloud = pcl::make_shared<PointCloud>();
  constexpr float resolution = 0.1F;
  for (float z = -0.5F; z <= 0.5F; z += resolution)
    for (float y = -0.5F; y <= 0.5F; y += resolution)
      for (float x = -0.5F; x <= 0.5F; x += resolution)
        cloud->emplace_back(x, y, z);
  cloud->width = static_cast<std::uint32_t>(cloud->size());
  cloud->height = 1;
  return cloud;
}

bool
exerciseSearch(const PointCloud::ConstPtr& cloud, sycl::queue& queue)
{
  pcl::oneapi::KdTreeFLANN<pcl::PointXYZ> tree;
  tree.setQueue(queue);
  auto device_cloud =
      pcl::oneapi::PointCloudDev<pcl::PointXYZ>(cloud, &queue).makeShared();
  tree.setInputCloud(device_cloud);
  std::vector<int> indices(3);
  std::vector<float> distances(3);
  if (tree.nearestKSearch(cloud->front(), 3, indices, distances) != 3 ||
      &tree.getQueue() != &queue)
    return false;

  pcl::oneapi::search::KdTree<pcl::PointXYZ> search;
  search.setQueue(queue);
  search.setInputCloud(cloud);
  return search.nearestKSearch(cloud->front(), 3, indices, distances) == 3 &&
         &search.getQueue() == &queue;
}

bool
exerciseFeatures(const PointCloud::ConstPtr& cloud, sycl::queue& queue)
{
  pcl::oneapi::NormalEstimation<pcl::PointXYZ, pcl::Normal> normals;
  normals.setQueue(queue);
  normals.setInputCloud(cloud);
  normals.setSearchMethod(pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>::Ptr(
      new pcl::oneapi::KdTreeFLANN<pcl::PointXYZ>));
  normals.setKSearch(3);
  pcl::PointCloud<pcl::Normal> output;
  normals.compute(output);
  return output.size() == cloud->size() &&
         &normals.getSearchMethod()->getQueue() == &queue;
}

bool
exerciseOctree(const PointCloud::ConstPtr& cloud)
{
  pcl::oneapi::Octree::PointCloud device_cloud;
  device_cloud.upload(cloud->points);
  pcl::oneapi::Octree octree;
  octree.setCloud(device_cloud);
  octree.build();

  int index = -1;
  float distance = 0.0F;
  octree.approxNearestSearchHost(cloud->front(), index, distance);
  return index >= 0 && std::isfinite(distance);
}

bool
exerciseSampleConsensusAndSegmentation(const PointCloud::ConstPtr& cloud)
{
  auto model =
      pcl::make_shared<pcl::oneapi::SampleConsensusModelPlane<pcl::PointXYZ>>(cloud);
  pcl::oneapi::RandomSampleConsensus<pcl::PointXYZ> ransac(model, 0.01);
  ransac.setMaxIterations(100);
  if (!ransac.computeModel())
    return false;

  pcl::Indices inliers;
  ransac.getInliers(inliers);
  if (inliers.size() != 4U)
    return false;

  pcl::oneapi::SACSegmentation<pcl::PointXYZ> segmentation;
  segmentation.setModelType(pcl::oneapi::SACMODEL_PLANE);
  segmentation.setMethodType(pcl::oneapi::SAC_RANSAC);
  segmentation.setDistanceThreshold(0.01);
  segmentation.setMaxIterations(100);
  segmentation.setInputCloud(cloud);
  pcl::oneapi::PointIndicesDev segmented_inliers;
  pcl::ModelCoefficients coefficients;
  segmentation.segment(segmented_inliers, coefficients);
  return segmented_inliers.indices.size() == 4U && coefficients.values.size() == 4U;
}

bool
exerciseSurface(const PointCloud::ConstPtr& cloud)
{
  pcl::oneapi::MovingLeastSquares<pcl::PointXYZ, pcl::PointXYZ> smoothing;
  smoothing.setInputCloud(cloud);
  smoothing.setSearchRadius(2.0);
  PointCloud output;
  smoothing.process(output);
  return output.size() == cloud->size();
}

bool
exerciseSurfaceOmp()
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointNormal>>();
  for (int x = 0; x < 5; ++x)
    for (int y = 0; y < 5; ++y) {
      pcl::PointNormal point;
      point.x = static_cast<float>(x);
      point.y = static_cast<float>(y);
      point.normal_z = 1.0F;
      cloud->points.push_back(point);
    }
  cloud->width = static_cast<std::uint32_t>(cloud->size());
  cloud->height = 1;

  auto tree = pcl::make_shared<pcl::search::KdTree<pcl::PointNormal>>();
  tree->setInputCloud(cloud);
  pcl::GreedyProjectionTriangulationOMP<pcl::PointNormal> reconstruction;
  reconstruction.setInputCloud(cloud);
  reconstruction.setSearchMethod(tree);
  reconstruction.setSearchRadius(1.5);
  reconstruction.setMu(2.5);
  reconstruction.setMaximumNearestNeighbors(25);
  reconstruction.setMaximumSurfaceAngle(0.78539816339);
  reconstruction.setMinimumAngle(0.17453292519);
  reconstruction.setMaximumAngle(2.09439510239);
  reconstruction.setNormalConsistency(false);
  reconstruction.setNumberOfThreads(2);
  pcl::PolygonMesh mesh;
  reconstruction.reconstruct(mesh);
  return !mesh.polygons.empty();
}

} // namespace

int
main(int argc, char** argv)
{
  if (argc != 2)
    return 8;

  const std::string component(argv[1]);
  const auto& default_queue = pcl::oneapi::getDefaultQueue();
  sycl::queue caller_queue(default_queue.get_context(), default_queue.get_device());
  if (component == "search")
    return exerciseSearch(makeSearchCloud(), caller_queue) ? 0 : 1;
  if (component == "features")
    return exerciseFeatures(makeSearchCloud(), caller_queue) ? 0 : 2;
  if (component == "octree")
    return exerciseOctree(makeSearchCloud()) ? 0 : 3;
  if (component == "consensus")
    return exerciseSampleConsensusAndSegmentation(makePlanarCloud()) ? 0 : 4;
  if (component == "surface")
    return exerciseSurface(makeSearchCloud()) ? 0 : 5;
  if (component == "surface_omp")
    return exerciseSurfaceOmp() ? 0 : 6;
  return 8;
}