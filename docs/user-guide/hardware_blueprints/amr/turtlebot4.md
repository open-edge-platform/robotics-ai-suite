# TurtleBot 4 with an On-Board PC

This guide shows how to replace the TurtleBot 4's Raspberry Pi with an x86 PC mounted on the robot,
and then let the robot explore and map a room by itself with the Wandering app, Nav2 and SLAM Toolbox.

At the end, one command undocks the robot, explores for a set time, saves the map and returns the
robot to its dock.

**Verified with:** Ubuntu 24.04 LTS, ROS 2 Jazzy, Create 3 firmware `I.0.0.FastDDS`
(`rmw_fastrtps_cpp`), RPLIDAR A1 (firmware 1.29), OAK-D-Lite.

**Status of this guide:**

- Every step was carried out by hand on one robot, including a 300 s exploration run and the return
  to the dock.
- The script in section 7.5 packages those steps. Its pre-flight mode has been run; a complete run
  through the script has not been done yet.
- Section 10 lists the known limitations. Read it before a long run.

---

## 1. What you need

- A TurtleBot 4 (iRobot Create 3 base, RPLIDAR A1, OAK-D camera).
- An x86 PC small enough to ride on the robot, with its own power supply. Powering the PC is not
  covered here.
- Two USB-Ethernet adapters and a short Ethernet cable.
- A USB hub for the lidar and the camera, USB 3.0 if you want the camera at full frame rate.
- Keyboard and screen, or SSH access, for the PC.

The camera is not needed for exploration. Only the lidar is used.

---

## 2. Hardware changes

```
                     ┌──────────── on-board PC ───────────┐
                     │  USB-A ──► USB-Ethernet adapter     │
                     │  USB-A ──► USB hub                  │
                     └──────────────┬──────────┬───────────┘
                                    │          │
        USB-Ethernet adapter ◄──────┘          ├──► RPLIDAR A1 (CP210x serial)
               │  (RJ45 cable)                 └──► OAK-D camera (optional)
               ▼
   USB-Ethernet adapter ──► Create 3 USB-C port
```

1. Remove or power down the Raspberry Pi. Set the Create 3's USB/BLE switch (next to the USB-C port)
   to **USB**.
2. Plug one USB-Ethernet adapter into the Create 3's USB-C port and the other into the PC. Connect
   the two adapters with the Ethernet cable. The Create 3 always presents itself as
   **`192.168.186.2/24`** on this link.
3. Plug the RPLIDAR's USB-serial adapter (and the camera, if used) into the USB hub, and the hub
   into the PC.
4. Mount the PC on the robot. Anything in the lidar's scan plane blocks part of its view; section 6.3
   shows how to measure and mask that.

---

## 3. Software on the PC

### 3.1 Ubuntu 24.04

1. Install Ubuntu 24.04 Desktop from <https://ubuntu.com/download/desktop>. A minimal installation
   is fine.
2. Update it:

   ```bash
   sudo apt update && sudo apt upgrade -y
   ```

3. Only if you are behind an HTTP proxy: configure it for your shell and for apt, and exclude the
   robot's subnet. Otherwise requests to the Create 3's web server are answered by the proxy with
   `403 Forbidden`.

   ```bash
   # ~/.bashrc
   export http_proxy=http://<proxy-host>:<port>
   export https_proxy=$http_proxy
   export no_proxy="localhost,127.0.0.1,192.168.186.0/24"
   export NO_PROXY=$no_proxy
   ```

   When in doubt, test with `curl --noproxy '*' http://192.168.186.2/`.

### 3.2 ROS 2 Jazzy and the Wandering app

The Wandering app (`wandering_app`) is part of the Robotics AI Suite, whose installer also installs
ROS 2 Jazzy. Follow the [Express Setup](../../platform_foundation/getting_started/express.md) guide.

The steps from that page:

```bash
wget https://amrdocs.intel.com/downloads/robotics-installer
wget https://amrdocs.intel.com/downloads/robotics-installer.sha256
( sha256sum -c robotics-installer.sha256 || \
  ( echo "ERROR: SHA sum incorrect" ; exit 1 )) && \
chmod +x robotics-installer && \
sudo -E ./robotics-installer
```

1. Select the **complete** installation profile.
2. The installer first *uninstalls* any packages matching `*oneapi*`, `ros-*`, `intel-igc*`,
   `*openvino*`, `*gazebo*`, `*realsense*`, `*level-zero*`, `libze1`.
3. Let the pre-flight checks pass, then press **Enter**. Installation takes 10 to 30 minutes.

If you are behind a proxy, export `http_proxy` and `https_proxy` first; `sudo -E` passes them on.

### 3.3 Additional packages

```bash
sudo apt install -y ros-jazzy-irobot-create-msgs ros-jazzy-rplidar-ros ros-jazzy-laser-filters \
                    ros-jazzy-nav2-bringup ros-jazzy-slam-toolbox chrony
sudo usermod -aG dialout $USER        # serial-port access for the lidar
```

**Log out and log back in** so the `dialout` group membership takes effect.

Installing `chrony` removes `systemd-timesyncd`; section 4.4 configures it.

Check that everything needed is present:

```bash
source /opt/ros/jazzy/setup.bash
for p in wandering_app wandering_bringup nav2_bringup slam_toolbox rplidar_ros laser_filters irobot_create_msgs; do
    ros2 pkg prefix $p > /dev/null && echo "ok       $p" || echo "MISSING  $p"
done
```

---

## 4. Network link to the Create 3

### 4.1 Find the USB-Ethernet adapter

```bash
ip -br link        # look for an interface named enx<MAC>
```

The interface is `UP` but has **no IP address**: the Create 3 does not run a DHCP server, so the PC
side needs a static address.

### 4.2 Give it a static address

Replace `enx<MAC>` with your interface name:

```bash
nmcli connection add type ethernet ifname enx<MAC> con-name create3-usb \
    ipv4.method manual ipv4.addresses 192.168.186.3/24 \
    ipv6.method disabled connection.autoconnect yes
nmcli connection up create3-usb
```

This is persistent. Use `192.168.186.3`: it is the address the Raspberry Pi had, and the address the
Create 3 asks for the time (section 4.4).

### 4.3 Verify

```bash
ip -br addr show enx<MAC>                  # → 192.168.186.3/24
ping -c 3 192.168.186.2                    # → 0 % packet loss
curl --noproxy '*' -s -o /dev/null -w '%{http_code}\n' http://192.168.186.2/   # → 303 (redirect = OK)
```

The Create 3's web interface is now at <http://192.168.186.2>.

