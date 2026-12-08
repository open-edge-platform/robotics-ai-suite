#!/bin/bash
# Copyright (C) 2026 Intel Corporation
#
# SPDX-License-Identifier: Apache-2.0

SCRIPT_DIR=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" &>/dev/null && pwd)

cd "${SCRIPT_DIR}"

append_camera_realsense()
{
    source="${1}"
    width=640
    height=480
    format="YUYV"
    # GMSL/IPU cameras use media-controller (Stepwise) rather than UVC (Discrete)
    if ! v4l2-ctl -d "${source}" --list-framesizes=YUYV 2>/dev/null | grep -q 'Discrete'; then
        fmt_info=$(v4l2-ctl -d "${source}" --get-fmt-video 2>/dev/null)
        detected_wh=$(echo "${fmt_info}" | awk -F'[:/ ]+' '/Width\/Height/{print $(NF-1), $NF}')
        detected_fmt=$(echo "${fmt_info}" | awk -F"'" '/Pixel Format/{print $2}')
        width=$(echo "${detected_wh}" | awk '{print $1}')
        height=$(echo "${detected_wh}" | awk '{print $2}')
        width=${width:-1280}
        height=${height:-800}
        format=${detected_fmt:-YUYV}
    fi
 cat << EOF >> "${SCRIPT_DIR}/../config/config_camera.json"
  {
    "name": "yolov8n-seg",
    "model": "models/yolov8/FP16/yolov8n-seg.xml",
    "device": "GPU",
    "data_type": "FP16",
    "source": "${source}",
    "adapter": "yolov8",
    "width": ${width},
    "height": ${height},
    "format": "${format}"
  },
EOF
}

append_camera_d3()
{
    source="${1}"
 cat << EOF >> "${SCRIPT_DIR}/../config/config_camera.json"
  {
    "name": "yolov8n-seg",
    "model": "models/yolov8/FP16/yolov8n-seg.xml",
    "device": "GPU",
    "data_type": "FP16",
    "source": "${source}",
    "adapter": "yolov8",
    "width": 1920,
    "height": 1536,
    "format": "UYVY"
  },
EOF
}

# Find GMSL RealSense RGB /dev/videoN capture nodes by tracing D4XX rgb entities
# through active media-ctl links and routes across all /dev/media* devices
# (does not depend on symlink naming or /dev/media0 ordering).
find_gmsl_realsense_rgb_devices()
{
    command -v media-ctl &>/dev/null || return 0
    local mdev mc_dump
    for mdev in /dev/media*; do
        [ -e "${mdev}" ] || continue
        mc_dump=$(media-ctl -d "${mdev}" -p 2>/dev/null) || continue
        [ -z "${mc_dump}" ] && continue
        grep -q "D4XX rgb " <<<"${mc_dump}" || continue

        entity_block() {
            awk -v n=": $1 (" '
                /^- entity / {
                    if (cap) exit
                    cap = (index($0, n) > 0)
                }
                cap { print }
            ' <<<"${mc_dump}"
        }

        follow_link() {
            local entity=$1 src_pad=$2 cur="" line
            while IFS= read -r line; do
                if [[ $line =~ pad([0-9]+): ]]; then
                    cur=${BASH_REMATCH[1]}
                fi
                if [[ $cur == "$src_pad" && $line == *'-> "'* && $line == *'[ENABLED'* ]]; then
                    if [[ $line =~ \-\>\ \"([^\"]+)\":([0-9]+) ]]; then
                        echo "${BASH_REMATCH[1]}|${BASH_REMATCH[2]}"
                        return 0
                    fi
                fi
            done < <(entity_block "$entity")
        }

        follow_route() {
            local entity=$1 sink_pad=$2 sink_stream=$3 in_r=0 line
            while IFS= read -r line; do
                if [[ $line =~ ^[[:space:]]+routes: ]]; then in_r=1; continue; fi
                if (( in_r )) && [[ $line =~ ^[[:space:]]+pad[0-9]+: ]]; then in_r=0; fi
                (( in_r )) || continue
                [[ $line == *'[ACTIVE]'* ]] || continue
                if [[ $line =~ ([0-9]+)/([0-9]+)\ -\>\ ([0-9]+)/([0-9]+)\ \[ACTIVE\] ]]; then
                    if [[ ${BASH_REMATCH[1]} == "$sink_pad" && ${BASH_REMATCH[2]} == "$sink_stream" ]]; then
                        echo "${BASH_REMATCH[3]}|${BASH_REMATCH[4]}"
                        return 0
                    fi
                fi
            done < <(entity_block "$entity")
        }

        local rgb_entities rgb_entity entity src_pad stream i link dst_entity dst_pad route vnode
        mapfile -t rgb_entities < <(grep -oP "^- entity \d+: \KD4XX rgb [0-9a-f-]+(?= \()" <<<"${mc_dump}")
        for rgb_entity in "${rgb_entities[@]}"; do
            entity="${rgb_entity}"
            src_pad=0
            stream=0
            i=0
            while [ $i -lt 16 ]; do
                link=$(follow_link "$entity" "$src_pad")
                [ -z "$link" ] && break
                dst_entity=${link%|*}
                dst_pad=${link#*|}
                vnode=$(entity_block "$dst_entity" | grep -oP 'device node name \K/dev/video[0-9]+' | head -1)
                if [ -n "$vnode" ]; then
                    readlink -f "$vnode"
                    break
                fi
                route=$(follow_route "$dst_entity" "$dst_pad" "$stream")
                [ -z "$route" ] && break
                entity="$dst_entity"
                src_pad=${route%|*}
                stream=${route#*|}
                i=$((i + 1))
            done
        done
    done
}

# Find camera symlinks
symlinks=($(find /dev/ -maxdepth 1 -name *video* -type l))

# Find RealSense cameras (USB via Discrete YUYV framesizes + GMSL via media-ctl D4XX rgb graph)
rs_rgb_video_devices=($(
    {
        for dev in $(v4l2-ctl --list-devices); do
            v4l2-ctl -d "${dev}" --list-framesizes=YUYV 2> /dev/null | grep -q 'Discrete' && readlink -f "${dev}"
        done
        find_gmsl_realsense_rgb_devices
    } | awk '!seen[$0]++'
))
rs_link_rgb_video_devices=($(for dev in "${rs_rgb_video_devices[@]}"; do found=false; for link in "${symlinks[@]}"; do if [ "${dev}" == "$(readlink -f ${link})" ]; then found=true; echo "${link}"; break; fi; done; if [ "${found}" == "false" ]; then echo "${dev}"; fi; done))

# Find D3 cameras
d3_link_rgb_video_devices=()
for link in "${symlinks[@]}"; do if [[ "${link}" == "/dev/video-isx031"* ]]; then d3_link_rgb_video_devices+=("${link}"); fi; done

echo "Detected video devices: ${rs_link_rgb_video_devices[*]} ${d3_link_rgb_video_devices[*]}"

echo "Creating camera configuration file for ${rs_link_rgb_video_devices[*]} ${d3_link_rgb_video_devices[*]}:"
echo "${SCRIPT_DIR}/../config/config_camera.json"

echo '[' > "${SCRIPT_DIR}/../config/config_camera.json"
for camera in "${rs_link_rgb_video_devices[@]}"; do
    append_camera_realsense "${camera}"
done
for camera in "${d3_link_rgb_video_devices[@]}"; do
    append_camera_d3 "${camera}"
done
# Remove trailing comma
sed -i "$ s/,$//" "${SCRIPT_DIR}/../config/config_camera.json"
echo ']' >> "${SCRIPT_DIR}/../config/config_camera.json"

