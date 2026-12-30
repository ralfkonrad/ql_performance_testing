# SPDX-FileCopyrightText: 2025 Ralf Konrad Eckel
# SPDX-License-Identifier: MIT

# GarbageCollection.cpp starts a thread. QuantLib looks for the library only under the options that
# need it, so not for the plain observer.
find_package(Threads REQUIRED)

add_executable(rke_testsuite
        testsuite.cpp
        CachedStepPathGenerator.cpp
        BonusClassicOption.cpp
        MarketData.cpp
        BarrierOption.cpp
        SwapPortfolio.cpp
        GarbageCollection.cpp
        ObserverRegistration.cpp
        TestSuiteFixture.hpp
)

target_link_libraries(rke_testsuite PRIVATE
        rke_ql_ext
        rke_common
        rke::warnings
        Threads::Threads
)

add_test(
        # The rke_ prefix is what the test presets filter on; rename it and
        # `ctest --preset release` runs nothing.
        NAME rke_testsuite
        COMMAND rke_testsuite -l message
)
