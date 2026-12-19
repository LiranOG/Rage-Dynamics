#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -eu
out="out/${1:-int02-portable}"
mkdir -p "$out"
export TMPDIR="$PWD/$out" PYTHONDONTWRITEBYTECODE=1
g++ --version
guard_args=()
if [[ -f scripts/public/projection_public.txt ]]; then
  guard_args=(--projection public)
fi
python3 -I -B scripts/public/source_guard.py "${guard_args[@]}"
status=0
core=(
  core/bridge/wire.cpp
  core/bridge/host.cpp
  core/ffb/{contracts,configuration,telemetry,solver,mock,detector}.cpp
  core/safety/supervisor.cpp
)
for variant in release sanitize thread; do
  case $variant in
    release)  flags=(-O2);;
    sanitize) flags=(-O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all);;
    thread)   flags=(-O1 -fsanitize=thread -fno-omit-frame-pointer);;
  esac
  echo "=== $variant ${flags[*]} ==="
  g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I. "${flags[@]}" \
    "${core[@]}" tests/int02/host_tests.cpp -o "$out/$variant-tests"
  g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I. "${flags[@]}" \
    "${core[@]}" apps/offline/int02_host.cpp -o "$out/$variant-host"
  # Inspect ELF dependencies without executing either image.
  for image in "$out/$variant-tests" "$out/$variant-host"; do
    dependencies=$(readelf -d "$image")
    printf '%s\n' "$dependencies"
    if printf '%s\n' "$dependencies" | grep -Eiq 'NEEDED.*(hid|usb|input|udev|SDL|wine)'; then
      exit 1
    fi
  done
  for group in lifecycle leases multirate storage; do
    rc=0
    timeout 90 "$out/$variant-tests" "$group" || rc=$?
    echo "$variant int02_$group exit=$rc"
    if ((rc)); then status=1; fi
  done
  rc=0
  timeout 90 python3 -I -B tests/int02/cli_trace.py "$out/$variant-host" || rc=$?
  echo "$variant int02_cli exit=$rc"
  if ((rc)); then status=1; fi
  rc=0
  timeout 90 python3 -I -B tests/int02/cli_trace.py "$out/$variant-host" --virtual-diagnostics || rc=$?
  echo "$variant int02_diagnostics_virtual exit=$rc"
  if ((rc)); then status=1; fi
done
exit "$status"
