---
description: "Sensor Bridge connects heterogeneous sensors to Intel compute using an Altera Agilex 5E FPGA, 10 GbE Ethernet, IEEE 1588 PTP, and Intel Sensor SDK."
keywords: ["Sensor Bridge","Altera Agilex 5E FPGA","Sensor SDK","Physical AI","IEEE 1588 PTP","10 GbE","ROS 2","OpenVINO","sensor fusion"]
---

# Sensor Bridge

**Sensor-over-Ethernet for Physical AI. Offload sensor aggregation and pre-processing to the FPGA, and free your Intel compute for critical control and AI.**

Sensor Bridge gives robotics, humanoid, industrial and other real-time systems a common way to connect cameras, 2D/3D LiDAR, radar, IMUs and other sensors to Intel compute. An Altera Agilex™ 5E FPGA handles sensor-facing I/O, aggregation, pre-processing and timestamping close to capture. A standard high-speed Ethernet link carries the data to the host, where the Intel Sensor SDK provides one consistent software interface for sensor control and sensor data. Because the host no longer spends cycles on sensor handling, the main compute stays free for critical control and AI. You can evolve sensor configurations and FPGA implementations without redesigning the compute platform or fragmenting your host software stack.

**Get started:** [Connect with an Intel Expert](https://builders.intel.com/ecosystem-engagement/solution-hub/contact-us)

## Key Benefits

- **Offload the main compute:** Sensor aggregation and pre-processing, including ISP for cameras, run on the FPGA. CPU, GPU and NPU cycles go to real-time control and AI inference.
- **Decouple sensors from compute:** Sensor-specific I/O stays on the FPGA. The host architecture and application stack stay stable as sensor configurations change.
- **Scale across heterogeneous sensors:** Support cameras, LiDAR, radar, IMUs and more through extensible FPGA and Sensor SDK interfaces.
- **Synchronize multi-sensor workloads:** FPGA hardware capture timestamps and IEEE 1588 PTP time alignment keep streams in step for perception and sensor fusion.
- **Standard Ethernet, no special NIC:** Standard high-speed Ethernet and optimized host data paths move data efficiently without RDMA NIC capabilities.
- **One SDK for control and data:** The Intel Sensor SDK configures the bridge and delivers sensor streams with their identity and capture timestamps. Host interfaces stay consistent across bridge designs, so your software investment carries forward.
- **Accelerate enablement:** Reference drivers, ROS 2 integration, examples and aligned Intel-Altera releases shorten bring-up.

## How It Works

1. **Connect:** Sensors attach to the Altera Agilex 5E FPGA through their native interfaces, such as MIPI for cameras and Ethernet for 3D LiDAR and IMU.
2. **Aggregate and pre-process:** The FPGA combines heterogeneous streams, applies configurable processing such as ISP, and timestamps data at capture.
3. **Transport:** Synchronized data moves to the Intel host over standard 10 GbE.
4. **Control and consume with the Sensor SDK:** The SDK handles two things:
   - **Control:** It configures and manages the bridge.
   - **Data:** It receives the streams and keeps each sensor's identity and capture timestamps.

Applications can use the streams directly, publish them to ROS 2, or run inference on CPU, GPU or NPU with OpenVINO.

## Architecture

Sensor Bridge provides one end-to-end control and data path from heterogeneous sensors to Physical AI applications on Intel compute.

<figure>
<img src={require("./images/sensor_bridge_architecture.svg").default} alt="Sensor Bridge end-to-end architecture" />
<figcaption>Sensor Bridge architecture connecting heterogeneous sensors to Intel compute over standard Ethernet.</figcaption>
</figure>

Altera FPGA technology provides flexible sensor-side aggregation, timing and processing. Intel provides the compute, Ethernet, host software, AI acceleration and application integration. Together they form an extensible Physical AI sensor infrastructure that evolves with new sensors, FPGA implementations and workloads, with a consistent developer experience.

## Validated Hardware

Sensor Bridge has been validated on the following hardware configuration, chosen to meet the 10 GbE network bandwidth requirements for high-throughput, multi-sensor streaming between the FPGA bridge and the Intel host:

- **Host Compute Platform:** [Innodisk × Intel® Core™ Ultra Series 3 Reference Kit for Edge AI](https://www.innodisk.com/en/blog/intel-core-ultra-series3-reference-kit) — an integrated, ready-to-deploy edge AI computing platform providing CPU, GPU, and NPU compute for real-time control and AI inference.
- **FPGA Bridge:** [Terasic Comet A65 SOM (Altera Agilex™ 5 E-Series)](https://www.terasic.com.tw/cgi-bin/page/archive.pl?Language=English&CategoryNo=123&No=1339&PartNo=2#heading) — built on the A5ED065BB32AE4SR0 (Agilex™ 5 E-Series Device Group B) FPGA with high-speed transceivers and rich sensor I/O (102 HVIO, 143 HSIO, 48 HPSIO, 24 transceivers) in a compact 75 mm × 75 mm module.
- **10 GbE Network Adapter:** [Intel® Ethernet Network Adapter E610-XT2](https://www.intel.com/content/www/us/en/products/sku/237052/intel-ethernet-network-adapter-e610xt2/specifications.html) — dual-port 10 GbE Ethernet NIC providing the high-bandwidth standard Ethernet link required to ingest aggregated sensor streams on the host.
