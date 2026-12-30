<!--
SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
SPDX-License-Identifier: MIT
-->

# AGENTS.md — AI Agent Guide for `ql_performance_testing`

> How AI coding agents should work in this repository.

A QuantLib playground: a small extension library (`src/rke/ql/ext`) with its own
Boost.Test suite, plus google-benchmark benchmarks that measure it and QuantLib
itself. QuantLib, google-benchmark and CLI11 are git submodules under `external/`.

## 1. Hard Constraints

- **Every directory under `external/` is a submodule and off limits.** Today
  `external/QuantLib`, tracking the `ralfkonrad/QuantLib` fork,
  `external/benchmark`, tracking `google/benchmark`, and `external/CLI11`, tracking
  `CLIUtils/CLI11`, pinned to a release tag; a directory added there later
  is read-only the same way. Never edit a file in one, never reformat one
  (`.clang-format-ignore` excludes `external/**`), and never move a submodule
  pointer as a side effect of another change. The one exception is a task that
  improves QuantLib's own performance, which may edit `external/QuantLib` on a
  branch of `ralfkonrad/QuantLib`. Such a task never moves the pointer on our
  `master`, never opens a QuantLib pull request, and never runs
  clang-format over a whole file there, only over the changed lines. Follow
  [`.agents/changing-quantlib.md`](.agents/changing-quantlib.md).
  `external/CMakeLists.txt` is ours:
  it adds the submodules and sets, before each `add_subdirectory`, the options
  that submodule reads. Nothing of ours is declared at the
  top level beside them: warnings and `CMAKE_CXX_CLANG_TIDY` are set in
  `src/CMakeLists.txt`, one directory tree away, so neither depends on where
  `add_subdirectory(external)` sits. The exceptions reach QuantLib on purpose. The
  MSVC runtime in `CMakeLists.txt` must match on every target or the link fails, and
  the debug-info format next to it is `/Z7` because ccache and sccache refuse `/Zi`.
  `external/CMakeLists.txt` compiles QuantLib's test suite with `NOMINMAX`, without which
  the Windows build with `clang++` fails.
  `cmake/Profiling.cmake`, included before `external/` under `RKE_PROFILING`, adds
  debug info and frame pointers that are useless unless QuantLib gets them too. Keep
  it to flags a profiler needs, and off by default.
- **Warnings are build failures, and `src/` is where that is declared.**
  `src/CMakeLists.txt` sets `CMAKE_COMPILE_WARNING_AS_ERROR` from
  `RKE_COMPILE_WARNING_AS_ERROR` (default `ON`), which initialises the property on
  every target created below it. That is safe there and nowhere above it: `external/`
  is a sibling of `src/`, and a directory property only travels down. The flags
  themselves stay per target — `cmake/WarningLevels.cmake` defines `rke::warnings`
  (`-Wall -Wextra -Wpedantic`, `-W4` under MSVC) and every target under `src/` links
  it, by the alias and never the bare `rke_warnings`. Do not move the policy to the
  top level: there the flags sit one `add_subdirectory` away from the submodules.
- **C++17 is the baseline, not a floor to build on.** `CMakeLists.txt` defaults
  `CMAKE_CXX_STANDARD` to 17 and fails below it. CI compiles each platform at 17 on
  a pull request and at 17, 20 and 23 on `master`, so a post-C++17 construct fails
  the pull request, while code that breaks only at 20 or 23 fails after the merge.
- **Every `.cpp` _and_ `.hpp` is listed by hand in CMake.** Nothing is globbed:
  `src/rke/ql/ext/CMakeLists.txt` keeps separate `RKE_QL_EXT_SOURCES` and
  `RKE_QL_EXT_HEADER` lists, the second reaching `rke_ql_ext` through
  `target_sources(... FILE_SET HEADERS)`, whose `BASE_DIRS` is `src/`, which is
  also what puts `<rke/...>` on the include path. `src/rke/common/CMakeLists.txt` does
  the same for `rke_common`. `src/rke/testsuite/CMakeLists.txt` and each
  `src/rke/benchmark/<workload>/CMakeLists.txt` and `src/rke/profile/<workload>/CMakeLists.txt`
  name every file. An unlisted header still compiles, so nothing will tell you it is
  missing.
- **Nothing under `external/` is compiled into one of our targets.** QuantLib's
  test helpers in `test-suite/utilities.hpp` are reachable only because the
  submodule's root sits on `ql_library`'s include path, and a source compiled this
  way has to be exempted from `rke::warnings` and clang-tidy by hand, since a
  warning on an upstream line nothing here may edit fails the build. The flat
  curve and volatility helpers live in `src/rke/common/FlatTermStructures.hpp`;
  the markets and the reference date the tests, benchmarks and profiles share in
  `src/rke/common/MarketData.hpp` and `src/rke/common/StepCacheMarkets.hpp`, the
  instruments in `src/rke/common/BonusClassicOptionSetup.hpp`,
  `src/rke/common/BarrierOptionSetup.hpp` and
  `src/rke/common/SwapPortfolioSetup.hpp`.

