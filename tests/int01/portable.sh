#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
set -eu
out="out/$1"
mkdir -p "$out"
export TMPDIR="$PWD/$out" PYTHONDONTWRITEBYTECODE=1
g++ --version
status=0
for variant in release sanitize thread; do
 case $variant in
 release) flags=(-O2);;
 sanitize) flags=(-O1 -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all);;
 thread) flags=(-O1 -fsanitize=thread -fno-omit-frame-pointer);;
 esac
 echo "$variant ${flags[*]}"
 core=(core/bridge/wire.cpp core/ffb/{contracts,configuration,telemetry,solver,mock,detector}.cpp core/safety/supervisor.cpp)
 g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I. "${flags[@]}" "${core[@]}" tests/int01/check.cpp -o "$out/$variant"
 # INT-01A-R1: own executable, it replaces the global allocation functions to count allocations.
 g++ -std=c++20 -Wall -Wextra -Wpedantic -Werror -pthread -I. "${flags[@]}" "${core[@]}" tests/int01/storage.cpp -o "$out/$variant-storage"
 for group in input actions fields tiers rates expiry threads budget denial;do
  rc=0
  timeout 90 "$out/$variant" "$group" || rc=$?
  echo "$variant $group exit=$rc"
  if ((rc));then status=1;fi
 done
 rc=0
 timeout 90 "$out/$variant-storage" storage || rc=$?
 echo "$variant storage exit=$rc"
 if ((rc));then status=1;fi
 rc=0
 timeout 90 python3 -I tests/int01/vectors.py "$out/$variant" || rc=$?
 echo "$variant vectors exit=$rc"
 if ((rc));then status=1;fi
done
exit "$status"