### 4.4 Time sync: make the PC the Create 3's time server

The Create 3 cannot reach a time server over this link unless the PC provides one. Its `ntp.conf`
(<http://192.168.186.2/beta-ntp-conf>) lists `server 192.168.186.3 prefer iburst` first. If the
robot's clock is off, SLAM Toolbox and Nav2 reject the `odom → base_link` transform it publishes.
Nothing needs to change on the Create 3.

```bash
printf 'allow 192.168.186.0/24\nlocal stratum 10\n' | sudo tee /etc/chrony/conf.d/create3.conf
sudo systemctl enable chrony
sudo systemctl restart chrony
```

- `allow` limits the time service to the robot link.
- `local stratum 10` lets the PC keep serving its own clock when it has no upstream time server.
- If your network has its own time server, add it:
  `echo 'server <ntp-server> iburst prefer' | sudo tee /etc/chrony/sources.d/site.sources`

Verify (chrony needs a minute or two after a restart):

```bash
chronyc -n sources          # the line starting with ^* is the selected upstream server
sudo chronyc -n clients     # 192.168.186.2 listed = the Create 3 is asking the PC for time
```

Once section 5 is done, measure the remaining offset from the robot's odometry stamps. It should be
well under a second:

```bash
python3 - <<'EOF'
import rclpy, time
from rclpy.qos import qos_profile_sensor_data
from nav_msgs.msg import Odometry
rclpy.init(); n = rclpy.create_node("clock_check"); d = []
n.create_subscription(Odometry, "/odom",
    lambda m: d.append(time.time() - m.header.stamp.sec - m.header.stamp.nanosec * 1e-9),
    qos_profile_sensor_data)
t = time.time()
while len(d) < 40 and time.time() - t < 90: rclpy.spin_once(n, timeout_sec=0.5)
print("PC clock minus Create 3 stamp: %.3f s" % sorted(d)[len(d) // 2] if d else "no /odom received")
EOF
```

### 4.5 Re-sync the robot's clock after every boot of the PC

While the PC is off, the Create 3 keeps failing to reach its time server and backs off to one
request every several minutes. After the PC boots it can then take many minutes before the robot's
clock is corrected. This service asks the Create 3 to restart its time daemon as soon as the PC is
ready:

```bash
sudo tee /usr/local/sbin/create3-timesync > /dev/null <<'EOF'
#!/bin/bash
# After this machine boots, make the Create 3 re-sync its clock from chrony here straight away.
ROBOT=192.168.186.2
chronyc waitsync 60 0.1 0 5 || echo "chrony has no upstream time after 5 minutes; continuing with the local clock"
for _ in $(seq 120); do
    code=$(curl --noproxy '*' -s -m 5 -o /dev/null -w '%{http_code}' "http://$ROBOT/home")
    [[ $code == 200 || $code == 303 ]] && break
    sleep 5
done
if [[ $code != 200 && $code != 303 ]]; then
    echo "Create 3 web interface not reachable after 10 minutes; giving up"
    exit 1
fi
code=$(curl --noproxy '*' -s -m 20 -o /dev/null -w '%{http_code}' -X POST "http://$ROBOT/api/restart-ntpd")
echo "asked the Create 3 to restart ntpd: http $code"
[[ $code == 200 ]]
EOF
sudo chmod 755 /usr/local/sbin/create3-timesync

sudo tee /etc/systemd/system/create3-timesync.service > /dev/null <<'EOF'
[Unit]
Description=Make the Create 3 re-sync its clock from this machine after boot
After=chrony.service NetworkManager.service

[Service]
Type=exec
DynamicUser=yes
ExecStart=/usr/local/sbin/create3-timesync

[Install]
WantedBy=multi-user.target
EOF
sudo systemctl daemon-reload
sudo systemctl enable create3-timesync.service
```

Restarting the time daemon does not restart the robot's application.

```bash
sudo systemctl start create3-timesync.service    # run it once by hand
journalctl -u create3-timesync.service -b        # expect: asked the Create 3 to restart ntpd: http 200
```

---

## 5. Match the ROS 2 settings of the Create 3

The Create 3 and the PC must agree on the **ROS domain ID** and the **RMW (DDS) implementation**, or
`ros2 topic list` shows only `/parameter_events` and `/rosout`.

### 5.1 Read the robot's settings

Open <http://192.168.186.2/ros-config> in a browser, or query it from the shell:

```bash
curl --noproxy '*' -s -L http://192.168.186.2/ros-config | grep -A3 'id="ros_domain_id"' | grep -o 'value="[0-9]*"'
curl --noproxy '*' -s -L http://192.168.186.2/ros-config | grep -o '<option[^>]*selected>[^<]*'
```

This guide assumes `rmw_fastrtps_cpp`, an empty namespace and the Fast DDS discovery server disabled.
Section 7.4 does not apply to Cyclone DDS.

### 5.2 Set the same values on the PC

Edit `~/.bashrc` so that it contains, with your robot's domain ID:

```bash
source /opt/ros/jazzy/setup.bash
export ROS_DOMAIN_ID=<domain id of the Create 3>
export RMW_IMPLEMENTATION=rmw_fastrtps_cpp
```

Remove any other `ROS_DOMAIN_ID=` line (the installer of section 3.2 adds a random one). Then open a
new terminal.

### 5.3 Verify

```bash
ros2 topic list
```

You should see the Create 3's topics, for example `/battery_state`, `/cmd_vel`, `/odom`,
`/hazard_detection`, `/dock_status`, `/wheel_status`, `/tf`, and `ros2 action list` should show
`/drive_distance`, `/rotate_angle`, `/dock`, `/undock`.

Discovery with the Create 3 is slow. If topics are missing, wait a minute or use
`ros2 topic list --no-daemon --spin-time 20`.

### 5.4 First drive, and how to stop

> **Safety:** put the robot on the floor with free space around it. On a table the cliff sensors
> abort every motion.

```bash
ros2 action send_goal /undock irobot_create_msgs/action/Undock "{}"
ros2 action send_goal /drive_distance irobot_create_msgs/action/DriveDistance \
    "{distance: 0.3, max_translation_speed: 0.15}"
ros2 action send_goal /rotate_angle irobot_create_msgs/action/RotateAngle \
    "{angle: 3.1416, max_rotation_speed: 0.6}"
ros2 action send_goal /dock irobot_create_msgs/action/Dock "{}"
```

- `/dock` works when the robot is a short distance in front of the dock and facing it. It aborted
  when the robot was facing away, which is why the sequence above turns the robot round first.
- Stop the robot at any time with zero velocity:

  ```bash
  ros2 topic pub -1 /cmd_vel geometry_msgs/msg/Twist '{}'
  ```

---

## 6. Lidar

### 6.1 Start the driver

```bash
lsusb | grep 10c4:ea60          # Silicon Labs CP210x UART Bridge = RPLIDAR A1
ls -l /dev/ttyUSB*              # → /dev/ttyUSB0
ros2 launch rplidar_ros rplidar.launch.py serial_port:=/dev/ttyUSB0
```

Expected log: `RPLidar health status : '0'` and a scan mode line. In a second terminal,
`ros2 topic hz /scan` should show 5 to 8 Hz.

### 6.2 Measure how the lidar is mounted

Nothing publishes the lidar's position on the robot once the Raspberry Pi is gone, so you supply it
yourself (section 7.5 uses it). You need three numbers for the lidar relative to the robot's centre:
`x` (metres forward), `z` (metres up) and `yaw` (rotation about the vertical axis).

Save this as `~/tb4_nuc/lidar_report.py`:

```python
#!/usr/bin/env python3
"""Average some lidar scans; print the sectors with no return and the nearest object."""
import math, sys, time
import rclpy
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import LaserScan

N = int(sys.argv[1]) if len(sys.argv) > 1 else 40
rclpy.init(); node = Node("lidar_report"); scans = []
node.create_subscription(LaserScan, "/scan", scans.append, qos_profile_sensor_data)
t0 = time.time()
while len(scans) < N and time.time() - t0 < 60:
    rclpy.spin_once(node, timeout_sec=0.5)
if not scans:
    sys.exit("no /scan received")
m = scans[0]; n = len(m.ranges)
hits = [0] * n; total = [0.0] * n
for s in scans:
    for i, r in enumerate(s.ranges[:n]):
        if s.range_min < r < s.range_max:
            hits[i] += 1; total[i] += r
deg = lambda i: math.degrees(m.angle_min + i * m.angle_increment)
blind = [h < 0.2 * len(scans) for h in hits]
print(f"{len(scans)} scans, {n} beams, {deg(0):.0f} to {deg(n - 1):.0f} deg in the laser frame")
print("sectors with no return (wider than 3 deg):")
i = 0
while i < n:
    if blind[i]:
        j = i
        while j + 1 < n and blind[j + 1]: j += 1
        if deg(j) - deg(i) > 3:
            print(f"  {deg(i):7.1f} .. {deg(j):7.1f} deg   ({deg(j) - deg(i):.0f} deg wide)")
        i = j + 1
    else:
        i += 1
r, i = min((total[i] / hits[i], i) for i in range(n) if not blind[i])
print(f"nearest object: {r:.2f} m at {deg(i):.1f} deg in the laser frame")
```

**Yaw.** Clear the space around the robot, place a box directly in front of it about 0.25 m from the
lidar, and run:

```bash
python3 ~/tb4_nuc/lidar_report.py
```

The yaw is minus the bearing of the nearest object, in radians. Example: the box is reported at
about −90°, so the lidar's zero direction points to the robot's left and the yaw is +90° = `1.5708`.
A hand-placed box is only good to a few degrees, so round to the nominal mounting angle. With the
wrong yaw every obstacle appears rotated away from where it really is.

**x and z.** Measure the lidar's centre relative to the centre of the robot. On the robot this guide
is based on they are `-0.0045` and `0.19`.

### 6.3 Blocked sectors: mask them

Remove the box, clear everything within about half a metre of the robot, and run the report again.

- A sector with no return is either blocked by the robot's own parts (the lidar reports nothing
  closer than 0.15 m) or simply has nothing within the lidar's 12 m range.
