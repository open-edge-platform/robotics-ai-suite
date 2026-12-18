<!--
Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0
-->

# fast-mapping

[FastMapping](https://developer.robotics.intel.com/development-stack/components/optimized_solutions/run-fastmapping-algorithm/index.html) builds a 3D voxel map and a 2D occupancy grid from depth images. The workshop replays the recorded bag shipped in `ros-${ROS_DISTRO}-bagfile-spinning` (about 12 s), so no camera is needed.

- Definitions: [fast-mapping.yaml](.workshop/fast-mapping.yaml) (Jazzy), [fast-mapping-humble.yaml](.workshop/fast-mapping-humble.yaml) (Humble)
- Packages: [apt-packages.txt](apt-packages.txt)

## Get started with Workshop

Requires the [prerequisites](../../../workshops/docs/getting-started.md#prerequisites).

```bash
cd src/components/fast-mapping/workshop
workshop launch fast-mapping                # or fast-mapping-humble
workshop run fast-mapping bag-replay-headless
workshop connect fast-mapping/robotics-ai-suite:desktop
workshop run fast-mapping bag-replay        # with RViz
```

## Actions

| Action | Description |
|---|---|
| `bag-replay` | Documented tutorial launch: `fast_mapping_node` (CPU), RViz2 (`/world/fused_map`, `/world/map`) and the bag |
| `bag-replay-headless` | The same CPU node and bag without RViz. Prints map update counts, voxel count and occupancy grid size |
| `build-spatial-gpu [src_dir]` | Builds `fast_mapping` with `-DWITH_SPATIAL_ONEAPI=ON` against `libspatial-dev` (pure GCC, no `-fsycl`) in `~/fm_ws` and runs `test_spatial_voxel_map` |
| `bag-replay-gpu [backend]` | Runs the `~/fm_ws` GPU node (`backend:=spatial_oneapi`) with RViz2. `backend` is `auto` (default, Level Zero), `level_zero`, `opencl`, or `shared_gpu_openvino` |
| `bag-replay-gpu-headless [backend]` | Headless GPU bag replay; prints map updates, occupied/known cell counts, and `xe` GPU compute cycles |

## Optional Intel GPU backend (`intel-spatial-oneapi`)

The packaged `ros-${ROS_DISTRO}-fast-mapping` builds with `WITH_SPATIAL_ONEAPI=OFF` (CPU octree). To test the opt-in `SpatialVoxelMap` GPU backend (`libspatial-dev` 1.0.1+ and oneAPI 2026.3 runtime), stream the `fast-mapping` source tree into the workshop and build the overlay:

```bash
git -C "$(git rev-parse --show-toplevel)" archive HEAD:src/components/fast-mapping | workshop exec fast-mapping -- \
  sh -c 'rm -rf ~/fast-mapping-src && mkdir ~/fast-mapping-src && tar -x -C ~/fast-mapping-src'
workshop run fast-mapping build-spatial-gpu
workshop run fast-mapping bag-replay-gpu-headless                      # Level Zero (default)
workshop run fast-mapping bag-replay-gpu-headless shared_gpu_openvino  # OpenCL (OpenVINO coexistence)
```

A `workshop refresh` that rebuilds the container discards `~/fm_ws`; re-run `build-spatial-gpu` afterwards.

## Results

On Panther Lake (Core Ultra X7 358H, Arc B390):

| Distro / Backend | Map output | Node CPU time | GPU (`xe` CCS cycles) |
|---|---|---|---|
| Jazzy (`backend:=cpu`) | 165 updates (~28k voxels), 512x512 grid (2,375 occupied / 16,966 known) | 1.91 s | 0 |
| Jazzy (`spatial_oneapi`, Level Zero) | 155 updates (~23k voxels), 512x512 grid (2,317 occupied / 7,542 known) | 0.99 s | ~30.8M |
| Jazzy (`spatial_oneapi`, `shared_gpu_openvino` OpenCL) | 156 updates (~23k voxels), 512x512 grid (2,257 occupied / 7,381 known) | 0.97 s | ~30.3M |
| Humble (`backend:=cpu`) | 165 map updates, all 46 frames | - | 0 |
