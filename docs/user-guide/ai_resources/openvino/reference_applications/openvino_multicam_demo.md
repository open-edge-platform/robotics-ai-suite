# Multi-Camera Object Detection Powered by OpenVINO™

This reference application showcases using one or multiple cameras to run simultaneous AI-powered vision pipelines.
It supports one to four USB or GMSL connected cameras.

Object detection and segmentation masking are run in parallel using up to four camera streams.
This application uses an OpenVINO™-optimized version of YOLOv8, available here:
[Ultralytics YOLOv8 object detection model](https://docs.ultralytics.com/).

## Prerequisites
To run this software solutions, make sure you've completed the [Getting Started](../../../platform_foundation/getting_started.md) guide to onboard your device, install the relevant packages, and setup your device drivers.

To use GMSL-enabled cameras, make sure you've followed the [GMSL Setup Guide](../../../components/sensors/cameras/gmsl/index.md).

## Source Code

The source code of this component can be found here:
[Multicamera-Demo](https://github.com/open-edge-platform/robotics-ai-suite/tree/main/src/components/multicam-demo).

## Software Installation

This reference application uses some additional software. `uv` is the preferred tool for managing the Python environment - a `uv.lock` and `pyproject.toml` are provided to quickly set it up.

### Install `uv`

```bash
curl -LsSf https://astral.sh/uv/install.sh | sh

```

### Source `uv`

```bash
source $HOME/.local/bin/env
```

## Install the reference application

The reference application is available as an additional downloadable package through `apt`.

Install with the following command:

<Tabs groupId="humble-jazzy">
<TabItem value="jazzy" label="Jazzy">

```bash
sudo apt install -y ros-jazzy-pyrealsense2-ai-demo
```

</TabItem>
<TabItem value="humble" label="Humble">

```bash
sudo apt install -y ros-humble-pyrealsense2-ai-demo
```

</TabItem>
</Tabs>

### Setup `uv` Python Virtual Environment

`uv` is recommended to manage the Python virtual environment.

<Tabs groupId="humble-jazzy">
<TabItem value="jazzy" label="Jazzy">

```bash
cd /opt/ros/jazzy/share/pyrealsense2-ai-demo
```

</TabItem>
<TabItem value="humble" label="Humble">

```bash
cd /opt/ros/humble/share/pyrealsense2-ai-demo
```

</TabItem>
</Tabs>

```bash
uv sync
```

Once the environment is prepared, you're ready to fetch the vision models. A script is provided to download, convert, and quantize the supported models:

```bash
source .venv/bin/activate
./scripts/generate_ai_models.sh
```

## Run the Reference Application

Before running the application, you need to set configure it to use the appropriate camera streams. A script called `find_cameras.sh` will scan for RGB-compatible camera streams and create a reusable config file at `.config/config_camera.json`. You can modify this file after creation to adjust model, OpenVINO™ inference device, input stream settings, and other parameters. After, you can run the demo:

<Tabs groupId="humble-jazzy">
<TabItem value="jazzy" label="Jazzy">

```bash
cd /opt/ros/jazzy/share/pyrealsense2-ai-demo
./scripts/find_cameras.sh
uv run src/pyrealsense2_ai_demo_launcher.py --config=config/config_camera.json
```

</TabItem>
<TabItem value="humble" label="Humble">

```bash
cd /opt/ros/humble/share/pyrealsense2-ai-demo
./scripts/find_cameras.sh
uv run src/pyrealsense2_ai_demo_launcher.py --config=config/config_camera.jsony
```

</TabItem>
</Tabs>

After a few seconds, you will see the camera streams overlaid with inference statistics:

![multicam_demo_SDK2.2_1](../../../components/images/pyrealsense2-ai-demo-two-camera-example.png )
