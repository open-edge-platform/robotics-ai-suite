# Sensors & Perception

Sensors and accelerated perception libraries provide your robotics solution with real-world spatial awareness, powering mapping, navigation, and manipulation. This documentation covers camera and LiDAR bring-up alongside hardware-accelerated point cloud and feature-extraction components.

<Grid columns="2">

<GridCard title="GMSL Cameras" to="/development-stack/components/sensors/cameras/gmsl/">

Connect and stream uncompressed video and volumetric depth for computer vision and manipulation.

</GridCard>

<GridCard title="USB Cameras" to="/development-stack/components/sensors/cameras/usb/">

Configure and use without requiring specialized software to provide vision for perception use cases.

</GridCard>

<GridCard title="LiDAR" to="/development-stack/components/sensors/lidar/">

Bring up 3D point clouds for mapping and obstacle avoidance.

</GridCard>

<GridCard title="Sensor Bridge" to="/development-stack/components/sensors/sensor-bridge/">

Connect heterogeneous sensors to Intel compute with an FPGA, such as the Altera Agilex 5E FPGA, 10 GbE Ethernet, and Intel Sensor SDK.

</GridCard>

</Grid>

## Perception & Point Cloud Solutions

Use these applications and Intel-accelerated libraries to validate RealSense cameras, process 3D point clouds, and extract visual features on Intel CPUs and GPUs.

<Grid columns="2">

<GridCard title="RealSense Camera with ROS 2" to="/development-stack/components/sensors/reference_applications/realsense-ros2/">

Validate camera streaming and integration with ROS 2 for robotics vision workloads.

</GridCard>

<GridCard title="3D Pointcloud Groundfloor Segmentation" to="/development-stack/components/sensors/reference_applications/pointcloud-groundfloor-segmentation/">

Process 3D point cloud data to segment ground surfaces and detect traversable regions.

</GridCard>

<GridCard title="PCL oneAPI Component" to="/development-stack/components/sensors/libpcl-oneapi/">

Accelerate point cloud filtering, features, segmentation, and registration on Intel GPUs.

</GridCard>

<GridCard title="FLANN oneAPI Component" to="/development-stack/components/sensors/libflann-oneapi/">

Accelerate 3D KD-Tree nearest-neighbor and radius spatial indexing with Intel oneAPI and SYCL.

</GridCard>

<GridCard title="GPU ORB Extractor" to="/development-stack/components/sensors/orb-extractor/">

Extract Visual SLAM keypoints and descriptors with Intel GPU acceleration.

</GridCard>

<GridCard title="GPU SIFT Extractor" to="/development-stack/components/sensors/sift-extractor/">

Extract float L2 SIFT keypoints and descriptors with GPU acceleration.

</GridCard>

</Grid>