- To tell them apart, turn or move the robot and run the report again: a blocked sector stays at the
  same angles.
- A sector that crosses ±180° is printed as two.

On the robot this guide is based on, the PC sits behind the lidar and blocks about 42° to 128°. The
report lists that as one or two wide sectors, plus a few narrow gaps elsewhere.

If you have a blocked sector, mask it plus 5° either side. Save this as
`~/tb4_nuc/laser_filter.yaml`, with your own angles in radians:

```yaml
scan_to_scan_filter_chain:
  ros__parameters:
    filter1:
      name: mask_blocked_sector
      type: laser_filters/LaserScanAngularBoundsFilterInPlace
      params:
        lower_angle: 0.6458      # 37 deg in the laser frame
        upper_angle: 2.3213      # 133 deg
```

- The filter reads `/scan` and publishes `/scan_filtered`. Masked beams are set above the lidar's
  maximum range, so every consumer ignores them.
- The mask removes unreliable readings at the edges of the blocked sector. It does not let the robot
  see into it, so the robot should never drive in that direction. Section 7.2 takes care of that for
  a sector behind the robot.
- If nothing is blocked, do not create this file. The script in section 7.5 only starts the filter
  when the file exists.

### 6.4 Camera (optional)

The camera is not used for exploration. To try it:

```bash
sudo apt install -y ros-jazzy-depthai-ros-driver
echo 'SUBSYSTEM=="usb", ATTRS{idVendor}=="03e7", MODE="0666"' | sudo tee /etc/udev/rules.d/80-movidius.rules
sudo udevadm control --reload-rules && sudo udevadm trigger
ros2 launch depthai_ros_driver camera.launch.py
ros2 topic hz /oak/rgb/image_raw
```

`USB SPEED: HIGH` in the driver's log means USB 2.0 (about 8 fps); `SUPER` means USB 3.0. Do not run
the camera driver during an exploration run unless you need it (section 10.2).

---

## 7. Files for the exploration run

Everything lives in one folder:

```bash
mkdir -p ~/tb4_nuc/maps && cd ~/tb4_nuc
```

### 7.1 Nav2 parameter file

This generates `nav2_create3.param.yaml` from the simulation parameters shipped with the Wandering
app. Run it in `~/tb4_nuc`.

- With a blocked sector behind the robot (section 6.3), run it as shown.
- With a clear lidar, leave out `SCAN_TOPIC=/scan_filtered NO_BACKUP=1`.

