import FragmentConfigurations1 from "../getting_started/fragment_configurations.md";

# Development Kits

A development kit is a ready-to-use hardware platform that pairs an Intel processor
with a carrier card and the I/O, sensor, and connectivity interfaces needed to
prototype and validate robotics workloads. Each kit is documented with its setup
steps, supported operating systems, and interface configuration so you can bring up
the hardware and start development quickly.

:::note
[![Partnership](../images/partnership.svg)](https://builders.intel.com/ecosystem-engagement/solution-hub/edge-ai-catalog/partner-spotlight?type=system)
For production grade systems, explore a [catalog of systems offered by our partners](https://builders.intel.com/ecosystem-engagement/solution-hub/edge-ai-catalog/partner-spotlight?type=system).
:::

Select a picture to open the kit's setup and configuration guide or its partner
product page. The kits with local setup guides have been tested with the Robotics
AI Suite; partner listings do not imply validation.

<Grid columns="4">

<GridCard to="/development-stack/platform_foundation/development_kits/robinson-bay/" imgTop={require("../images/aaeon-cexd-intrbl.png").default} textAlign="center" className="development-kit-card">

**AAEON CEXD-INTRBL**
<br /><small>Intel® Core™ Ultra Processors</small>

</GridCard>

<GridCard to="/development-stack/platform_foundation/development_kits/up-nexus-wcl-edge/" imgTop={require("../images/aaeon-up-nexus-wcl-edge.png").default} textAlign="center" className="development-kit-card">

**AAEON UP Nexus WCL Edge**
<br /><small>Intel® Core™ Processors</small>

</GridCard>

<GridCard to="/development-stack/platform_foundation/development_kits/up-wcl-edge/" imgTop={require("../images/aaeon-up-wcl-edge.png").default} textAlign="center" className="development-kit-card">

**AAEON UP WCL Edge**
<br /><small>Intel® Core™ Processors</small>

</GridCard>

<GridCard to="/development-stack/platform_foundation/development_kits/asus-nuc-16/" imgTop={require("../images/asus-nuc-16.png").default} textAlign="center" className="development-kit-card">

**ASUS NUC 16**
<br /><small>Intel® Core™ Ultra Processors<br />Intel® Core™ Processors</small>

</GridCard>

<GridCard href="https://www.asrockind.com/en-gb/RBK-100%20/%20Robotics-in-a-Box" imgTop={require("../images/asrock-rbk-100.jpg").default} imgAlt="ASRock Industrial RBK-100 Robotics-in-a-Box Physical AI development kit" textAlign="center" className="development-kit-card">

**ASRock Industrial RBK-100**
<br /><small>Robotics-in-a-Box<br />Intel® Core™ Ultra Series 3 Processors</small>

</GridCard>

<GridCard href="https://www.advantech.com/en-us/products/bc6786b7-b69b-4fdd-9b63-79180dbd5dcb/mio-5381/mod_754471e8-aeff-493c-95b0-9eea2652e4ea" imgTop={require("../images/adv-mio5381.png").default} imgAlt="Advantech MIO-5381 SBC" textAlign="center" className="development-kit-card">

**Advantech MIO-5381**
<br /><small>Intel® Core™ Ultra Processors<br />Intel® Core™ Processors</small>

</GridCard>

</Grid>

## Supported Operating Systems

The development kits are validated with the following operating systems:

<Grid columns="2">

<GridCard imgTop={require("../images/ubuntu-logo.png").default} imgAlt="Ubuntu logo" textAlign="center" className="development-kit-card supported-os-card">

**Canonical Ubuntu**
<br /><small>24.04 LTS (Noble Numbat)<br />64-bit Desktop</small>

</GridCard>

<GridCard imgTop={require("../images/ubuntu-logo.png").default} imgAlt="Ubuntu logo" textAlign="center" className="development-kit-card supported-os-card">

**Canonical Ubuntu**
<br /><small>22.04 LTS (Jammy Jellyfish)<br />64-bit Desktop</small>

</GridCard>

</Grid>

## Supported Configurations

<FragmentConfigurations1 />

Use the [Runtime](../../components/runtime/index.md) guidance to configure the ROS 2
distribution for the selected system profile. Before installing a robot application,
review its Blueprint for compatible hardware, sensor, firmware, and package
requirements.
