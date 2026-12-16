cmake_minimum_required(VERSION 3.15)
project(Bilancio)

include(GenerateG3A)
include(FindGint)

set(SOURCES
  src/main.c
)
set(ASSETS)
set(ASSETS_fx)
set(ASSETS_cg)

add_executable(myaddin ${SOURCES} ${ASSETS} ${ASSETS_${FXSDK_PLATFORM}})
target_compile_options(myaddin PRIVATE -Wall -Wextra -Os)
target_link_libraries(myaddin Gint::Gint)

if("${FXSDK_PLATFORM}" STREQUAL "fx")
  generate_g1a(TARGET myaddin OUTPUT "Bilancio.g1a" NAME "Bilancio")
elseif("${FXSDK_PLATFORM}" STREQUAL "cg")
  generate_g3a(TARGET myaddin OUTPUT "Bilancio.g3a" NAME "Bilancio"
    ICONS assets-cg/icon-uns.png assets-cg/icon-sel.png)
endif()
