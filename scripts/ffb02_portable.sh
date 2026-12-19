#!/bin/bash
# FFB-02 supplementary portable check. Run from the project root inside WSL/Linux:
#   bash scripts/ffb02_portable.sh LABEL ROOT
# GCC, C++20, -O2 and an ASan+UBSan -O1 variant of core/ffb, the memory-only v1 supervisor, the FFB-01
# and audit tests, the probe harness, the FFB-02 solver tests with the L2 simulation and the benchmark
# allocation check. Runs every ffb and ffb02 group registered in ROOT/CMakeLists.txt. No device, game or
# Windows build involvement. Supplementary to the MSVC x64 gate, never a substitute.
set -u
label=$1
root=$(cd "$2" && pwd)
case "$label" in *[!a-zA-Z0-9_-]*|'') echo "invalid label"; exit 2;; esac
dir=reports/P01/logs/$label
log=$dir/gcc.log
if [ -e "$log" ]; then echo "Use a fresh run label to preserve evidence"; exit 2; fi
mkdir -p "$dir"
exec > >(tee -a "$log") 2>&1
out=$(mktemp -d "/tmp/rd-$label-XXXXXX")
stamp() { date --iso-8601=ns; }
echo "$(stamp) root=$root out=$out | bash scripts/ffb02_portable.sh $*"
uname -srm
g++ --version | head -1
ffb=$(awk '{sub(/\r$/,"")} /^foreach\(group /{g=$0; next} g && /add_test\(NAME ffb_\$\{group\}/{sub(/^foreach\(group /,"",g); sub(/\)$/,"",g); printf "%s ", g} {g=""}' "$root/CMakeLists.txt")
ffb02=$(awk '{sub(/\r$/,"")} /^foreach\(group /{g=$0; next} g && /add_test\(NAME ffb02_\$\{group\}/{sub(/^foreach\(group /,"",g); sub(/\)$/,"",g); printf "%s ", g} {g=""}' "$root/CMakeLists.txt")
echo "ffb groups: $ffb"
echo "ffb02 groups: $ffb02"
lib=("$root/core/ffb/configuration.cpp" "$root/core/ffb/contracts.cpp" "$root/core/ffb/mock.cpp"
     "$root/core/ffb/serialization.cpp" "$root/core/ffb/telemetry.cpp" "$root/core/ffb/solver.cpp"
     "$root/core/ffb/detector.cpp" "$root/core/safety/supervisor.cpp")
sha256sum "${lib[@]}" "$root"/tests/unit/ffb.cpp "$root"/tests/unit/ffb_solver.cpp "$root"/tests/sim/loop.cpp \
    "$root"/tests/bench/ffb_bench.cpp "$root"/tests/audit/ffb_probes.cpp | sed "s|$root/||"
status=0
check() { echo "$(stamp) $1 exit=$2 :: $3"; [ "$2" = 0 ] || status=1; }
for variant in release sanitize; do
    if [ $variant = release ]; then flags=(-O2 -DNDEBUG); else
        flags=(-O1 -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all); fi
    common=(-std=c++20 -Wall -Wextra -Wpedantic "-I$root" "${flags[@]}")
    echo "$(stamp) g++ ${common[*]} [$variant]" | sed "s|$root|<ROOT>|g"
    g++ "${common[@]}" "${lib[@]}" "$root/tests/unit/ffb.cpp" -o "$out/ffb-$variant"; check "compile ffb [$variant]" $? ""
    g++ "${common[@]}" "${lib[@]}" "$root/tests/audit/ffb_probes.cpp" -o "$out/probe-$variant"; check "compile probe [$variant]" $? ""
    g++ "${common[@]}" "${lib[@]}" "$root/tests/sim/loop.cpp" "$root/tests/unit/ffb_solver.cpp" -o "$out/solver-$variant"; check "compile solver [$variant]" $? ""
    g++ "${common[@]}" "${lib[@]}" "$root/tests/bench/ffb_bench.cpp" -o "$out/bench-$variant"; check "compile bench [$variant]" $? ""
    for g in $ffb; do
        "$out/ffb-$variant" "$g" "$root/tests/fixtures" > "$out/$g.txt" 2>&1; check "ffb_$g [$variant]" $? "$(tail -1 "$out/$g.txt" | cut -c1-160)"
    done
    for g in $ffb02; do
        "$out/solver-$variant" "$g" "$root/tests/fixtures" > "$out/02-$g.txt" 2>&1
        check "ffb02_$g [$variant]" $? "$(grep -E 'core sweep|held-out|definition cases|multirate runs|X-08' "$out/02-$g.txt" | cut -c1-220 | tr '\n' ' ')$(tail -1 "$out/02-$g.txt" | cut -c1-120)"
    done
    "$out/probe-$variant" "$root/tests/fixtures" > "$out/probe.txt" 2>&1; check "ffb_probes [$variant]" $? "$(tail -1 "$out/probe.txt")"
    "$out/bench-$variant" "$root/tests/fixtures" --quick > "$out/bench.txt" 2>&1; check "ffb02_performance [$variant]" $? "$(tail -1 "$out/bench.txt")"
    if command -v python3 > /dev/null; then
        python3 -I "$root/tests/integration/ffb_solver_schema.py" "$out/solver-$variant" "$root/tests/fixtures" "$root/schemas" > "$out/s.txt" 2>&1
        check "ffb02_schema [$variant]" $? "$(tail -1 "$out/s.txt")"
        python3 -I "$root/tests/integration/ffb_schema.py" "$out/ffb-$variant" "$root/tests/fixtures" "$root/schemas/ffb-frame-v2.schema.json" > "$out/s2.txt" 2>&1
        check "ffb_schema [$variant]" $? "$(tail -1 "$out/s2.txt")"
    fi
done
echo "$(stamp) completed status=$status"
exit $status
