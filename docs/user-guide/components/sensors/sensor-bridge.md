```{eval-rst}
.. meta::
   :description: Intel-Altera Sensor Bridge connects heterogeneous sensors to Intel compute using an Altera Agilex 5E FPGA, 10 GbE Ethernet, IEEE 1588 PTP, and Intel SensorSDK.
   :keywords: Intel-Altera Sensor Bridge, Altera Agilex 5E FPGA, SensorSDK, Physical AI, IEEE 1588 PTP, 10 GbE, ROS 2, sensor fusion
```

# Intel-Altera Sensor Bridge

**Connect heterogeneous sensors to Intel compute with a reusable Physical AI architecture**

Intel-Altera Sensor Bridge decouples sensor choice and placement from the host compute architecture. It gives robotics, humanoid, industrial, and other real-time systems a common way to connect cameras, 2D/3D LiDAR, IMUs, and other sensors to Intel compute, while preserving the synchronization, low-latency data movement, and configurability required for perception and sensor fusion.

Built on an Altera Agilex 5E FPGA, standard high-speed Ethernet, and Intel SensorSDK, the Sensor Bridge keeps sensor-specific I/O and processing close to capture while providing a consistent host-side software abstraction. Customers can evolve sensor configurations and FPGA implementations without redesigning the compute platform or fragmenting the host software stack.

## Key Benefits

- **Decouple sensors from compute:** Handle sensor-facing I/O on the FPGA while keeping the host architecture and application stack stable as sensor configurations evolve.
- **Scale across heterogeneous sensors:** Support cameras, LiDAR, IMUs, and additional sensor classes through extensible FPGA and SensorSDK interfaces.
- **Synchronize multi-sensor workloads:** Combine FPGA hardware capture timestamps with IEEE 1588 PTP time alignment for perception and sensor-fusion pipelines.
- **Move data efficiently:** Use standard high-speed Ethernet and optimized Linux data paths to reduce unnecessary copies without requiring RDMA NIC capabilities.
- **Reuse software across implementations:** Keep host interfaces FPGA-agnostic so SensorSDK and application investments can scale across bridge designs.
- **Accelerate customer enablement:** Use reference drivers, control paths, ROS 2 integration, examples, and aligned Intel-Altera release artifacts instead of building every integration from scratch.

## How It Works

Sensors connect to the Altera Agilex 5E FPGA through their native interfaces. The FPGA adapts and aggregates heterogeneous streams, performs configurable processing, and timestamps data close to capture. Reference connectivity includes MIPI and GMSL cameras, UART-connected 2D LiDAR, and Ethernet-connected 3D LiDAR and IMU, with FPGA-based image-signal processing available for camera streams.

Sensor data moves between the bridge and Intel compute over standard 10 GbE. IEEE 1588 PTP establishes a common time base between FPGA and host, while FPGA hardware timestamping preserves capture timing across streams.

Intel SensorSDK configures the bridge, receives network traffic through Intel Ethernet, reconstructs frames, and preserves sensor identity and capture timestamps. Applications can consume synchronized streams directly, publish them into ROS 2 through the Generic ROS Bridge, or feed them into Intel-accelerated processing using technologies such as oneVPL, OpenVINO, and integrated GPU compute.

The architecture supports efficient low-copy/zero-copy data movement using standard Ethernet and Linux networking mechanisms, helping move sensor data toward CPU/GPU processing without requiring RDMA NIC capabilities.

## Architecture

Intel-Altera Sensor Bridge provides a common end-to-end data and control path from heterogeneous sensors to Physical AI applications running on Intel compute.

:::{figure} images/sensor_bridge_architecture.png
:alt: Intel-Altera Sensor Bridge end-to-end architecture

Intel Sensor Bridge architecture connecting heterogeneous sensors to Intel compute over standard Ethernet.
:::

Altera FPGA technology provides flexible sensor-side aggregation, timing, and processing. Intel provides the compute, Ethernet, host software abstraction, AI acceleration, and application integration. Together, these layers create an extensible Physical AI sensor infrastructure that can evolve with new sensors, FPGA implementations, and workloads while preserving a consistent developer experience.