```bash
SCAN_TOPIC=/scan_filtered NO_BACKUP=1 python3 - <<'EOF'
import os, re
scan = os.environ.get("SCAN_TOPIC", "/scan")
s = open("/opt/ros/jazzy/share/wandering_bringup/params/nav2_adbscan_sim.param.yaml").read()

def sub(old, new, regex=False):
    global s
    s, n = re.subn(old, lambda m: new, s) if regex else (s.replace(old, new), s.count(old))
    assert n, "not found, the shipped parameter file has changed: %r" % old[:60]

sub('use_sim_time: True', 'use_sim_time: False')
# drop the ADBSCAN costmap layer: its obstacles are stamped in "map", which SLAM owns
sub('plugins: ["voxel_layer", "adbscan_layer", "inflation_layer"]',
    'plugins: ["voxel_layer", "inflation_layer"]')
sub('plugins: ["static_layer", "obstacle_layer", "adbscan_layer", "inflation_layer"]',
    'plugins: ["static_layer", "obstacle_layer", "inflation_layer"]')
# Nav2 Jazzy emits TwistStamped; the Create 3 accepts that on /cmd_vel_stamped
sub('cmd_vel_out_topic: "cmd_vel"', 'cmd_vel_out_topic: "cmd_vel_stamped"')
# no depth camera: the collision monitor watches the lidar instead
sub(r'observation_sources: \["depth_cloud"\]\n    depth_cloud:\n      type: "pointcloud"\n'
    r'      topic: "/camera/depth/color/points"\n      min_height: 0.15\n      max_height: 2.0\n      enabled: True',
    'observation_sources: ["scan"]\n    scan:\n      type: "scan"\n      topic: "%s"\n      enabled: True' % scan,
    regex=True)
sub('scan_topic: scan\n', 'scan_topic: %s\n' % scan.lstrip('/'))
sub('topic: /scan\n', 'topic: %s\n' % scan)
if os.environ.get("NO_BACKUP"):
    d = os.getcwd()
    sub('bt_navigator:\n  ros__parameters:\n',
        'bt_navigator:\n  ros__parameters:\n'
        '    default_nav_to_pose_bt_xml: %s/navigate_to_pose_no_backup.xml\n'
        '    default_nav_through_poses_bt_xml: %s/navigate_through_poses_no_backup.xml\n' % (d, d))
s += '''
slam_toolbox:
  ros__parameters:
    use_sim_time: False
    solver_plugin: solver_plugins::CeresSolver
    odom_frame: odom
    map_frame: map
    base_frame: base_link
    scan_topic: %s
    mode: mapping
    map_update_interval: 2.0
    resolution: 0.05
    max_laser_range: 12.0
    minimum_travel_distance: 0.2
    minimum_travel_heading: 0.2
    transform_publish_period: 0.02
    transform_timeout: 0.5
    tf_buffer_duration: 30.0

wandering_mapper:
  ros__parameters:
    use_sim_time: False
    robot_radius: 0.22
    enable_initial_rotation: true
    goal_progress_timeout: 30.0
    goal_progress_distance: 0.1
    goal_visited_tolerance: 0.35
''' % scan
open("nav2_create3.param.yaml", "w").write(s)
print("wrote", os.path.abspath("nav2_create3.param.yaml"))
EOF
```

What it changes in the shipped file, and why:

| Change | Reason |
|---|---|
| `use_sim_time: False` | Real robot, no simulator clock |
| `cmd_vel_out_topic: cmd_vel_stamped` | Nav2 publishes `TwistStamped`; the Create 3 takes `Twist` on `/cmd_vel` and `TwistStamped` on `/cmd_vel_stamped` |
| Collision monitor source `depth_cloud` → `scan` | No depth camera; otherwise the monitor times out and blocks all motion |
| `adbscan_layer` removed from the costmaps | Its obstacles are stamped in `map` but measured in `laser`; with SLAM owning `map` they would be misplaced |
| `slam_toolbox` section added | The shipped file has none; SLAM Toolbox would default to `base_footprint`, which the Create 3 does not publish |
| `wandering_mapper` section added | The simulation file lacks it |
| `SCAN_TOPIC=/scan_filtered` | SLAM, both costmaps, the collision monitor and AMCL read the masked scan |
| `NO_BACKUP=1` | Nav2 uses the behaviour trees of section 7.2 |

### 7.2 Behaviour trees without the back-up step

Only needed with `NO_BACKUP=1`. Nav2's recovery sequence ends with backing up 0.30 m, which for a
sector blocked behind the robot means driving into the part the lidar cannot see. These are the Nav2
default trees with that one step removed:

```bash
cd ~/tb4_nuc
for f in navigate_to_pose navigate_through_poses; do
    grep -v '<BackUp' /opt/ros/jazzy/share/nav2_bt_navigator/behavior_trees/${f}_w_replanning_and_recovery.xml \
        > ${f}_no_backup.xml
done
```

### 7.3 Lidar position

The script in section 7.5 publishes the lidar's position with a static transform. Put your numbers
from section 6.2 into its `LIDAR_TF` setting.

### 7.4 Keep ROS traffic on the robot link

Save this as `~/tb4_nuc/fastdds_c3only.xml`. It limits Fast DDS on the PC to the Create 3 link,
loopback and shared memory:

```xml
<?xml version="1.0" encoding="UTF-8"?>
<dds xmlns="http://www.eprosima.com/XMLSchemas/fastRTPS_Profiles">
  <profiles>
    <transport_descriptors>
      <transport_descriptor>
        <transport_id>udp_c3</transport_id>
        <type>UDPv4</type>
        <interfaceWhiteList>
          <address>192.168.186.3</address>
          <address>127.0.0.1</address>
        </interfaceWhiteList>
      </transport_descriptor>
      <transport_descriptor>
        <transport_id>shm_local</transport_id>
        <type>SHM</type>
      </transport_descriptor>
    </transport_descriptors>
    <participant profile_name="c3only" is_default_profile="true">
      <rtps>
        <userTransports>
          <transport_id>udp_c3</transport_id>
          <transport_id>shm_local</transport_id>
        </userTransports>
        <useBuiltinTransports>false</useBuiltinTransports>
      </rtps>
    </participant>
  </profiles>
</dds>
```

Why: the Create 3 has 59 MB of RAM. With the PC also on Wi-Fi and no such profile, the Create 3's
memory use climbed about 2 MB per minute once Nav2 was running, it stopped answering, and its
application was killed for lack of memory. With the profile, memory use stayed flat for a complete
run. That is one comparison, so the cause is not proven, but the profile costs nothing.

The consequence: nothing ROS-related leaves the PC, so RViz on another computer sees nothing.

To use the profile outside the script:

```bash
export FASTRTPS_DEFAULT_PROFILES_FILE=$HOME/tb4_nuc/fastdds_c3only.xml
ros2 daemon stop
```

### 7.5 The run script

