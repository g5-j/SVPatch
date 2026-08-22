# Vendored LSPlant v5.1 (https://github.com/LSPosed/LSPlant)
#
# The upstream root CMakeLists.txt is an AGP-oriented wrapper; SVPatch only
# consumes the targets defined in jni/CMakeLists.txt (lsplant_static, or
# lsplant shared when LSPLANT_BUILD_SHARED=ON — the parent project sets it
# to OFF before adding this subdirectory).

add_subdirectory(jni)
