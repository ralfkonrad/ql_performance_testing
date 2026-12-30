<!--
SPDX-FileCopyrightText: 2023 Ralf Konrad Eckel
SPDX-License-Identifier: MIT
-->

# ql_performance_testing

A QuantLib playground: `src/rke/ql/ext` is a small extension library — currently a
`BonusClassicOption` with Monte Carlo, finite-difference, binomial-tree and analytic
engines — with its own Boost.Test suite, and `src/rke/benchmark/` measures it and QuantLib
itself with google-benchmark;
`src/rke/profile/` runs the same workloads for perf and valgrind. QuantLib
(the `ralfkonrad` fork), google-benchmark and CLI11 are git submodules under
`external/`.

## Building

CMake 4.0 or newer, Ninja, Boost, a C++17 compiler.

```bash
git clone --recurse-submodules \
    https://github.com/ralfkonrad/ql_performance_testing
cd ql_performance_testing
cmake --preset release          # or: debug
cmake --build --preset release
ctest --preset release
./build/release/src/rke/benchmark/bonusclassicoption/rke_benchmark_bonusclassicoption
```

The test presets filter on `^rke_`, so `ctest` runs the extension tests only.
QuantLib's own suite is built as well and stays reachable with
`ctest --preset release -R quantlib`, which takes far longer.

## Development

Warnings are errors by default (`RKE_COMPILE_WARNING_AS_ERROR`). CI builds
macOS/clang, Ubuntu/clang, Ubuntu/gcc and Windows/MSVC, at C++17 on a pull
request and at C++17, 20 and 23 on `master`.
clang-format and clang-tidy run as dispatch-only workflows that open a pull
request with their fixes.

[`AGENTS.md`](AGENTS.md) carries the conventions and the pitfalls in full, for AI
agents and humans alike.

## License

MIT, see [LICENSE](LICENSE).
