<!--
SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
SPDX-License-Identifier: MIT
-->

# What the Thread-Safe Observer Costs on a Swap Portfolio

The instructions `QL_ENABLE_THREAD_SAFE_OBSERVER_PATTERN` adds to building, relinking, repricing
and bootstrapping, and where they go. This is the baseline for changes to QuantLib's
`ql/patterns/observable.{hpp,cpp}`; none is made here.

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

Both builds print the same result to 17 digits for every operation. Only instructions (Ir) are
quoted: wall-clock times on this machine are too noisy, and callgrind runs one thread at a time, so
nothing here says anything about lock contention.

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

## 4. What This Points To

Read from the code; no change has been tried:

- A registration is stored three times: in `Observable::observers_`, as a slot of the
  `boost::signals2` signal, and in the signal's map of connections. `observers_` alone already holds
  the `shared_ptr` to the proxy that a notification needs.
- A notification locks twice per observer, the slot's connection and then the proxy, and locks the
  slot's tracked `weak_ptr` in between, which keeps only the proxy alive.
- What stops a notification from reaching a destroyed observer is `Proxy::update()`, not the signal.
  It locks the observer's own `weak_ptr`, which fails once the last `shared_ptr` is gone. The proxy's
  mutex and `active_` flag keep the raw pointer valid until then, but are not enough alone:
  `active_` is cleared in `~Observer`, after the derived destructors. `GarbageCollectionTests` fail
  without the `weak_ptr`.
- Every `Observable` allocates its signal in the constructor, and `Observer` creates its proxy with
  `std::make_unique` and converts it to a `shared_ptr`, which allocates twice.

Whatever replaces the signal has to keep what it provides: observers may register and unregister
while a notification is running, from the same thread or another one, and an observer that
unregisters before its turn is not notified.
