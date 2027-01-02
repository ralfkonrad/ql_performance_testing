<!--
SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
SPDX-License-Identifier: MIT
-->

# Build and Test

Companion to [`AGENTS.md`](../AGENTS.md), which carries only the four commands
needed most often. This file holds the options, targets, targeted test
invocations, lint runs, and the CI map.

## 1. Prerequisites

- The submodules: `git submodule update --init --recursive`. Nothing configures
  without them — `external/CMakeLists.txt` adds both as subdirectories.
- Boost, resolved by `find_package(Boost CONFIG REQUIRED)`. On Linux and macOS
  CI installs it with Homebrew; on Windows the setup action installs the
  SourceForge MSVC binaries and exports `Boost_DIR`.
- CMake 4.0 or newer — `CMakeLists.txt` sets that floor.
- Ninja — every preset uses it as the generator.

## 2. Presets

`CMakePresets.json` defines `debug`, `release`, `profile` and `clang-tidy`, plus a
`<preset>-thread-safe-observer` twin of the first three. All inherit a hidden `default`
that sets

- `RKE_COMPILE_WARNING_AS_ERROR=ON`
- `QL_BUILD_TEST_SUITE=ON`
- `QL_BUILD_EXAMPLES=OFF`
- `QL_ENABLE_PARALLEL_UNIT_TEST_RUNNER=OFF`
- `QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN=OFF`

and puts the binary tree in `build/<presetName>`. `build/` and
`CMakeUserPresets.json` are both git-ignored, so local overrides belong in the
latter rather than in `CMakePresets.json`.

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
```

`workflowPresets` chains the same three under one name, which is what to reach
for when you want all of them:

```bash
cmake --workflow release
```

The `debug` workflow stops after the build; `ctest --preset debug` runs its tests.

Add `-DCMAKE_CXX_STANDARD=20` (or `23`) to the configure step to reproduce the
other CI legs. A workflow preset takes no such flag, so the standards other than
the default need the three steps separately.

Every preset sets `CMAKE_EXPORT_COMPILE_COMMANDS`, so each binary dir carries the
`compile_commands.json` clangd wants.

`clang-tidy` inherits `debug` and adds `RKE_USE_CLANG_TIDY=ON`, in `build/clang-tidy`
so that no ordinary debug tree carries `CMAKE_CXX_CLANG_TIDY`. It also pins
`CMAKE_CXX_COMPILER=clang++`, because clang-tidy reads the flags of whatever compiler
configured the tree and the default here is g++. It is report-only:
`--fix` is passed on the command line, never stored in the preset. It has no test
preset and no workflow preset, because linting runs no tests and the fixing form
needs a `-D` that `cmake --workflow` refuses.

`profile` inherits `release` and adds `RKE_PROFILING=ON`, in `build/profile`: same
optimisation, plus the debug info and frame pointers a profiler needs. Its recipes are
in [`profiling.md`](profiling.md).

The `-thread-safe-observer` twins differ from their namesakes in
`QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN=ON` and nothing else, so compare the two for the
cost of the switch. It comes from a hidden mixin that must stand first in `inherits`:
on a conflict the earlier preset wins, and `default` sets the switch `OFF`. Never flip
the switch with `-D` in an existing tree, which rebuilds nearly all of it. The test
presets skip QuantLib's observer tests, some of which exist only under the switch:

```bash
./build/release-thread-safe-observer/external/QuantLib/test-suite/quantlib-test-suite \
    --log_level=message --run_test=QuantLibTests/ObservableTests
