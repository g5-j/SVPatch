cmake_minimum_required(VERSION 3.18)
project(SVPatch LANGUAGES C CXX ASM)

# C++20 required by LSPlant/DexBuilder
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Global hardening/size flags (kept warning-light: vendored code must not
# trip -Werror; strict warnings are enabled per-target on SVPatch only)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -fvisibility=hidden -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections")

set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O2 -DNDEBUG")

set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--gc-sections -Wl,--exclude-libs,ALL")

# ---------------------------------------------------------------------------
# Dobby (inline hooker used by LSPlant to hook ART internals during Init)
# ---------------------------------------------------------------------------
set(DOBBY_GENERATE_SHARED OFF CACHE INTERNAL "" FORCE)
set(DOBBY_DEBUG OFF CACHE INTERNAL "" FORCE)
# builtin-plugin/SymbolResolver is not vendored (submodule omitted);
# nothing here uses DobbySymbolResolver — ART symbols resolve via ElfImg.
set(Plugin.SymbolResolver OFF CACHE INTERNAL "" FORCE)
add_subdirectory(dobby) # -> dobby_static
if(TARGET dobby) # shared lib is built unconditionally at this Dobby tag
  set_target_properties(dobby PROPERTIES EXCLUDE_FROM_ALL TRUE)
endif()

# ---------------------------------------------------------------------------
# LSPlant (ART Java method hooking engine, v5.1, plain-header flavor)
# ---------------------------------------------------------------------------
set(LSPLANT_BUILD_SHARED OFF CACHE INTERNAL "" FORCE)
add_subdirectory(lsplant) # -> lsplant_static (links dex_builder_static/z/log)

# ---------------------------------------------------------------------------
# SVPatch module
# ---------------------------------------------------------------------------
set(SVPATCH_SOURCES
    SVPatch.cpp
    svpatch_lsplant.cpp
    elf_util.cpp
    hooks/signature_verification.cpp
    hooks/apk_verifier.cpp
    hooks/downgrade_bypass.cpp
    hooks/package_manager.cpp
)

add_library(SVPatch SHARED ${SVPATCH_SOURCES})

# Vendored headers as SYSTEM: their warnings must not trip -Werror
target_include_directories(SVPatch PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
target_include_directories(SVPatch SYSTEM PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/dobby/include
    ${CMAKE_CURRENT_SOURCE_DIR}/lsplant/jni/include
    ${CMAKE_CURRENT_SOURCE_DIR}/lsplant/jni
    ${CMAKE_CURRENT_SOURCE_DIR}/lsplant/jni/external/dex_builder/include
    ${CMAKE_CURRENT_SOURCE_DIR}/lsplant/jni/external/dex_builder/external/abseil
)

# Strict warnings only for first-party code
target_compile_options(SVPatch PRIVATE
    -Wall -Wextra -Werror -Wno-unused-parameter
)

target_link_libraries(SVPatch
    lsplant_static
    dobby_static
    dex_builder_static
    log
    android
    dl
    z
)

# Output must be libSVPatch.so — build.py and CI expect this name
set_target_properties(SVPatch PROPERTIES
    OUTPUT_NAME "SVPatch"
    PREFIX "lib"
    SUFFIX ".so"
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET "hidden"
    CXX_VISIBILITY_PRESET "hidden"
    VISIBILITY_INLINES_HIDDEN ON
)
