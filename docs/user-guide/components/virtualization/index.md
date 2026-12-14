# Virtualization

The virtualization documentation covers two ways to isolate robotics workloads on one host. KVM virtual machines get their own kernel and can run next to a real-time host. Canonical Workshop containers share the host's kernel and drivers, and give each Robotics AI Suite component its own reproducible environment.

<Grid columns="2">

<GridCard title="KVM Guide" to="/development-stack/components/virtualization/kvm_guide/">

Set up the KVM environment, launch a guest VM, and debug and manage VMs.

</GridCard>

<GridCard title="Image Build" to="/development-stack/components/virtualization/image_build/">

Build a `qcow2` ubuntu guest image.

</GridCard>

<GridCard title="KVM Robotics Configurator" to="/development-stack/components/virtualization/kvm_config_tool_guide/">

Configure host CPU topology, task groups, and VMs, and generate boot parameters, QEMU launch scripts, and libvirt XML.

</GridCard>

<GridCard title="Canonical Workshop Environments" to="/development-stack/components/virtualization/workshops/">

Run Robotics AI Suite components in containers with the host's GPU, NPU, cameras and desktop, on ROS 2 Jazzy and Humble side by side.

</GridCard>

</Grid>
