#!/usr/bin/env bash

set -euo pipefail

build_dir="${1:-build/oneapi-2026.1}"
target="${2:-pcl_oneapi_kdtree}"
runs="${3:-3}"
shift "$(( $# < 3 ? $# : 3 ))"
linkers=("$@")
if (( ${#linkers[@]} == 0 )); then
  linkers=(lld mold)
fi

if ! [[ "$runs" =~ ^[1-9][0-9]*$ ]]; then
  echo "runs must be a positive integer" >&2
  exit 2
fi

for tool in ninja icpx /usr/bin/time; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "required tool not found: $tool" >&2
    exit 1
  fi
done
for linker in "${linkers[@]}"; do
  if ! command -v "$linker" >/dev/null 2>&1 && ! command -v "ld.$linker" >/dev/null 2>&1; then
    echo "linker not found: $linker" >&2
    exit 1
  fi
done

link_command="$({ ninja -C "$build_dir" -t commands "$target"; } | awk '/ -shared / && / -o / { command = $0 } END { print command }')"
if [[ -z "$link_command" ]]; then
  echo "could not find a shared-library link command for target: $target" >&2
  exit 1
fi

results_file="$build_dir/linker-benchmark-${target}.tsv"
logs_dir="$build_dir/linker-benchmark-${target}-logs"
mkdir -p "$logs_dir"
logs_dir="$(cd "$logs_dir" && pwd)"
printf 'linker\trun\tresult\texit_code\tseconds\tmax_rss_kb\n' >"$results_file"

echo "Benchmarking $target in $build_dir ($runs runs per linker)"
for ((run = 1; run <= runs; ++run)); do
  for linker in "${linkers[@]}"; do
    timed_command="${link_command/ -shared / -fuse-ld=$linker -shared }"
    elapsed_file="$(mktemp)"
    log_file="$logs_dir/${linker}-run-${run}.log"
    if (
      cd "$build_dir"
      /usr/bin/time -f '%e\t%M' -o "$elapsed_file" \
        bash -c "$timed_command" >"$log_file" 2>&1
    ); then
      exit_code=0
      result="ok"
    else
      exit_code=$?
      result="failed"
      if [[ "$exit_code" -eq 137 ]]; then
        result="oom"
      fi
    fi
    if [[ -s "$elapsed_file" ]]; then
      IFS=$'\t' read -r elapsed max_rss_kb <"$elapsed_file"
    else
      elapsed="NA"
      max_rss_kb="NA"
    fi
    rm -f "$elapsed_file"
    printf '%s\t%d\t%s\t%d\t%s\t%s\n' \
      "$linker" "$run" "$result" "$exit_code" "$elapsed" "$max_rss_kb" | tee -a "$results_file"
  done
done

echo
awk -F '\t' '
  NR > 1 && $3 == "ok" {
    total_time[$1] += $5
    total_rss[$1] += $6
    count[$1]++
  }
  END {
    printf "%-8s %10s %14s %8s\n", "linker", "mean (s)", "mean RSS (KB)", "samples"
    for (linker in count)
      printf "%-8s %10.3f %14.0f %8d\n", linker, total_time[linker] / count[linker], total_rss[linker] / count[linker], count[linker]
  }
' "$results_file" | sort
echo "Raw results: $results_file"
echo "Logs: $logs_dir"