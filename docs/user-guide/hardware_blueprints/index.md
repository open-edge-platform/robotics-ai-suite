# Blueprints

A blueprint is a validated stack you can replicate. Start with the parts list, follow
the steps, and end with the same working robot.

<Grid columns="3">

<GridCard title="Stationary Robot" to="/development-stack/hardware_blueprints/stationary_arm/" imgTop={require("./images/arm.svg").default}>

A stationary arm picks up an object using a depth camera and a trained policy.

</GridCard>

<GridCard title="Autonomous Mobile Robot" to="/development-stack/hardware_blueprints/amr/" imgTop={require("./images/amr.svg").default}>

SLAM-based mapping and autonomous navigation on a mobile robot using Nav2, FastMapping, and the ITS Path Planner.

</GridCard>

<GridCard title="Humanoid Robot" to="/development-stack/hardware_blueprints/humanoid/" imgTop={require("./images/humanoid.svg").default}>

Collect teleoperation data, train an ACT policy, convert it with OpenVINO™, and run inference on-device.

</GridCard>

</Grid>

## Operating System & Hardware Requirements

Before deploying a blueprint, ensure your system meets the platform and middleware specifications and is configured with the required drivers, real-time kernel optimizations, and base software packages.

<Grid columns="2">

<GridCard title="System Requirements" to="/development-stack/platform_foundation/system_requirements/">

Review supported Intel® Core™ and Core™ Ultra processors, validated Ubuntu OS distributions, supported [development kits](../platform_foundation/development_kits/index.md), and baseline hardware specifications.

</GridCard>

<GridCard title="Getting Started" to="/development-stack/platform_foundation/getting_started/">

Follow step-by-step or express installation guides to configure drivers, platform packages, and the ROS 2 environment on your target hardware.

</GridCard>

</Grid>
