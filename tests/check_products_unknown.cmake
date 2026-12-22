# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Script-mode test: an unknown product must fail configure (registered WILL_FAIL).
include(${SRC}/cmake/products.cmake)
tmt_resolve_product(nope)