```

`RkeQLExtTestSuite/GarbageCollectionTests` plays a garbage collector that destroys observers
while they are notified, the case the switch is there for. Its forced-timing cases run in
every preset and expect the plain observer to go wrong; the one that destroys swaps during
relinks exists only in the `-thread-safe-observer` presets, since the plain observer may
crash on it.

## 3. Options

From `CMakeLists.txt`:

- `RKE_COMPILE_WARNING_AS_ERROR` — default `ON`. Read once by
  `src/CMakeLists.txt`, which sets `CMAKE_COMPILE_WARNING_AS_ERROR` for every
  target below it.
- `RKE_USE_CLANG_TIDY` — default `OFF`. Set at configure time; the
  `CMAKE_CXX_CLANG_TIDY` assignment lives in `src/CMakeLists.txt`, so only our own
  targets are analysed.
- `RKE_PROFILING` — default `OFF`. Read by `cmake/Profiling.cmake`, which the top
  level includes before `external/` so QuantLib is built with the same flags.
- `RKE_CLANG_TIDY` — the binary, default `clang-tidy`.
- `RKE_CLANG_TIDY_OPTIONS` — extra arguments, e.g. `--fix`.
- `CMAKE_CXX_STANDARD` — default `17`, configure fails below it.
- `Boost_USE_STATIC_LIBS`, `Boost_USE_STATIC_RUNTIME` — default to `ON` on
  Windows only.

From `external/CMakeLists.txt`:

- `BUILD_SHARED_LIBS` — default `OFF`, so QuantLib is linked statically on every
  platform. QuantLib alone would default it to `ON` on UNIX; `ON` fails under MSVC.

QuantLib's own `QL_*` options are also available, since it is configured as a
subdirectory.

## 4. Targets

Paths are relative to the preset's binary dir, `build/release`, which mirrors the
source tree.

| Target                     | Kind                  | Lands at                                                |
| -------------------------- | --------------------- | ------------------------------------------------------- |
| `rke_ql_ext`               | static library        | `src/rke/ql/ext/librke_ql_ext.a`                        |
| `rke_common`               | static library        | `src/rke/common/librke_common.a`                        |
| `rke_cli`                  | header-only library   | nothing; its headers are under `src/rke/cli/`           |
| `rke_testsuite`            | Boost.Test executable | `src/rke/testsuite/rke_testsuite`                       |
| `rke_benchmark_<workload>` | google-benchmark exe  | `src/rke/benchmark/<workload>/rke_benchmark_<workload>` |
| `rke_profile_<workload>`   | profile executable    | `src/rke/profile/<workload>/rke_profile_<workload>`     |
| `rke_example_<workload>`   | example executable    | `src/rke/example/<workload>/rke_example_<workload>`     |

`cmake --build --preset release` also builds QuantLib and QuantLib's own test
suite. To skip that, build one target: `--target rke_testsuite`.

## 5. Running Tests

CTest knows `quantlib_test_suite`, `rke_testsuite`, one
`rke_benchmark_<workload>` per benchmark executable (a one-iteration dry run) and,
per profile executable, one single-iteration smoke run per mode, path generation,
engine and operation, such as `rke_profile_bonusclassicoption_discrete`,
`rke_profile_bonusclassicoption_discrete_uncached`,
`rke_profile_bonusclassicoption_fd_continuous`,
`rke_profile_barrieroption_continuous` and `rke_profile_swapportfolio_relink`, plus
`rke_profile_bonusclassicoption_mc_without_samples`,
`rke_profile_bonusclassicoption_fd_with_path_generation`,
`rke_profile_barrieroption_without_samples`,
`rke_profile_swapportfolio_build_without_swaps` and
`rke_profile_swapportfolio_bootstrap_with_swaps`, which pass on the refusal's
message, and one smoke run per example executable on its defaults,
`rke_example_bonusclassicoption`, plus
`rke_example_bonusclassicoption_bonus_level_at_barrier` and
`rke_example_bonusclassicoption_refused_row`, which pass on the refusal's message too.
The first is QuantLib's full suite and dominates the runtime, so the hidden
`default` test preset carries `filter.include.name` `^rke_` and every visible
preset inherits it:

```bash
# the extension tests, the benchmark dry run and the profile smoke runs
ctest --preset release

# QuantLib's own suite: a command-line -R overrides the preset's filter
ctest --preset release -R quantlib
```

Boost.Test arguments go to the executable directly:

```bash
BIN=build/release/src/rke/testsuite/rke_testsuite

# everything, with the per-case messages the CTest entry also asks for
$BIN -l message

# one suite
$BIN -l message --run_test=RkeQLExtTestSuite/BonusClassicOptionTests

# one case
$BIN -l message \
    --run_test=RkeQLExtTestSuite/BonusClassicOptionTests/testBonusClassicPayoff

