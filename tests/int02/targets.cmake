# SPDX-License-Identifier: GPL-3.0-only
# INT-02 standalone offline integration host targets and additive CTest groups (83-89).
add_library(rd_int02_core STATIC core/bridge/host.cpp)
rd_bench_options(rd_int02_core)
target_link_libraries(rd_int02_core PUBLIC rd_bridge)

function(int02_exe name)
  add_executable(${name} ${ARGN})
  rd_bench_options(${name})
  target_compile_definitions(${name} PRIVATE NOMINMAX NOGDI WIN32_LEAN_AND_MEAN)
  target_link_libraries(${name} PRIVATE rd_int02_core)
endfunction()

int02_exe(rd_int02_host apps/offline/int02_host.cpp)
int02_exe(rd_int02_tests tests/int02/host_tests.cpp)
int02_exe(rd_int02_ipc tests/int02/ipc_faults.cpp)

function(int02_test name)
  add_test(NAME int02_${name} COMMAND ${ARGN})
  set_tests_properties(int02_${name} PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}" TIMEOUT 90 RUN_SERIAL TRUE)
endfunction()

foreach(group lifecycle leases multirate storage)
  int02_test(${group} rd_int02_tests ${group})
endforeach()
int02_test(ipc rd_int02_ipc --suite)
int02_test(cli "${Python3_EXECUTABLE}" -I -B tests/int02/cli_trace.py $<TARGET_FILE:rd_int02_host>)
int02_test(diagnostics "${Python3_EXECUTABLE}" -I -B tests/int02/cli_trace.py $<TARGET_FILE:rd_int02_host> --diagnostics)
