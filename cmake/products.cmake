# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Thu Tran (TMT Electronic)
# Product profiles: which modules one app bundle carries and how it is named.
# Platform-neutral (no APPLE/WIN32 logic) so the Windows host can reuse it.
set(TMT_ALL_MODULES pulse clip snap rec mic cam wave sweep term break cal)
# hub = TMT Utilities: no modules, lists the installed module apps (modules/hub).
set(TMT_PRODUCT "hub" CACHE STRING "Product profile: hub or one module name")
# Build dirs configured before the Hub cache the removed "all" product: move them to "hub".
if(TMT_PRODUCT STREQUAL "all")
  set(TMT_PRODUCT "hub" CACHE STRING "Product profile: hub or one module name" FORCE)
  message(STATUS "TMT_PRODUCT=all was removed; using hub (TMT Utilities is now the Hub)")
endif()
if(NOT CMAKE_SCRIPT_MODE_FILE)   # no cache in `cmake -P` (tests/check_products.cmake)
  set_property(CACHE TMT_PRODUCT PROPERTY STRINGS hub ${TMT_ALL_MODULES})
endif()

# App-layer code a product borrows from another module without carrying that module
# (app/macos/CMakeLists.txt: tmt_app_<set>_sources). Rec uses Snap's area/window picker only.
set(_tmt_shares_rec snap_overlay)

function(tmt_resolve_product product)
  get_filename_component(_root "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
  if(product STREQUAL "hub")
    set(modules)
    set(name "TMT Utilities")
    set(bundle "com.tmt.utilities")
    set(slug "utilities")
  else()
    list(FIND TMT_ALL_MODULES "${product}" _at)
    if(_at EQUAL -1)
      message(FATAL_ERROR "TMT_PRODUCT must be hub or one of: ${TMT_ALL_MODULES}; got '${product}'")
    endif()
    set(modules ${product})
    string(SUBSTRING "${product}" 0 1 _first)
    string(TOUPPER "${_first}" _first)
    string(SUBSTRING "${product}" 1 -1 _rest)
    set(name "TMT ${_first}${_rest}")
    set(bundle "com.tmt.utilities.${product}")   # one family with the Hub (com.tmt.utilities)
    set(slug "${product}")
  endif()
  set(shared ${_tmt_shares_${product}})
  set(icon "${_root}/assets/icons/macos/${product}/AppIcon.icns")
  if(NOT EXISTS "${icon}")
    set(icon "${_root}/assets/icons/macos/AppIcon.icns")
  endif()
  # Quoted: the hub's empty list must still set the variable (unquoted it would unset it).
  set(TMT_PRODUCT_MODULES "${modules}" PARENT_SCOPE)
  set(TMT_PRODUCT_SHARED "${shared}" PARENT_SCOPE)
  set(TMT_PRODUCT_NAME "${name}" PARENT_SCOPE)
  set(TMT_PRODUCT_BUNDLE_BASE "${bundle}" PARENT_SCOPE)
  set(TMT_PRODUCT_ICON "${icon}" PARENT_SCOPE)
  # Release file stem is tmt-<slug> (cmake/release.cmake).
  set(TMT_PRODUCT_SLUG "${slug}" PARENT_SCOPE)
endfunction()
