cmake_minimum_required(VERSION 3.18)
project(SVPatch LANGUAGES C CXX)

# Set C++ standard
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Set C standard
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

# Compiler flags (-Wno-unused-parameter: hook callbacks must keep fixed signatures)
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wall -Wextra -Werror -Wno-unused-parameter -fvisibility=hidden -ffunction-sections -fdata-sections")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wall -Wextra -Werror -Wno-unused-parameter -fvisibility=hidden -fvisibility-inlines-hidden -ffunction-sections -fdata-sections")

# Release optimizations
set(CMAKE_C_FLAGS_RELEASE "${CMAKE_C_FLAGS_RELEASE} -O2 -DNDEBUG")
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O2 -DNDEBUG")

# Linker flags
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,--gc-sections -Wl,--exclude-libs,ALL")
set(CMAKE_SHARED_LINKER_FLAGS "${CMAKE_SHARED_LINKER_FLAGS} -Wl,--gc-sections -Wl,--exclude-libs,ALL")

# Include directories
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

# Source files
set(SVPATCH_SOURCES
    SVPatch.cpp
    lsplant.cpp
    dobby.cpp
    hooks/signature_verification.cpp
    hooks/apk_verifier.cpp
    hooks/downgrade_bypass.cpp
    hooks/package_manager.cpp
)

# Create shared library
add_library(SVPatch SHARED ${SVPATCH_SOURCES})

# Link libraries (no -lzygisk: symbols resolved at runtime by Zygote)
target_link_libraries(SVPatch
    log
    android
    dl
)

# Allow undefined symbols that Zygisk resolves at load time
target_link_options(SVPatch PRIVATE -Wl,--allow-shlib-undefined)

# Target properties (output must be libSVPatch.so — build.py and CI expect this name)
set_target_properties(SVPatch PROPERTIES
    OUTPUT_NAME "SVPatch"
    PREFIX "lib"
    SUFFIX ".so"
    POSITION_INDEPENDENT_CODE ON
    C_VISIBILITY_PRESET "hidden"
    CXX_VISIBILITY_PRESET "hidden"
    VISIBILITY_INLINES_HIDDEN ON
)

# Install to zygisk directory for each ABI
# This is handled by Gradle's externalNativeBuild