## 2. Task Guides

Task-specific detail lives in [`.agents/`](.agents/README.md). Read one when the
task calls for it:

| Read this                                                                | When                                                                                                                  |
| ------------------------------------------------------------------------ | --------------------------------------------------------------------------------------------------------------------- |
| [`.agents/build-and-test.md`](.agents/build-and-test.md)                 | You need build options, targets, single test invocations, local clang-tidy/clang-format runs, or the CI workflow map. |
| [`.agents/extending-rke-ql-ext.md`](.agents/extending-rke-ql-ext.md)     | You add or document an instrument, payoff, pricing engine, or test in `src/rke/`.                                     |
| [`.agents/benchmarking.md`](.agents/benchmarking.md)                     | You add, change or run a benchmark.                                                                                   |
| [`.agents/profiling.md`](.agents/profiling.md)                           | You profile an executable under `src/rke/profile/`, or read a profile.                                                |
| [`.agents/changing-quantlib.md`](.agents/changing-quantlib.md)           | You change `external/QuantLib` itself to make it faster.                                                              |
| [`.agents/maintaining-agent-docs.md`](.agents/maintaining-agent-docs.md) | You edit this file or anything in `.agents/`.                                                                         |

## 3. Coding Conventions

### 3.1 Formatting and Includes

Source of truth: `.clang-format`.

- 4-space indent, 100-column limit, namespace indentation on, `T* p` and `T& x`,
  at most two consecutive blank lines.
- One merged, sorted include block in the order `"local"` → `<rke/...>` →
  `<ql/...>` → `<boost/...>` → standard headers.
- Formatting is **not** checked on pull requests — the workflow that applies
  clang-format runs weekly and on dispatch, never on a pull request. Run it
  yourself with clang-format 23: CI installs Homebrew's `llvm@23`, and another
  major may format the same tree differently.

### 3.2 Naming and Namespaces

- One namespace per component under `src/rke/`, shared by its subdirectories: the
  library in `RKE::QL::Ext`, the setup the tests, benchmarks and profiles share
  in `RKE::Common`, the CLI11 options the benchmarks and profiles share in
  `RKE::Cli`, benchmarks in `RKE::Benchmark`, the test suite in `RKE::TestSuite`,
  profile executables in `RKE::Profile`, examples in `RKE::Example`. Every name a file
  declares goes there, test cases and `BENCHMARK(...)` registrations included;
  only `main` stays global, which keeps `BENCHMARK_MAIN()` and `testsuite.cpp`
  outside. Nothing outside `src/rke/ql/ext` goes into `RKE::QL::Ext`.
- CMake targets follow the same directories: `rke_ql_ext`, `rke_common`,
  `rke_cli`, `rke_testsuite`, and one executable per workload directory:
  `rke_benchmark_<workload>` from `src/rke/benchmark/<workload>/`,
  `rke_profile_<workload>` from `src/rke/profile/<workload>/`,
  `rke_example_<workload>` from `src/rke/example/<workload>/`. A CTest name starts
  with its target's name; the `rke_` prefix is what the test presets filter on.
- Headers qualify `QuantLib::` in full. Implementation files put
  `using namespace QuantLib;` after the includes — which is why
  `google-build-using-namespace` is off in `.clang-tidy`.
- Types `PascalCase`, functions `lowerCamelCase`, data members with a trailing
  underscore, benchmark entry points `BM_PascalCase`.
- File names in `src/rke/` are `PascalCase`, apart from the entry point
  `testsuite.cpp`; the directories under it lowercase. Include guards are the bare file name
  uppercased (`BONUSCLASSICOPTION_HPP`), not a path; `llvm-header-guard` is off
  for that reason.
- `[[nodiscard]]` on value accessors.

### 3.3 QuantLib Idioms

- Ownership through `QuantLib::ext::shared_ptr`, `ext::make_shared`,
  `ext::dynamic_pointer_cast`, not the `std::` spellings.
- Errors through `QL_REQUIRE`, `QL_ENSURE`, `QL_FAIL`, `QL_ASSERT`, never a raw
  `throw`. `NOT_IMPLEMENTED_FAILURE()` from `src/rke/ql/ext/Errors.hpp` for an
  override that is not implemented.
- `Null<Real>()` and friends are the "not given" sentinel, checked in
  `arguments::validate()`.

### 3.4 clang-tidy

`.clang-tidy` enables `*` and then disables an explicit list, grouped by why:
families that cannot fire here or only duplicate another check, checks the
QuantLib idiom forbids satisfying, checks that contradict one we keep, and style
this project decided against. A check that fires and is not on that list is a
real finding: fix it, or silence it with a targeted `// NOLINT(<check>)` carrying
a reason. Adding a check to the disabled list is its own commit. Every entry in
that list needs a trailing comma — the file says so, because clang-tidy splits on
commas.

