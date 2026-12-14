#include <pcl/oneapi/surface_omp/gp3.h>
#include <pcl/search/kdtree.h>
#include <pcl/point_types.h>

#include <gtest/gtest.h>

namespace {

TEST(OneAPISurfaceOMP, ReconstructsPlanarGrid)
{
  auto cloud = pcl::make_shared<pcl::PointCloud<pcl::PointNormal>>();
  for (int x = 0; x < 5; ++x) {
    for (int y = 0; y < 5; ++y) {
      pcl::PointNormal point;
      point.x = static_cast<float>(x);
      point.y = static_cast<float>(y);
      point.z = 0.0F;
      point.normal_x = 0.0F;
      point.normal_y = 0.0F;
      point.normal_z = 1.0F;
      cloud->points.push_back(point);
    }
  }
  cloud->width = static_cast<std::uint32_t>(cloud->points.size());
  cloud->height = 1;

  auto tree = pcl::make_shared<pcl::search::KdTree<pcl::PointNormal>>();
  tree->setInputCloud(cloud);

  pcl::GreedyProjectionTriangulationOMP<pcl::PointNormal> reconstruction;
  reconstruction.setInputCloud(cloud);
  reconstruction.setSearchMethod(tree);
  reconstruction.setSearchRadius(1.5);
  reconstruction.setMu(2.5);
  reconstruction.setMaximumNearestNeighbors(25);
  reconstruction.setMaximumSurfaceAngle(M_PI / 4.0);
  reconstruction.setMinimumAngle(M_PI / 18.0);
  reconstruction.setMaximumAngle(2.0 * M_PI / 3.0);
  reconstruction.setNormalConsistency(false);
  reconstruction.setNumberOfThreads(2);
  reconstruction.setBlockOverlapPercentage(0.1);
  reconstruction.setRemoveDuplicateMesh(true);

  pcl::PolygonMesh mesh;
  reconstruction.reconstruct(mesh);

  EXPECT_FALSE(mesh.polygons.empty());
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}