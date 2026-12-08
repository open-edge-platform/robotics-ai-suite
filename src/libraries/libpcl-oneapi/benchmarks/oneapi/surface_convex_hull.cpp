#include <pcl/io/pcd_io.h>
#include <pcl/oneapi/surface/convex_hull.h>
#include <pcl/surface/convex_hull.h>
#include <pcl/point_cloud.h>
#include <pcl/point_types.h>
#include <pcl/PolygonMesh.h>

#include <benchmark/benchmark.h>

#include <memory>
#include <stdexcept>
#include <string>

namespace {
using PointCloud = pcl::PointCloud<pcl::PointXYZ>;

void
BM_PseudoConvexHullHostFacing(benchmark::State& state,
                              const PointCloud::ConstPtr& input)
{
  pcl::oneapi::PseudoConvexHull3D hull(100000);
  pcl::oneapi::PseudoConvexHull3D::Cloud device_input;
  pcl::oneapi::PseudoConvexHull3D::Cloud device_hull;
  device_input.upload(input->points);

  hull.reconstruct(device_input, device_hull);
  auto host_hull =
      pcl::make_shared<PointCloud>(static_cast<int>(device_hull.size()), 1);
  device_hull.download(host_hull->points);
  pcl::ConvexHull<pcl::PointXYZ> host_hull_builder;
  host_hull_builder.setInputCloud(host_hull);
  pcl::PolygonMesh mesh;
  host_hull_builder.reconstruct(mesh);
  if (device_hull.empty() || mesh.polygons.empty())
    throw std::runtime_error("oneAPI pseudo-convex-hull output is invalid");

  for (auto _ : state) {
    hull.reconstruct(device_input, device_hull);
    host_hull->resize(device_hull.size());
    device_hull.download(host_hull->points);
    host_hull_builder.setInputCloud(host_hull);
    host_hull_builder.reconstruct(mesh);
    benchmark::DoNotOptimize(mesh.polygons.data());
  }
  state.SetItemsProcessed(state.iterations() * static_cast<int64_t>(input->size()));
}
} // namespace

int
main(int argc, char** argv)
{
  if (argc < 2) {
    std::cerr << "Usage: benchmark_oneapi_surface_convex_hull <input.pcd>\n";
    return 1;
  }

  auto input = pcl::make_shared<PointCloud>();
  if (pcl::io::loadPCDFile(argv[1], *input) < 0) {
    std::cerr << "Failed to load oneAPI pseudo-convex-hull benchmark input\n";
    return 1;
  }

  benchmark::RegisterBenchmark("oneapi_surface/pseudo_convex_hull_host_facing",
                               BM_PseudoConvexHullHostFacing,
                               input)
      ->Unit(benchmark::kMillisecond);
  benchmark::Initialize(&argc, argv);
  benchmark::RunSpecifiedBenchmarks();
  return 0;
}
