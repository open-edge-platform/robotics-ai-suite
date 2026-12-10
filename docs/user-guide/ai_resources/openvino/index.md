# OpenVINO

[OpenVINO](https://docs.openvino.ai/) is the primary toolkit for optimizing and
deploying deep-learning inference in Robotics AI Suite applications. It supports
models from common frameworks and can target available Intel compute devices.

Use the current [OpenVINO installation documentation](https://docs.openvino.ai/canonical/get-started/install-openvino.html) for the selected environment.

## Software Solutions

OpenVINO software solutions cover object detection, segmentation, and
RealSense camera workflows.

<Grid columns="2">

<GridCard title="Semantic Segmentation with RealSense" to="/development-stack/ai_resources/openvino/reference_applications/segmentation_realsense_tutorial/">

Run semantic segmentation on RealSense image data using OpenVINO inference.

</GridCard>

<GridCard title="Object Detection" to="/development-stack/ai_resources/openvino/reference_applications/object_detection_tutorial/">

Deploy object-detection workloads with ROS 2 camera inputs and OpenVINO acceleration.

</GridCard>

<GridCard title="OpenVINO Multi-Camera Demo" to="/development-stack/ai_resources/openvino/reference_applications/openvino_multicam_demo/">

Process multiple camera streams in a single OpenVINO-powered demo pipeline.

</GridCard>

<GridCard title="YOLOv8 with OpenVINO" to="/development-stack/ai_resources/openvino/reference_applications/yolov8_openvino_tutorial/">

Use a YOLOv8 model with OpenVINO for accelerated object detection on robotics systems.

</GridCard>

<GridCard title="YOLO26 with OpenVINO" to="/development-stack/ai_resources/openvino/reference_applications/yolo26_openvino_tutorial/">

Run YOLO26 detection, segmentation, pose, and depth pipelines with the ROS 2 OpenVINO toolkit.

</GridCard>

<GridCard title="OpenVINO Supported Models" to="/development-stack/ai_resources/openvino/models/">

Optimize and deploy perception, manipulation, and vision-language-action models with OpenVINO.

</GridCard>

<GridCard title="Pi0.5 Model Optimization" to="/development-stack/ai_resources/openvino/pi05-optimization/">

Convert, compress, benchmark, and validate the Pi0.5 vision-language-action model.

</GridCard>

</Grid>

## Additional Guidance

- [OpenVINO Supported Models](models/index.md) includes reusable perception,
  manipulation, and foundation-model guidance. The workflows require the
    [platform getting-started guide](../../platform_foundation/getting_started.md)
    when used with the Humanoid Toolkit.

## Benchmarking

Use the upstream [OpenVINO Benchmark Tool](https://docs.openvino.ai/canonical/get-started/learn-openvino/openvino-samples/benchmark-tool.html)
to estimate deep-learning inference throughput and latency on supported Intel®
devices. Install OpenVINO and its samples with the [OpenVINO sample guidance](https://docs.openvino.ai/canonical/get-started/learn-openvino/openvino-samples/get-started-demos.html)
before benchmarking.

Use the same OpenVINO version to convert a model and to run inference unless the
model's documentation explicitly supports a different compatibility path.