Save this as `~/tb4_nuc/run_wandering.sh`, make it executable (`chmod +x`), and adjust the settings
block at the top: the domain ID from section 5 and the lidar position from section 6.2.

```bash
#!/usr/bin/env bash
# Autonomous exploration with the Wandering app on a TurtleBot 4 driven by an on-board PC:
# bring-up -> undock -> explore -> save map -> return to dock -> stop the stack.
#
#   ./run_wandering.sh [seconds]   explore for this long (default 300)
#   ./run_wandering.sh check       pre-flight only, nothing is started or moved
#   ./run_wandering.sh stop        stop wandering, Nav2 and the sensors (robot is not moved)
#
# Environment: DOCK=0            leave the robot where it stops and keep Nav2 running
#              MAX_V=0.12 MAX_W=0.6   speed cap in m/s and rad/s
# Logs and pid files are in /tmp/tb4; maps go to the maps folder next to this script.

# ---- settings: adjust to your robot ----
: "${ROS_DOMAIN_ID:=0}"                        # must match the Create 3
: "${RMW_IMPLEMENTATION:=rmw_fastrtps_cpp}"    # must match the Create 3
C3=192.168.186.2                               # Create 3 on the USB-Ethernet link
LIDAR_TF="--x -0.0045 --z 0.19 --yaw 1.5708"   # lidar position on base_link
# ----------------------------------------

SELF=$(readlink -f "$0"); DIR=$(dirname "$SELF")
source /opt/ros/jazzy/setup.bash
export ROS_DOMAIN_ID RMW_IMPLEMENTATION
# Keeps ROS traffic on the robot link, so the Create 3 does not run out of memory.
export FASTRTPS_DEFAULT_PROFILES_FILE=$DIR/fastdds_c3only.xml
unset http_proxy https_proxy HTTP_PROXY HTTPS_PROXY
P=$DIR/nav2_create3.param.yaml
IF=$(ip -o -4 addr show | awk '/ 192\.168\.186\./{print $2; exit}')
RUN=/tmp/tb4; mkdir -p "$RUN"; cd "$RUN" || exit 1

usage() { sed -n '2,11p' "$SELF" | sed 's/^# \{0,1\}//'; exit 1; }

alive() { [[ -f $1.pid ]] && kill -0 "$(cat "$1.pid")" 2>/dev/null; }
start() { local n=$1 p; shift
  setsid nohup bash -c "$*" > "$n.log" 2>&1 < /dev/null & p=$!; disown; echo "$p" > "$n.pid"; sleep 2
  if alive "$n"; then echo "$n: started"; else echo "$n: FAILED"; tail -5 "$n.log"; return 1; fi; }
stop() { local n=$1 p
  alive "$n" || { rm -f "$n.pid"; return 0; }
  p=$(cat "$n.pid"); kill -INT -- "-$p" 2>/dev/null
  for _ in $(seq 20); do alive "$n" || break; sleep 1; done
  alive "$n" && kill -KILL -- "-$p" 2>/dev/null
  rm -f "$n.pid"; echo "$n: stopped"; }
stop_stack() { stop wander; stop nav2; stop filter; stop tf; stop lidar; }

nav_active() { grep "lifecycle_manager_navigation" nav2.log 2>/dev/null | grep -q "Managed nodes are active"; }
rxrate() { local a b f=/sys/class/net/$IF/statistics/rx_packets; a=$(<"$f"); sleep 3; b=$(<"$f"); echo $(( (b - a) / 3 )); }
c3ram() { curl -s --noproxy '*' -m 8 "http://$C3/logs-raw" | grep system_health | tail -1 | sed -E 's/.*RAM usage: ([0-9]+).*/\1/'; }
goal() { timeout "$1" ros2 action send_goal "$2" "$3" "$4" 2>&1 < /dev/null | grep -oE "Goal accepted|status: [A-Z]+|rejected" | tr '\n' ' '; }
zero_vel() {
  timeout 10 ros2 service call /navigate_to_pose/_action/cancel_goal action_msgs/srv/CancelGoal '{}' > /dev/null 2>&1 < /dev/null
  timeout 8 ros2 topic pub -1 /cmd_vel geometry_msgs/msg/Twist '{}' > /dev/null 2>&1 < /dev/null; }

c3state() { timeout -s INT 45 python3 -c '
import rclpy, time
from rclpy.node import Node
from rclpy.qos import qos_profile_sensor_data
from sensor_msgs.msg import BatteryState
from irobot_create_msgs.msg import DockStatus
rclpy.init(); n = Node("wander_c3state"); g = {}
n.create_subscription(BatteryState, "/battery_state", lambda m: g.__setitem__("b", m), qos_profile_sensor_data)
n.create_subscription(DockStatus, "/dock_status", lambda m: g.__setitem__("d", m), qos_profile_sensor_data)
t0 = time.time()
while time.time() - t0 < 30 and len(g) < 2: rclpy.spin_once(n, timeout_sec=0.2)
print("docked=%s battery=%s" % (g["d"].is_docked if "d" in g else "unknown",
                                "%.0f%%" % (g["b"].percentage * 100) if "b" in g else "unknown"))
' 2>/dev/null; }

map_pose() { timeout -s INT 45 python3 -c '
import rclpy, math, time, tf2_ros
from rclpy.node import Node
from rclpy.time import Time
rclpy.init(); n = Node("wander_pose"); b = tf2_ros.Buffer(); l = tf2_ros.TransformListener(b, n)
t0 = time.time()
while time.time() - t0 < 30:
    rclpy.spin_once(n, timeout_sec=0.2)
    if b.can_transform("map", "base_link", Time()):
        t = b.lookup_transform("map", "base_link", Time()).transform; q = t.rotation
        yaw = math.atan2(2 * (q.w * q.z + q.x * q.y), 1 - 2 * (q.y * q.y + q.z * q.z))
        print("%.4f %.4f %.4f" % (t.translation.x, t.translation.y, yaw)); break
' 2>/dev/null; }

preflight() {
  [[ -n $IF ]] || { echo "No interface with a 192.168.186.x address: is the Create 3 USB-Ethernet link up?"; return 1; }
  ping -c1 -W2 "$C3" > /dev/null || { echo "The Create 3 does not answer ping at $C3."; return 1; }
  STATE=$(c3state)
  echo "Create 3: ${STATE:-no answer}, memory $(c3ram)/59 MB"
  if [[ $STATE != *docked=True* && $STATE != *docked=False* ]]; then
    echo "The Create 3 is not publishing. Check ROS_DOMAIN_ID, or restart its application and wait about 5 minutes:"
    echo "  curl --noproxy '*' -X POST http://$C3/api/restart-app"
    return 1
  fi; }

run() {
  local secs=${1:-300} docked=0 aborted=0 docked_ok=0 r k=0 bad=0 t0 name w
  [[ $secs =~ ^[0-9]+$ ]] || usage
  preflight || exit 1
  [[ $STATE == *docked=True* ]] && docked=1
  (( docked )) || echo "Robot is not docked: it will explore from where it is and will not be returned to the dock."
  trap 'echo; echo "Interrupted: stopping wandering."; stop wander; zero_vel; exit 130' INT TERM

  echo "== bring-up"
  stop_stack
  start lidar "ros2 launch rplidar_ros rplidar.launch.py serial_port:=$(ls /dev/ttyUSB* 2>/dev/null | head -1)" || exit 1
  start tf "ros2 run tf2_ros static_transform_publisher $LIDAR_TF --frame-id base_link --child-frame-id laser" || exit 1
  if [[ -f $DIR/laser_filter.yaml ]]; then
    start filter "ros2 run laser_filters scan_to_scan_filter_chain --ros-args --params-file $DIR/laser_filter.yaml" || exit 1
  fi
  # Nav2 sometimes hangs on its first start; relaunching the whole launch file fixes it.
  for _ in 1 2; do
    start nav2 "ros2 launch nav2_bringup bringup_launch.py slam:=True use_sim_time:=False params_file:=$P autostart:=True"
    for _ in $(seq 45); do nav_active && break; sleep 2; done
    nav_active && break
    echo "nav2: not active after 90 s, restarting the launch"; stop nav2
  done
  nav_active || { echo "Nav2 did not become active, see $RUN/nav2.log"; exit 1; }
  echo "nav2: active"
  timeout 20 ros2 param set /velocity_smoother max_velocity "[${MAX_V:-0.12}, 0.0, ${MAX_W:-0.6}]" < /dev/null

  if (( docked )); then
    map_pose > dock_pose.txt
    if [[ -s dock_pose.txt ]]; then echo "docked pose in the map: $(cat dock_pose.txt)"
    else echo "Could not read the docked pose: the robot will not be returned to the dock."; DOCK=0; fi
    echo "== undock"
    r=$(goal 90 /undock irobot_create_msgs/action/Undock "{}"); echo "$r"
    [[ $r == *SUCCEEDED* ]] || { echo "Undock did not succeed; wandering not started. Nav2 is left running ($SELF stop)."; exit 1; }
  fi

  echo "== wandering for $secs s"
  start wander "timeout -s INT $secs ros2 run wandering_app wandering --ros-args -r __node:=wandering_mapper --params-file $P; ros2 service call /navigate_to_pose/_action/cancel_goal action_msgs/srv/CancelGoal '{}'; ros2 topic pub -1 /cmd_vel geometry_msgs/msg/Twist '{}'" || exit 1
  t0=$(date +%s)
  while alive wander; do
    sleep 17; r=$(rxrate); k=$((k + 1))
    if (( r < 5 )); then bad=$((bad + 1)); else bad=0; fi
    (( k % 3 == 0 )) && echo "  t+$(( $(date +%s) - t0 )) s: Create 3 memory $(c3ram) MB, link $r pkt/s"
    if (( bad >= 2 )) || ! alive nav2 || grep -q "process has died" nav2.log; then
      echo "WATCHDOG: the Create 3 went silent or Nav2 died; stopping wandering."
      stop wander; zero_vel; aborted=1; break
    fi
  done
  echo "wandering ended after $(( $(date +%s) - t0 )) s"

  name=area_$(date +%Y-%m-%d_%H%M); mkdir -p "$DIR/maps"
  for _ in 1 2; do
    timeout 40 ros2 run nav2_map_server map_saver_cli -f "$DIR/maps/$name" > map_save.log 2>&1 < /dev/null
    [[ -s $DIR/maps/$name.pgm ]] && break
  done
  if [[ -s $DIR/maps/$name.pgm ]]; then echo "map saved: $DIR/maps/$name.pgm"; else echo "Map save FAILED, see $RUN/map_save.log"; fi

  if (( docked && ! aborted )) && [[ ${DOCK:-1} != 0 ]]; then
    echo "== return to dock"
    read -r dx dy dyaw < dock_pose.txt
    g=$(python3 -c "
import math
x, y, a = $dx, $dy, $dyaw
print('{pose: {header: {frame_id: map}, pose: {position: {x: %.3f, y: %.3f, z: 0.0}, orientation: {z: %.5f, w: %.5f}}}}'
      % (x - 0.45 * math.cos(a), y - 0.45 * math.sin(a), math.sin(a / 2), math.cos(a / 2)))")
    r=$(goal 420 /navigate_to_pose nav2_msgs/action/NavigateToPose "$g"); echo "navigate to the dock approach point: $r"
    if [[ $r == *SUCCEEDED* ]]; then
      r=$(goal 150 /dock irobot_create_msgs/action/Dock "{}"); echo "dock: $r"
      [[ $r == *SUCCEEDED* ]] && docked_ok=1
    else
      zero_vel; echo "Navigation to the dock did not succeed; goal cancelled, robot not docked."
    fi
  fi

  echo "== summary"
  echo "goals: sent $(grep -c 'Sending target goal' wander.log), reached $(grep -c 'Goal was reached' wander.log), cancelled $(grep -c 'Goal was canceled' wander.log)"
  w=$(grep -c 'local_costmap.*Sensor origin' nav2.log)
  (( w > 0 )) && echo "WARNING: $w 'Sensor origin ... out of map bounds' warnings from the local costmap in nav2.log (odometry height drift): it was not seeing the lidar during those."
  echo "Create 3: $(c3state), memory $(c3ram)/59 MB"
  if (( docked_ok )); then stop_stack
  else echo "Nav2 and the sensors are left running; stop them with: $SELF stop"; fi
}

case "${1:-}" in
  check) preflight; for n in lidar tf filter nav2 wander; do printf "%-7s %s\n" "$n" "$(alive "$n" && echo RUNNING || echo -)"; done ;;
  stop)  stop wander; alive nav2 && zero_vel; stop_stack ;;
  ""|[0-9]*) run "${1:-}" ;;
  *) usage ;;
esac
```

