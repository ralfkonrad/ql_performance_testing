<!--
SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
SPDX-License-Identifier: MIT
-->

# What the Thread-Safe Observer Costs on a Swap Portfolio

The instructions `QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN` adds to building, relinking, repricing
and bootstrapping, and where they go. The first sections are the baseline, QuantLib with
`boost::signals2`; "Replacing the Signal" and "Run Times" measure the observer that does without it.

## 1. What Was Measured

| Item     | Value                                                                                                                    |
| -------- | ------------------------------------------------------------------------------------------------------------------------ |
| Revision | The commit that adds this file, QuantLib submodule at `20d59b6eb`                                                        |
| Build    | `profile` against `profile-thread-safe-observer`: `-O3 -g -fno-omit-frame-pointer`, Homebrew clang 23.1.8, C++17, static |
| Machine  | WSL2 laptop, no hardware counters                                                                                        |
| Tools    | valgrind 3.28.1, callgrind with `--toggle-collect` on the operation, see "Counting One Operation" in the profiling guide |
| Runs     | `rke_profile_swapportfolio --operation <operation> --swaps <swaps>`, two iterations less one                             |

The workload is `src/rke/common/SwapPortfolioSetup.cpp`, shaped after lballabio/QuantLib#973: 455
payer swaps on Euribor6M, 13 on each maturity from 1Y to 35Y, with 16,380 floating and 8,190 fixed
coupons. They share the index and a relinkable `ZeroCurve`; each has its own
`DiscountingSwapEngine`. `bootstrap` builds a `PiecewiseYieldCurve` on a 6M deposit and 35 swap
quotes. The conventions are in the header.

Both builds print the same result to 17 digits for every operation. Up to "Run Times" only
instructions (Ir) are quoted. They repeat exactly, which times on this machine do not, but callgrind
runs one thread at a time, so they say nothing about lock contention.

## 2. The Cost of the Switch

Per iteration, 455 swaps:

| Operation                  | Switch off | Switch on |   Added | Ratio |
| -------------------------- | ---------: | --------: | ------: | ----: |
| `build`, then destroy      |    317.0 M |   721.9 M | 405.0 M |  2.28 |
| `relink`, nothing repriced |     0.82 M |   11.65 M | 10.83 M | 14.18 |
| `reprice`, relink and NPVs |     52.0 M |    82.4 M |  30.4 M |  1.58 |
| `bootstrap`, then destroy  |     74.7 M |   118.7 M |  43.9 M |  1.59 |

The cost is a constant factor. Per swap, either side moves by about 2% at most from 35 to 4,550
swaps:

| Ir per swap   |  35 swaps | 455 swaps | 4,550 swaps |
| ------------- | --------: | --------: | ----------: |
| `build`, off  |   691,259 |   696,627 |     705,135 |
| `build`, on   | 1,578,066 | 1,586,678 |   1,593,787 |
| `relink`, off |     1,823 |     1,805 |       1,804 |
| `relink`, on  |    25,772 |    25,604 |      25,591 |

## 3. Where It Goes

**Notifying.** A relink notifies 17,291 observers: the index, 16,380 floating coupons, 455 engines
and 455 swaps. That is 48 Ir each with the switch off and 674 with it on. Of the 11.65 M, 69% is
`boost::signals2`, 20% locking and unlocking, about two mutexes per observer, and 7%
`Observer::Proxy::update()`. In `reprice`, `signals2` and the mutexes are 29.4 M of the 30.4 M
added.

**Registering and destroying.** `build` makes 67,795 registrations. The rows overlap, since
registering allocates:

| Per iteration of `build`                    | Switch off | Switch on |
| ------------------------------------------- | ---------: | --------: |
| `Observer::registerWith`, inclusive         |     44.2 M |   258.8 M |
| the same per registration                   |        652 |     3,818 |
| `Observable::unregisterObserver`, inclusive |     26.4 M |    53.6 M |
| calls to `malloc`                           |    205,583 | 1,030,043 |
| `malloc` and `free`, inclusive              |     67.4 M |   288.6 M |

`malloc` and `free` are 55% of what the switch adds to `build`. Constructing the 26,845
`Observable`s takes 54.2 M, 2,019 Ir each, since every one allocates its signal at once, observed or
not.

**Disconnecting.** Only `bootstrap` calls `simplifyNotificationGraph`: 3.9 M per iteration with the
switch off, 11.9 M with it on.

## 4. Replacing the Signal

A registration was stored three times: in `Observable::observers_`, as a slot of the signal, and in
the signal's map of connections. `observers_` alone holds the `shared_ptr` to the proxy that a
notification needs. The branch `observer-without-signals2` of `ralfkonrad/QuantLib` therefore drops
the signal and walks a copy of `observers_`, without holding a lock. Only if a registration has
changed since the walk began does it look an observer up again before calling it. Two ways to make
the copy were measured:

- **Copy per notification:** a new vector every time.
- **Cached snapshot:** an immutable vector, kept until a registration changes. The branch uses this
  one.

Ir per iteration, 455 swaps, QuantLib at `0e8c236f7`, everything else as above. This is the third
iteration less the second, since the second `reprice` still builds snapshots:

| Operation   | Switch off | `signals2` | Copy per notification | Cached snapshot | Snapshot to off |
| ----------- | ---------: | ---------: | --------------------: | --------------: | --------------: |
| `build`     |    317.0 M |    723.1 M |               356.1 M |         356.2 M |            1.12 |
| `relink`    |     0.82 M |    11.65 M |                3.72 M |          2.66 M |            3.24 |
| `reprice`   |     52.0 M |     82.4 M |                61.8 M |          57.6 M |            1.11 |
| `bootstrap` |     74.7 M |    118.6 M |                81.6 M |          81.2 M |            1.09 |

The snapshot column includes one more change: if an `update()` throws, the others are still notified
before the error is raised, as with the switch off. With `signals2`, and in the column before, the
first exception ends the notification. This costs 0.2% of a relink and 0.3% of a reprice.

- With the switch off, the counts are the same as before, and all builds print the same 17 digits.
- The cost per swap stays constant from 35 to 4,550 swaps: 5,889 and 5,847 Ir for a relink, 776,870
  and 791,659 for a build.
- The snapshots cost 8.7 M once, the first time priced coupons are notified. That `reprice` takes
  66.0 M, against 61.8 M with a copy per notification; from the next one on the snapshot is cheaper.
- Peak heap after three repricings is 23.7 MB, against 22.1 MB with a copy per notification, 54.9 MB
  with `signals2` and 16.5 MB with the switch off.

One thing does change: `signals2` notified observers in the order they had registered. Now the order
is that of the proxies' addresses, as the plain observer uses the addresses of its observers.

`GarbageCollectionTests` and `ObserverRegistrationTests` guard what the signal provided: observers
may register and unregister while a notification is running, from the same thread or another one,
and an observer that unregisters before its turn is not notified.

## 5. Run Times

`rke_benchmark_swapportfolio` in the `release` build and its `-thread-safe-observer` twin, on an
i9-13950HX under WSL2 on mains power, `signals2` against the cached snapshot. Each figure is the
median of 20 runs, the builds taking turns in random order. Quote the ratios rather than the times:
with the laptop not on full power the times were up to 61% higher, and the speedups differed by up
to 26%.

**One thread**, CPU time on one core:

| Operation   | Switch off | `signals2` | Cached snapshot | Speedup | Snapshot to off |
| ----------- | ---------: | ---------: | --------------: | ------: | --------------: |
| `build`     |    20.5 ms |   104.9 ms |         24.0 ms |     4.4 |            1.17 |
| `relink`    |    0.19 ms |    2.12 ms |         0.36 ms |     5.9 |            1.89 |
| `reprice`   |    4.10 ms |   13.25 ms |         4.81 ms |     2.8 |            1.17 |
| `bootstrap` |    5.27 ms |   10.77 ms |         5.81 ms |     1.9 |            1.10 |

Every speedup is larger than the ratio of the instructions, which is 2.0, 4.4, 1.4 and 1.5 in the
same order. Cache misses are a likely reason, given the smaller heap, but were not counted. With the
switch off, where the observer is the same, the two QuantLib revisions are within 2% of each other.
gcc 16 instead of clang gives speedups of 3.7, 5.5, 2.7 and 1.7.

**With a collector**, `SwapPortfolioCollect`: another thread destroys 455 swaps while this one
relinks the curve they share with 455 live ones. Wall-clock time on two cores, the slowest relink
being that of one collection:

| Per collection        | `signals2` | Snapshot | Speedup | `signals2`, earlier | Snapshot, earlier | Speedup |
| --------------------- | ---------: | -------: | ------: | ------------------: | ----------------: | ------: |
| The collection        |    63.6 ms |  26.6 ms |     2.4 |            143.0 ms |           26.6 ms |     5.4 |
| A relink before it    |     6.2 ms |   1.2 ms |     5.1 |             13.2 ms |            1.3 ms |    10.0 |
| A relink during it    |     6.3 ms |   5.8 ms |     1.1 |             26.0 ms |            6.1 ms |     4.2 |
| The slowest during it |     9.2 ms |   8.7 ms |    1.05 |             82.5 ms |            9.8 ms |     8.4 |

"Earlier" means that another 455 swaps on the same curve were destroyed just before. `signals2` only
marks their slots as disconnected and removes them later, so it still holds them. That is what slows
it down: in a separate run a relink during the collection took 23 ms, but only 8 ms with the earlier
swaps on a curve and index of their own.

Without earlier swaps the snapshot gains little on the relinks during a collection, and with gcc
nothing: there the slowest one took 9% longer than with `signals2`, in every run. The other speedups
with gcc are close to those of clang.

Not measured: the Java and C# bindings, and several threads that notify at once.

## 6. What Is Left

Read from the code and the profile; no change has been tried:

- A relink takes 154 Ir per observer, against 48 with the switch off. 44% of it is locking and
  unlocking, nearly all of it the proxy's own mutex.
- What stops a notification from reaching a destroyed observer is `Proxy::update()`. It locks the
  observer's own `weak_ptr`, which fails once the last `shared_ptr` is gone. The proxy's mutex and
  `active_` flag keep the raw pointer valid until then, but are not enough alone: `active_` is
  cleared in `~Observer`, after the derived destructors. `GarbageCollectionTests` fail without the
  `weak_ptr`.
- During a collection a relink takes almost five times as long as before it, 5.8 ms against 1.2 ms.
  The cause was not looked for. One candidate: once an observer has unregistered, the walk looks up
  all those still to come, under the lock the collector needs too.
- `Observer` creates its proxy with `std::make_unique` and converts it to a `shared_ptr`, which
  allocates twice.
