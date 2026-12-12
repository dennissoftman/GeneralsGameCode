# ZH2: Valve GameNetworkingSockets, the multiplayer transport (ZH2/MULTIPLAYER_PLAN.md). Required: the old
# plain-UDP fallback is gone. Built outside this tree with vcpkg for 32-bit (triplet x86-windows-zh2: static
# libs, /MD, release), found through ZH2_GNS_ROOT (the vcpkg installed/<triplet> folder).
set(ZH2_GNS_ROOT "$ENV{ZH2_GNS_ROOT}" CACHE PATH "vcpkg installed folder with GameNetworkingSockets (x86)")
if(NOT ZH2_GNS_ROOT AND EXISTS "${CMAKE_SOURCE_DIR}/../vcpkg-installed-zh2/x86-windows-zh2")
    # the usual place: next to the checkouts (<dev> here), so every worktree's build finds it
    get_filename_component(ZH2_GNS_ROOT "${CMAKE_SOURCE_DIR}/../vcpkg-installed-zh2/x86-windows-zh2" ABSOLUTE)
    set(ZH2_GNS_ROOT "${ZH2_GNS_ROOT}" CACHE PATH "vcpkg installed folder with GameNetworkingSockets (x86)" FORCE)
endif()
add_library(zh2_gns INTERFACE)
if(ZH2_GNS_ROOT)
    list(APPEND CMAKE_PREFIX_PATH "${ZH2_GNS_ROOT}")
    # GNS's package config finds protobuf with CMake's FindProtobuf module, whose target lacks the abseil
    # libraries protobuf needs; protobuf's own config first defines the full target, which the module keeps.
    # protoc isn't needed here, but protobuf's config fails without it: use vcpkg's host build
    file(GLOB ZH2_GNS_PROTOC "${ZH2_GNS_ROOT}/../*/tools/protobuf/protoc.exe")
    if(ZH2_GNS_PROTOC)
        list(GET ZH2_GNS_PROTOC 0 Protobuf_PROTOC_EXECUTABLE)
    endif()
    find_package(Protobuf CONFIG)
    set(OPENSSL_ROOT_DIR "${ZH2_GNS_ROOT}")
    set(OPENSSL_USE_STATIC_LIBS ON)
    find_package(OpenSSL)
    find_package(GameNetworkingSockets CONFIG)
    if(GameNetworkingSockets_FOUND)
        target_link_libraries(zh2_gns INTERFACE GameNetworkingSockets::static OpenSSL::Crypto)
        message(STATUS "ZH2: GameNetworkingSockets found in ${ZH2_GNS_ROOT}")
    endif()
endif()
if(NOT GameNetworkingSockets_FOUND)
    message(FATAL_ERROR "ZH2: GameNetworkingSockets not found: set ZH2_GNS_ROOT to the vcpkg folder "
        "(steps in ZH2/MULTIPLAYER_PLAN.md section 7; <dev>/build_zh.ps1 passes it)")
endif()

# ZH2: miniupnpc, the router forward of the game port for direct IP games (ZH2PublicAddress.h). From the same
# vcpkg folder: vcpkg install miniupnpc:x86-windows-zh2 (static). Without it there's no UPnP, only the web lookup.
if(ZH2_GNS_ROOT)
    find_package(miniupnpc CONFIG)
    if(miniupnpc_FOUND)
        target_link_libraries(zh2_gns INTERFACE miniupnpc::miniupnpc iphlpapi)
        target_compile_definitions(zh2_gns INTERFACE ZH2_HAS_MINIUPNPC)
        message(STATUS "ZH2: miniupnpc found")
    endif()
endif()