`~/tb4_nuc` should now contain:

| File | From |
|---|---|
| `run_wandering.sh` | section 7.5 |
| `nav2_create3.param.yaml` | section 7.1 |
| `fastdds_c3only.xml` | section 7.4 |
| `laser_filter.yaml` | section 6.3, only with a blocked sector |
| `navigate_to_pose_no_backup.xml`, `navigate_through_poses_no_backup.xml` | section 7.2, only with `NO_BACKUP=1` |
| `lidar_report.py` | section 6.2 |
| `maps/` | filled by the script |

---

## 8. Run it

> **Safety:** this drives the robot by itself. Start with the robot on its dock, on the floor, in an
> area it cannot leave and with nothing it could push over. Stay close enough to stop it.

```bash
cd ~/tb4_nuc
./run_wandering.sh check    # pre-flight only: is the Create 3 there and publishing?
./run_wandering.sh          # explore for 300 s
./run_wandering.sh 600      # explore for 600 s
./run_wandering.sh stop     # stop wandering, Nav2 and the sensors; the robot is not moved
```

Ctrl-C stops the exploration and sends zero velocity. From another computer:
`ssh <user>@<pc> '~/tb4_nuc/run_wandering.sh'`.

What a run does:

1. **Pre-flight.** Checks the link to the Create 3 and that it is publishing. If it is not, the
   script prints the command that restarts the Create 3's application and exits.