Relax a check where the thing forcing it lives, not at the root.
`src/rke/benchmark/.clang-tidy` sets `InheritParentConfig: true` and drops only the
two checks the benchmark fixtures force, so `src/rke/ql/ext` keeps running
everything. A new directory that needs an exception gets its own file the same
way.

`CheckOptions` comes from QuantLib's `.clang-tidy`: without
`modernize-make-shared.MakeSmartPtrFunction` the checks point at the `std::`
spellings that "QuantLib Idioms" forbids. `FormatStyle: file` hands every applied
fix to clang-format, which is what keeps `--fix` from leaving an inserted brace in
column 0.

## 4. Build and Test — Quick Start

```bash
git submodule update --init --recursive
cmake --workflow release      # configure, build and test in one step
```

The three steps separately, when you want only one of them:

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
```

The test presets filter on `^rke_`, so that runs the extension tests only.
QuantLib's own suite is still built (`QL_BUILD_TEST_SUITE=ON`) and still
reachable with `ctest --preset release -R quantlib` — a command-line `-R`
overrides the preset's filter. Options, targets, single test cases and the CI map
are in
[`.agents/build-and-test.md`](.agents/build-and-test.md).

## 5. Pitfalls

### 5.1 The Valuation Test Is a Regression Lock, Not a Reference Price

`testBonusClassicOptionValuation` pins `MCBonusClassicEngine` to
`119.59926159811715` at `1e-8`. The low-discrepancy sequence is deterministic for
a fixed seed, sample count and time grid, so that number is the engine's own
output and nothing more. Any change to the engine, the grid or the sample count
moves it: re-derive it and say in the commit why it moved. Never widen the
tolerance or paste a fresh number to make the test green.

The externally checkable claim is `testBonusClassicOptionReplication` —
`AnalyticBonusClassicEngine`, asset leg plus a down-and-out put priced by
`AnalyticBarrierEngine`, with the Broadie-Glasserman-Kou continuity correction
for discrete monitoring, at `1e-4`.
New pricing code needs a test of that second kind as well, with a named reference
and a tolerance justified in a comment.

### 5.2 The Fixture Owns the Global State

`TestSuiteFixture` holds a `QuantLib::SavedSettings` and asserts on teardown that
`IndexManager` histories are empty. So no test case needs its own
`SavedSettings`, assigning `Settings::instance().evaluationDate()` inside a case
is fine, and a case that sets fixings must clear them itself. The assertion is on
the names `IndexManager` holds, not on the fixings under them, because that is all
its public interface offers — and `getHistory()` inserts an empty entry although it
is `const`, so a case that only reads a fixing has to clear it too.

### 5.3 Lazy Evaluation

`Instrument::NPV()` returns the result cached by the last
`performCalculations()` and re-runs the engine only after an observed dependency
notified a change. An engine must `registerWith()` everything its price depends
on — `MCBonusClassicEngine` registers with its process — and a value copied at
construction will never invalidate the cache. In a benchmark loop this bites at
once; see [`.agents/benchmarking.md`](.agents/benchmarking.md).

### 5.4 The google-benchmark Loop Trips the Static Analyzer

`for (const auto _ : state)` reads as a dead store, so every such loop carries
`// NOLINT(clang-analyzer-deadcode.DeadStores)`. Keep it on new ones.

### 5.5 Quant Claims Need Their Conventions Spelled Out

Day count, calendar, business-day convention, compounding and the discounting
curve are never implied. The existing tests state them (`Actual360`, a
`NullCalendar` flat vol, an explicit evaluation date); a new one has to as well,
or the number it checks means nothing.

## 6. Validation Checklist

Before finishing a change:

- [ ] `cmake --build --preset release` is clean — warnings are errors.
- [ ] `ctest --preset release` passes.
- [ ] New behaviour has a test; new pricing code has both a regression lock and
      an independent check, as under "The Valuation Test Is a Regression Lock".
- [ ] Every new `.cpp` and `.hpp` is listed in the owning `CMakeLists.txt`, and
      every new target links `rke::warnings`.
- [ ] Every new benchmark has a `BENCHMARK(...)` registration next to its function.
- [ ] Errors go through the `QL_*` macros, ownership through `ext::shared_ptr`.
- [ ] Numerical tolerances are justified, and the conventions behind a price are
      stated, as under "Quant Claims Need Their Conventions Spelled Out".
- [ ] `clang-format` has been run over the touched files: ours whole,
      `external/QuantLib` on the changed lines only.
- [ ] `git submodule status` shows no pointer moved unintentionally, and
      `external/QuantLib` only to a commit pushed to `ralfkonrad/QuantLib`.
