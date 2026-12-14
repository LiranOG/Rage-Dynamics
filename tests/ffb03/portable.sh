#!/usr/bin/env bash
# Run in the project root. No downloads, devices, or external fixtures.
set -eu
mkdir -p "out/$1"
exec >"out/$1/portable.log" 2>&1
set -x
date -Iseconds
g++ --version
d=$(mktemp -d)
python3 tests/ffb03/instrument.py "$d/observed.cpp"
common=(-std=c++20 -pthread -Wall -Wextra -Wpedantic -I. -g)
status=0
for mode in thread release sanitize; do
  case $mode in
    release) flags=(-O2 -DNDEBUG);;
    sanitize) flags=(-O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer);;
    thread) flags=(-O1 -fsanitize=thread -fno-omit-frame-pointer);;
  esac
  g++ "${common[@]}" "${flags[@]}" -DRD_COMPONENT_TEST tests/ffb03/owner.cpp core/ffb/output.cpp -o "$d/owner"
  for group in oracle threads; do
    rc=0
    timeout 120 "$d/owner" "$group" || rc=$?
    echo "$mode $group exit=$rc"
    if ((rc)); then status=1; fi
  done
  if [[ $2 == component ]]; then continue; fi
  src=(core/ffb/*.cpp core/safety/supervisor.cpp)
  if [[ $mode != thread ]]; then
    g++ "${common[@]}" "${flags[@]}" tests/ffb03/numeric.cpp "$d/observed.cpp" "${src[@]}" -o "$d/numeric"
    for group in development held matrix; do
      timeout 120 "$d/numeric" "$group"
      echo "$mode $group exit=$?"
    done
  fi
  g++ "${common[@]}" "${flags[@]}" -DRD_TEST_TIMING tests/ffb03/integration.cpp "${src[@]}" -o "$d/integration"
  for group in pipeline replay03; do
    rc=0
    timeout 120 "$d/integration" "$group" || rc=$?
    echo "$mode $group exit=$rc"
    if ((rc)); then status=1; fi
  done
done
date -Iseconds
exit "$status"
