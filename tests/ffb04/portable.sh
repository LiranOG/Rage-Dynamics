#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
set -euo pipefail
d=$(mktemp -d)
date -Iseconds
g++ --version
# PUB-02 (PUB02-F1): a public tree has no private journal header, so select the public variant of the test.
journal=()
if [[ ! -f apps/ffb_bench/journal.hpp ]]; then journal=(-DRD_PRIVATE_BENCH_JOURNAL=0); fi
set -x
for mode in release sanitize thread; do
  case "$mode" in
    release) flags=(-O2 -DNDEBUG);;
    sanitize) flags=(-O1 -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer);;
    thread) flags=(-O1 -fsanitize=thread -fno-omit-frame-pointer);;
  esac
  g++ -std=c++20 -pthread -Wall -Wextra -Wpedantic -Werror -I. -g "${flags[@]}" "${journal[@]}" \
    tests/ffb04/bench.cpp core/hardware/bench.cpp -o "$d/bench"
  for group in decode policy gate journal lifecycle lease races; do
    timeout 120 "$d/bench" "$group"
    echo "$mode $group exit=$?"
  done
done
date -Iseconds