2. **Bring-up.** Restarts the lidar driver, the lidar transform, the scan filter (if configured) and
   Nav2 with SLAM Toolbox. Nav2 is relaunched once if it hangs. Caps the speed at 0.12 m/s and
   0.6 rad/s.
3. **Explore.** Stores the robot's docked position, undocks, and runs the Wandering app for the given
   time. Then the current Nav2 goal is cancelled and zero velocity is sent.
4. **Finish.** Saves the map as `maps/area_<date>_<time>.pgm` and `.yaml`, drives to a point 0.45 m
   in front of the dock, and docks.
5. **Summary.** Prints how many goals were sent, reached and cancelled, any local-costmap warnings
   (section 10.1) and the Create 3's state. If docking succeeded, Nav2 and the sensors are stopped.

Options:

- `DOCK=0 ./run_wandering.sh` leaves the robot where it stops and keeps Nav2 running.
- `MAX_V=0.2 MAX_W=0.8 ./run_wandering.sh` changes the speed cap.

The robot is **not** returned to the dock if it was not docked at the start, if its docked position
could not be read, if the watchdog stopped the run (Create 3 silent or Nav2 dead), or if the Nav2
goal to the dock fails. In those cases Nav2 is left running so that you can drive the robot back by
hand (section 9).

The map is a greyscale image: white is free, black is occupied, grey is unknown. The `.yaml` next to
it holds the resolution (0.05 m per cell) and the position of the image's lower-left corner in the
map frame. On the run this guide is based on, 300 s produced 72 m² of free space with 13 goals sent
and 6 reached.

Logs of the last run are in `/tmp/tb4`: `nav2.log`, `wander.log`, `lidar.log`, `filter.log`.

---

## 9. The same steps by hand

Useful for troubleshooting. Use one terminal per long-running command, each with:

```bash
export FASTRTPS_DEFAULT_PROFILES_FILE=$HOME/tb4_nuc/fastdds_c3only.xml
```

```bash
# sensors
ros2 launch rplidar_ros rplidar.launch.py serial_port:=/dev/ttyUSB0
ros2 run tf2_ros static_transform_publisher --x -0.0045 --z 0.19 --yaw 1.5708 \
    --frame-id base_link --child-frame-id laser
ros2 run laser_filters scan_to_scan_filter_chain --ros-args \
    --params-file $HOME/tb4_nuc/laser_filter.yaml            # only with a blocked sector

# Nav2 with SLAM (do not pass map:="", an empty value is rejected)
ros2 launch nav2_bringup bringup_launch.py slam:=True use_sim_time:=False \
    params_file:=$HOME/tb4_nuc/nav2_create3.param.yaml autostart:=True

# wait for "Managed nodes are active", then cap the speed
ros2 param set /velocity_smoother max_velocity "[0.12, 0.0, 0.6]"

# note the docked position (map → base_link) before undocking
ros2 run tf2_ros tf2_echo map base_link

ros2 action send_goal /undock irobot_create_msgs/action/Undock "{}"
timeout -s INT 300 ros2 run wandering_app wandering --ros-args -r __node:=wandering_mapper \
    --params-file $HOME/tb4_nuc/nav2_create3.param.yaml

# afterwards: cancel the goal, stop, save the map
ros2 service call /navigate_to_pose/_action/cancel_goal action_msgs/srv/CancelGoal '{}'
ros2 topic pub -1 /cmd_vel geometry_msgs/msg/Twist '{}'
ros2 run nav2_map_server map_saver_cli -f ~/tb4_nuc/maps/my_map
```

To return to the dock, send a Nav2 goal to a point 0.45 m in front of the docked position, facing
the dock, then `/dock`:

```bash
ros2 action send_goal /navigate_to_pose nav2_msgs/action/NavigateToPose \
    "{pose: {header: {frame_id: map}, pose: {position: {x: <x>, y: <y>}, orientation: {z: <sin(yaw/2)>, w: <cos(yaw/2)>}}}}"
ros2 action send_goal /dock irobot_create_msgs/action/Dock "{}"
```

With the docked position (x_d, y_d, yaw_d): x = x_d − 0.45·cos(yaw_d), y = y_d − 0.45·sin(yaw_d),
yaw = yaw_d.

The map frame starts wherever the Create 3 last reset its odometry, not at the dock. That is why the
docked position has to be read before undocking.

To drive by hand: `sudo apt install ros-jazzy-teleop-twist-keyboard`, then
`ros2 run teleop_twist_keyboard teleop_twist_keyboard`.

---

## 10. Known limitations

### 10.1 The local costmap can lose the lidar (not fixed)

The Create 3's odometry reports a height (`/odom`, `pose.pose.position.z`) that is not zero and
drifts while driving: from 0 to 0.69 m during one 300 s run. The local costmap works in the `odom`
frame and only covers heights from 0 to 0.8 m. Once the lidar's height in that frame passes 0.8 m,
the local costmap holds no obstacles and Nav2 logs:

```text
[local_costmap.local_costmap]: Sensor origin at (x, y z) is out of map bounds … The costmap cannot raytrace for it.
```

- The global costmap and the collision monitor are not affected, so the robot still plans around
  mapped obstacles and still slows or stops for close ones.
- The script counts these warnings in its summary. Check with `grep -c 'Sensor origin' /tmp/tb4/nav2.log`.
- Restarting the Create 3's application (section 10.2) resets the height to zero, until it drifts
  again.
