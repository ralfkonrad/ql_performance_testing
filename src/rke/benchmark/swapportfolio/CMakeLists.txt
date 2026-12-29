# SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
# SPDX-License-Identifier: MIT

add_executable(
        rke_benchmark_swapportfolio

        BenchmarkSwapPortfolio.cpp
)

target_link_libraries(
        rke_benchmark_swapportfolio PRIVATE
        rke_common
        benchmark::benchmark
        rke::warnings
)

add_test(
        # A smoke test, not a measurement. The production portfolio takes well under a second per
        # iteration, so nothing is shrunk for it.
        NAME rke_benchmark_swapportfolio
        COMMAND rke_benchmark_swapportfolio --benchmark_dry_run=true
)
