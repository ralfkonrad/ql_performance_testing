# SPDX-FileCopyrightText: 2026 Ralf Konrad Eckel
# SPDX-License-Identifier: MIT

add_executable(rke_profile_swapportfolio
        ProfileSwapPortfolio.cpp
)

target_link_libraries(rke_profile_swapportfolio PRIVATE
        rke_common
        rke_cli
        rke::warnings
)

# Smoke tests, not measurements: one iteration of each operation, on one swap per maturity instead
# of the production portfolio.
add_test(
        NAME rke_profile_swapportfolio_build
        COMMAND rke_profile_swapportfolio --operation build --iterations 1 --swaps 35
)

add_test(
        NAME rke_profile_swapportfolio_relink
        COMMAND rke_profile_swapportfolio --operation relink --iterations 1 --swaps 35
)

add_test(
        NAME rke_profile_swapportfolio_reprice
        COMMAND rke_profile_swapportfolio --operation reprice --iterations 1 --swaps 35
)

add_test(
        NAME rke_profile_swapportfolio_bootstrap
        COMMAND rke_profile_swapportfolio --operation bootstrap --iterations 1
)

# --swaps is required by the operations that read it and refused by the one that does not. Each test
# passes on the refusal's message, not on a failing exit code, which any other error would give.
add_test(
        NAME rke_profile_swapportfolio_build_without_swaps
        COMMAND rke_profile_swapportfolio --operation build --iterations 1
)

add_test(
        NAME rke_profile_swapportfolio_bootstrap_with_swaps
        COMMAND rke_profile_swapportfolio --operation bootstrap --iterations 1 --swaps 35
)

set_tests_properties(rke_profile_swapportfolio_build_without_swaps PROPERTIES
        PASS_REGULAR_EXPRESSION "--swaps is required with --operation build"
)

set_tests_properties(rke_profile_swapportfolio_bootstrap_with_swaps PROPERTIES
        PASS_REGULAR_EXPRESSION "--swaps does not apply to --operation bootstrap"
)
