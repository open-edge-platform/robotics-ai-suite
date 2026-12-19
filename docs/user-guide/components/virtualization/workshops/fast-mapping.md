{/* Copyright (C) 2026 Intel Corporation

SPDX-License-Identifier: Apache-2.0 */}

# FastMapping Workshop

This tutorial runs [FastMapping](../../navigation/run-fastmapping-algorithm.md) in a workshop. FastMapping builds a 3D voxel map and a 2D occupancy grid from depth images. The workshop replays the recorded depth bag from `ros-${ROS_DISTRO}-bagfile-spinning` (about 12 seconds), so no camera is needed.

## Prerequisites

- A host set up as described in [Getting Started](getting-started.md).
- A local desktop session for the RViz step.

## Launch the workshop

```bash
cd src/components/fast-mapping/workshop
workshop launch fast-mapping
```

## Build a map without a display

```bash
workshop run fast-mapping bag-replay-headless
```

The action runs `fast_mapping_node` on one pass of the bag and prints the number of map updates, the voxel count and the occupancy grid size. On Jazzy it reports 172 map updates (about 30,000 voxels) and a 512 x 512 occupancy grid, with all 46 frames processed.

## View the map in RViz

```bash
workshop connect fast-mapping/robotics-ai-suite:desktop
workshop run fast-mapping bag-replay
```

RViz shows the 3D map on `/world/fused_map` and the 2D occupancy grid on `/world/map` as the bag plays. Press Ctrl+C in the terminal to stop.

## Actions

| Action | Description |
|---|---|
| `bag-replay` | The documented tutorial launch: `fast_mapping_node` (CPU), RViz (`/world/fused_map`, `/world/map`) and the bag |
| `bag-replay-headless` | The same CPU node and bag without RViz. Prints map update counts, voxel count and occupancy grid size |
| `build-spatial-gpu [src_dir]` | Builds `fast_mapping` with `-DWITH_SPATIAL_ONEAPI=ON` against `libspatial-dev` (pure GCC, no `-fsycl`) as an overlay in `~/fm_ws`, and runs `test_spatial_voxel_map` |
| `bag-replay-gpu [backend]` | Runs the `~/fm_ws` GPU node (`backend:=spatial_oneapi`) with RViz. `backend` is `auto` (default, Level Zero), `level_zero`, `opencl`, or `shared_gpu_openvino` |
| `bag-replay-gpu-headless [backend]` | Headless GPU bag replay. Prints map updates, voxel/cell counts, and `xe` GPU compute cycles |

## Optional Intel® GPU backend (`intel-spatial-oneapi`)

The packaged `ros-${ROS_DISTRO}-fast-mapping` is built with `WITH_SPATIAL_ONEAPI=OFF` (CPU Supereight octree). To run the opt-in `SpatialVoxelMap` GPU backend (`libspatial-dev` 1.0.1+ and oneAPI 2026.3 runtime), stream the `fast-mapping` source tree into the workshop and build the `~/fm_ws` overlay:

1. Copy the component source from your clone into the workshop:

   ```bash
   git -C "$(git rev-parse --show-toplevel)" archive HEAD:src/components/fast-mapping | \
     workshop exec fast-mapping -- \
     sh -c 'rm -rf ~/fast-mapping-src && mkdir ~/fast-mapping-src && tar -x -C ~/fast-mapping-src'
   ```

2. Build the GPU overlay and run its unit tests:

   ```bash
   workshop run fast-mapping build-spatial-gpu
   ```

3. Run the bag replay on the Intel® GPU (Level Zero by default, or `shared_gpu_openvino` for OpenCL coexistence with OpenVINO™):

   ```bash
   workshop run fast-mapping bag-replay-gpu-headless
   workshop run fast-mapping bag-replay-gpu-headless shared_gpu_openvino
   ```

   Or view the GPU-built map in RViz with `workshop run fast-mapping bag-replay-gpu`.

On an Intel® Core™ Ultra X7 358H processor with Intel® Arc™ B390 graphics, both Level Zero and `shared_gpu_openvino` (OpenCL) keep up with the 15 Hz bag stream with zero queued frames, use about 30M `xe` GPU compute cycles, and cut `fast_mapping_node` CPU time nearly in half (about 0.97–0.99 s vs. 1.91 s on the CPU backend). A `workshop refresh` that rebuilds the container discards `~/fm_ws`; run `build-spatial-gpu` again afterwards.

## Humble

Use `fast-mapping-humble` in every command. `bag-replay-headless` reports 165 map updates, with all 46 frames processed.

## Source

The definitions and package list are in [`src/components/fast-mapping/workshop/`](https://github.com/open-edge-platform/robotics-ai-suite/tree/main/src/components/fast-mapping/workshop).