# what the binary actually contains, when a path above stops matching
$BIN --list_content
```

`RkeQLExtTestSuite` is the outer `BOOST_FIXTURE_TEST_SUITE` in
`src/rke/testsuite/BonusClassicOption.cpp`, not the `BOOST_TEST_MODULE` name in
`src/rke/testsuite/testsuite.cpp`.

## 6. Linting Locally

clang-tidy through its own preset, which builds in `build/clang-tidy` so the main
tree keeps its cached objects:

```bash
cmake --preset clang-tidy
cmake --build --preset clang-tidy
```

To rewrite the sources, add `--fix` at configure time — the preset leaves it out so
that no one gets it by accident:

```bash
cmake --preset clang-tidy -DRKE_CLANG_TIDY_OPTIONS=--fix
cmake --build --preset clang-tidy -j 1
```

`-j 1` is not a suggestion: `--fix` rewrites headers shared between translation
units, and parallel jobs corrupt each other's edits. It is the fixing run that
needs it, which is why the preset does not set `jobs`.

The workflow runs exactly this, plus `-DCMAKE_CXX_COMPILER=clang++`; the preset
names no compiler, so it still configures under AppleClang and MSVC.

clang-format is not wired into the build. Run it over the touched files only, and
never over `external/` — `.clang-format-ignore` excludes it, and CI uses Homebrew's
`llvm@23`, past the 18 that file needs:

```bash
clang-format -i rke/ql/ext/instruments/BonusClassicOption.cpp
```

## 7. CI Map

Everything is under `.github/workflows/`.

| Workflow                         | Triggers                                                             | Notes                                                 |
| -------------------------------- | -------------------------------------------------------------------- | ----------------------------------------------------- |
| `cmake-and-ctest.yml`            | push to `master`, every pull request, nightly 00:33 Berlin, dispatch | The only workflow that gates a pull request.          |
| `cmake-and-ctest-weekly.yml`     | weekly, Sundays 01:23 Berlin, dispatch                               | Extended matrix. Gates nothing, writes no cache.      |
| `clang-format-lint.yml`          | weekly, Mondays 02:23 Berlin, dispatch                               | Opens a pull request with the fixes.                  |
| `clang-tidy.yml`                 | weekly, Mondays 02:23 Berlin, dispatch                               | Opens a pull request with the fixes.                  |
| `codeql.yml`                     | weekly, Mondays 04:23 Berlin, dispatch                               | Autobuild repeats the whole Ubuntu build, uncached.   |
| `delete_workflow_caches.yml`     | pull request closed, branch deleted, dispatch                        | Keeps the shared 10 GB cache quota clear.             |
| `prune_ccache_entries.yml`       | nightly 03:33 Berlin, dispatch                                       | Thins `master`'s compiler caches; `dry-run` input.    |
| `build-with-quantlib-latest.yml` | nightly 01:43 Berlin, dispatch                                       | Ubuntu gcc C++17 against `lballabio/QuantLib` master. |

The nightly matrix is six runner/compiler rows — macOS/clang, Ubuntu x64 and
Ubuntu arm64 each with clang and gcc, and Windows/MSVC — at C++17, 20 and 23,
release only: eighteen legs. A push to `master` and a dispatch build the same
eighteen; a pull request builds the six rows at C++17 only, so a break specific
to C++20 or 23 surfaces after the merge. Before merging a change likely to cause
one, a QuantLib bump above all, ask for a dispatch on the branch. `ci-gate`
collapses the legs into the single status the branch ruleset requires; it runs
`if: always()`, so a failing leg cannot slip through as a skipped check.

Compiler caches (ccache, sccache on Windows) are keyed on
os-arch-compiler-compilerversion-standard and are written back **only** from
`master`. The version segment is a digest of what the compiler prints for
itself, because both caches hash the compiler into every object key and every
compiler here comes from the runner image: without it, an image that ships a new
toolchain costs a leg its whole cache and then leaves two toolchains' objects in
one entry. A retired toolchain's key simply stops being refreshed, which is what
`prune_ccache_entries.yml` already collects after 30 days. A topic
branch restores `master`'s entry but never writes one, so its build times are not
comparable with master's.

Every `master` run writes a new timestamped entry per key rather than replacing
one, so `prune_ccache_entries.yml` keeps the newest per key and deletes the rest.
It also deletes the survivor once nothing has refreshed that key for 30 days: a
key only stops being refreshed when the leg writing it is gone, and its entry
then holds quota no build can restore from. Dispatch it with `dry-run` to see
what it would remove.

`cmake-and-ctest-weekly.yml` is the hunt for what eighteen warm legs cannot see.
It runs Sunday at 01:23 Berlin in three groups. `images` builds ten runner
images at C++17 and 23 with the compiler each one ships, four of them also
nightly images and there as controls. It builds `windows-2025` a second time
with `clang++`, for which CMake leaves `MSVC` false: a Windows setting under
`if (MSVC)` is missing there, and no `cl` leg can tell. `compilers`
builds gcc 13–15 and clang 19–22 on `ubuntu-26.04` at C++23 with
`QL_BUILD_TEST_SUITE=OFF`, because that group asks whether the code compiles,
and dropping QuantLib's suite is what makes it cheap. `config` builds five
configurations the nightly holds fixed — a Debug build, ASan and UBSan,
`_GLIBCXX_ASSERTIONS`, QuantLib's session, observer and indexed-coupon
switches together, and the observer switch alone through
`release-thread-safe-observer`. Every `images` and `config` leg also runs
QuantLib's own suite, `ctest --preset <preset> -R quantlib`, which nothing else in
CI does.

Dispatch it with the `group` input to run one of the three alone; that is the
cheapest way to check a change to it. Two properties are load-bearing:

- **It writes no compiler cache.** A scheduled run is on `refs/heads/master`, so
  the nightly's `save-ccache` gate would evaluate true here, and thirty-four more
  entries would both evict the nightly's against the 10 GB quota and outlive
  `prune_ccache_entries.yml`, which retires a key only after 30 days without a
  refresh. Every job passes `save-ccache: 'false'` literally.
- **It gates nothing.** It has no `ci-gate` job and its own concurrency group. A
  failing run opens one issue titled "Weekly extended matrix is failing",
  updates it on the next failure, and closes it once a run with all three groups
  green comes in.

`windows-11-arm` is deliberately absent: the setup action installs Boost on
Windows from the SourceForge MSVC binaries, which exist for x86 only. Three
parts of the setup action exist for this workflow — the `cxx-apt-package` input,
which installs a named gcc or clang before anything reads a compiler version, a
step that installs a newer CMake when an image ships below the 4.0 floor, and one
that upgrades LLVM for `clang++` on Windows, because Visual Studio's standard
library rejects a Clang older than it was built for, and the image's can be.

`build-with-quantlib-latest.yml` runs `cmake --workflow release` on one leg —
`ubuntu-26.04`, gcc, C++17 — after checking out `lballabio/QuantLib` `master`
inside the job. The checkout never reaches a commit: the submodule pointer is
still moved by hand, and the fork the submodule tracks may not have that commit
yet. It gates nothing and writes no cache. A failing run opens one issue titled
"Build with the latest QuantLib master is failing", which names the upstream
commit it built against, and closes the issue on the next green run. A red run
is a heads-up for the next bump, not a defect on `master`.

`clang-format-lint.yml` and `clang-tidy.yml` open a pull request with whatever
they changed, which is why neither has a push or `pull_request` trigger. They
run weekly on Monday at 02:23 Europe/Berlin — `schedule` takes an IANA
`timezone`, so that hour holds across DST — and `create-pull-request` reuses one
branch each, so a run updates its open pull request rather than opening another.
**Ask before dispatching one**; never start a run on your own initiative. Both also
need the repository setting "Allow GitHub Actions to create and approve pull
requests", which is on and has to stay on: no `permissions:` block can grant it, and
with it off their last step fails however the workflow is triggered.

`codeql.yml` runs on Monday at 04:23 Berlin, past the nightly build and the ccache
prune and clear of the 02:23 the two lint workflows share. Our targets link the
submodules, so QuantLib and google-benchmark are compiled under the tracer and land
in the database whatever we do, and GitHub's path filters are ignored for a language
that is built; `filter-sarif` therefore drops every result under `external/` between
`analyze` and `upload-sarif`, which is what keeps the Security tab to our own code.
The run page shows only that an upload happened, so each run also attaches the
filtered `cpp.sarif` as an artifact; the alerts themselves are under Security → Code
scanning, filtered by branch, and in the `code-scanning/analyses` API.

## 8. Source of Truth

When something above looks stale, verify against `CMakeLists.txt`,
`CMakePresets.json`, `cmake/WarningLevels.cmake`, `src/CMakeLists.txt`,
`src/rke/**/CMakeLists.txt`, `.clang-format`, `.clang-tidy`,
`.github/workflows/*.yml` and `.github/actions/setup/action.yml`.
