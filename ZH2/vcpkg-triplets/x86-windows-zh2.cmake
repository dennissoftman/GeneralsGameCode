# ZH 2.0: 32-bit static libraries with the dynamic CRT (/MD), release only, matching the win32 preset.
set(VCPKG_TARGET_ARCHITECTURE x86)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_BUILD_TYPE release)
# GNS defines PROTOBUF_USE_DLLS unless told protobuf is static (it is, in this triplet).
if(PORT STREQUAL "gamenetworkingsockets")
    set(VCPKG_CMAKE_CONFIGURE_OPTIONS -DProtobuf_USE_STATIC_LIBS=ON)
endif()