- The proper fix is a change to the local costmap in `nav2_create3.param.yaml` so that it does not
  depend on the odometry height. That has not been done or tested yet. Until then, keep runs short
  and supervised.

### 10.2 The Create 3 is easily overloaded

The Create 3's computer is small (59 MB of RAM). Its log shows its load once a minute:

```bash
curl -s --noproxy '*' http://192.168.186.2/logs-raw | grep system_health | tail -3
```

- Use the profile of section 7.4.
- Do not run more ROS nodes than needed. The stalls seen without the profile happened with Nav2
  running, and sooner with the camera driver running as well.
- If the Create 3 answers ping and its web page but publishes nothing and ignores action goals, its
  application has stalled. Restart it and allow about 5 minutes:

  ```bash
  curl --noproxy '*' -X POST http://192.168.186.2/api/restart-app
  ```

  The same is available as *Application → Restart application* in the web interface. The restart
  resets the odometry, so restart Nav2 afterwards.

### 10.3 Other things to know

- **Nav2 sometimes hangs at start.** Its log stops before `Managed nodes are active`. Stop the whole
  launch and start it again; the script does this once by itself. Do not try to recover through the
  lifecycle manager, that crashed the Nav2 container.
- **Do not leave Nav2 running for days.** Left idle for a day, its container ended with a Fast DDS
  `RTPSMessageGroup::timeout` exception.
- **The blocked sector stays blind.** The mask only hides it. Objects there are never seen.
- **Exploration ends early in small or cluttered areas.** The Wandering app then logs
  `No more coordinates for mapping! Area is either mapped or robot is stuck.` and the robot stays put.
- **Goals are often cancelled.** In the reference run about half the goals were cancelled for lack
  of progress. That is normal for this setup.
- **Watching live from another computer is not covered.** With the profile of section 7.4 no ROS
  data leaves the PC. Look at the saved map instead, or run RViz on the PC itself.

---

## 11. Troubleshooting

| Symptom | Cause / fix |
|---|---|
| `ping 192.168.186.2` fails | The USB-Ethernet interface has no address → section 4.2. Check the Create 3's switch is on **USB**, not BLE. |
| USB-Ethernet interface is `DOWN`, `ethtool <if>` says `Link detected: no` | No carrier from the Create 3: robot powered down, cable unplugged, or switch on BLE. |
| Link is up but ping, the web interface or ROS do not answer yet | The Create 3 is still starting. Ping, then the web interface, then ROS come up one after another over a few minutes. |
| `curl http://192.168.186.2` returns `403` | A proxy intercepts the request → add `192.168.186.0/24` to `no_proxy` or use `curl --noproxy '*'`. |
| `ros2 topic list` shows only `/parameter_events`, `/rosout` | `ROS_DOMAIN_ID` or `RMW_IMPLEMENTATION` mismatch → section 5. |
| Only some Create 3 topics appear, or `/odom` takes up to a minute | Discovery with the Create 3 is slow. Wait, or use `ros2 topic list --no-daemon --spin-time 20`. |
| `The message type 'irobot_create_msgs/…' is invalid` | `ros-jazzy-irobot-create-msgs` is not installed → section 3.3. |
| Drive goal returns `ABORTED` immediately | A hazard: cliff, bumper or wheel drop, or the robot is docked or lifted. Check `/hazard_detection`, `/dock_status`, `/kidnap_status`. |
| `/dock` returns `ABORTED` | The robot was facing away from the dock. Turn it to face the dock from a short distance first. |
| Lidar: permission denied on `/dev/ttyUSB0` | Not in the `dialout` group yet → log out and in (section 3.3). |
| `rplidar_a1_launch.py was not found` | In the Jazzy package the file is `rplidar.launch.py`. |
| Lidar stops and `/dev/ttyUSB0` becomes `ttyUSB1` | The USB hub reset (cable tug, or over-current on an unpowered hub). Reseat it, use a powered hub, restart the driver. |
| `pkill -f rplidar` kills your own shell | The pattern matches the shell running the command; use `pkill -x rplidar_composition`. |
| `malformed launch argument 'map:='` | Leave `map:=` out when `slam:=True`. |
| Nav2: `Timed out waiting for transform from base_link to odom` | Normal for the first seconds. If it persists, the Create 3 is not publishing `/tf`: check `ros2 run tf2_ros tf2_echo odom base_link`. |
| Nav2: `Failed to activate local_costmap because transform from base_link to odom did not become available` | The Create 3's `/tf` did not arrive within 60 s. Stop the whole Nav2 launch and start it again. |
| SLAM or Nav2 reject `odom → base_link`, or `/odom` stamps are far from the PC's clock | The Create 3's clock is not synced → section 4.4. |
| Nav2 runs but the robot never moves | Nav2 publishes `TwistStamped`: `collision_monitor.cmd_vel_out_topic` must be `cmd_vel_stamped` (section 7.1). Also check `/hazard_detection` and `/dock_status`. |
| Nav2 is active but the map and costmaps stay empty | Nothing publishes `/scan_filtered`: the parameter file was made with `SCAN_TOPIC=/scan_filtered` but the filter is not running (no `laser_filter.yaml`). |
| Map or costmap obstacles appear rotated from where they really are | Wrong lidar yaw → section 6.2. |
| Create 3 goes silent a few minutes after Nav2 starts; its log shows `RAM usage` climbing, then `Out of memory: Kill process … (create-platform)` | Use the profile of section 7.4, then restart the Create 3's application (section 10.2). |
| Nav2 logs `local_costmap: Sensor origin … is out of map bounds` | Odometry height drift → section 10.1. |
| The script says `The Create 3 is not publishing` | Wrong `ROS_DOMAIN_ID` in the script's settings block, or the Create 3's application has stalled (section 10.2). |

---

## 12. What this guide changes on the PC

- NetworkManager connection `create3-usb` on the USB-Ethernet adapter, static `192.168.186.3/24`.
- `chrony` installed (replaces `systemd-timesyncd`), with `/etc/chrony/conf.d/create3.conf`.
- `/usr/local/sbin/create3-timesync` and `/etc/systemd/system/create3-timesync.service` (enabled).
- `~/.bashrc`: ROS 2 setup, `ROS_DOMAIN_ID`, `RMW_IMPLEMENTATION`.
- apt packages from section 3.3, and the software installed by the installer of section 3.2.
- User added to the `dialout` group.
- The folder `~/tb4_nuc`.
- Only with the camera: `ros-jazzy-depthai-ros-driver` and `/etc/udev/rules.d/80-movidius.rules`.

Nothing is changed on the Create 3.
