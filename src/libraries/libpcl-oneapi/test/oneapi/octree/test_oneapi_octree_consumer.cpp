#include <pcl/oneapi/common/sycl_queue.h>
#include <pcl/oneapi/octree/octree.hpp>

#include <gtest/gtest.h>

#include <vector>

namespace {

TEST(OneAPIOctree, DefaultQueueNeighborAllocationAndRadiusSearch)
{
  auto& queue = pcl::oneapi::getDefaultQueue();
  pcl::oneapi::NeighborIndices constructed(1, 4);
  EXPECT_EQ(&constructed.data.getQueue(), &queue);
  EXPECT_EQ(&constructed.sizes.getQueue(), &queue);

  const std::vector<pcl::PointXYZ> points{
      {0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F}, {0.0F, 0.0F, 1.0F}};
  pcl::oneapi::Octree::PointCloud cloud;
  cloud.upload(points);

  pcl::oneapi::Octree octree;
  octree.setCloud(cloud);
  octree.build();

  pcl::oneapi::Octree::Queries queries;
  queries.upload(points.data(), 1);
  pcl::oneapi::NeighborIndices results;
  octree.radiusSearch(queries, 0.25F, 4, results);

  std::vector<int> sizes;
  std::vector<int> indices;
  results.sizes.download(sizes);
  results.data.download(indices);

  ASSERT_EQ(sizes.size(), 1U);
  EXPECT_EQ(sizes[0], 1);
  ASSERT_FALSE(indices.empty());
  EXPECT_EQ(indices[0], 0);
  EXPECT_EQ(&results.data.getQueue(), &queue);
  EXPECT_EQ(&results.sizes.getQueue(), &queue);
}

} // namespace

int
main(int argc, char** argv)
{
  testing::InitGoogleTest(&argc, argv);
  return RUN_ALL_TESTS();
}