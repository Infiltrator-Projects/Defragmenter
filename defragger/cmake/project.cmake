# SPDX-License-Identifier: GPL-3.0-or-later

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" DEFRAGMENTER_PACKAGE_VERSION)
string(STRIP "${DEFRAGMENTER_PACKAGE_VERSION}" DEFRAGMENTER_PACKAGE_VERSION)
if(NOT DEFRAGMENTER_PACKAGE_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+-[0-9]+$")
    message(FATAL_ERROR "VERSION must contain a release such as 1.8.0-49")
endif()

# Filesystem engines are built by their independent Filesystem-* repositories.
# The application may provide device leases, host callbacks, native adapters and
# visualisation, but must never grow a second copy of an on-disk FS engine.
file(GLOB_RECURSE LD_EMBEDDED_FS_ENGINE_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/native/filesystems/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/native/filesystems/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/native/filesystems/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/native/filesystems/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/filesystems/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/filesystems/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/filesystems/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/filesystems/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/*/native/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/*/native/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/*/native/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/*/native/*.hpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media/native/filesystems/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media/native/filesystems/*.h")
if(LD_EMBEDDED_FS_ENGINE_SOURCES)
    message(FATAL_ERROR
        "Embedded filesystem engines are forbidden in Defragmenter; "
        "move them to the independently owned Filesystem-*.so repository: "
        "${LD_EMBEDDED_FS_ENGINE_SOURCES}")
endif()
# SWAP has a single Common V2 entry point; the old application-side V1
# header must not silently return during future integration work.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/native/ifs_swap_module_v1.h")
    message(FATAL_ERROR "Retired SWAP V1 ABI must not return to Defragmenter")
endif()

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED)

set(INFILTRATR_COMMON_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/shared/infiltratr-common")
set(INFILTRATR_COMMON_URL
    "https://github.com/Infiltrator-Projects/Libraries.git")
set(INFILTRATR_COMMON_EXPECTED_VERSION "1.19.100")
set(INFILTRATR_COMMON_EXPECTED_COMMIT
    "723228db177551da3464b5fcd445992bf20c74c9")

if(NOT EXISTS "${INFILTRATR_COMMON_DIR}/VERSION")
    find_program(LD_GIT_EXECUTABLE git REQUIRED)
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/.git")
        execute_process(
            COMMAND "${LD_GIT_EXECUTABLE}" submodule update --init --depth 1 --
                    shared/infiltratr-common
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESULT_VARIABLE LD_COMMON_FETCH_RESULT)
    else()
        file(MAKE_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/shared")
        execute_process(
            COMMAND "${LD_GIT_EXECUTABLE}" clone --filter=blob:none
                    "${INFILTRATR_COMMON_URL}" "${INFILTRATR_COMMON_DIR}"
            RESULT_VARIABLE LD_COMMON_FETCH_RESULT)
        if(LD_COMMON_FETCH_RESULT EQUAL 0)
            execute_process(
                COMMAND "${LD_GIT_EXECUTABLE}" -C
                        "${INFILTRATR_COMMON_DIR}" checkout --detach
                        "${INFILTRATR_COMMON_EXPECTED_COMMIT}"
                RESULT_VARIABLE LD_COMMON_FETCH_RESULT)
        endif()
    endif()
    if(NOT LD_COMMON_FETCH_RESULT EQUAL 0 OR
       NOT EXISTS "${INFILTRATR_COMMON_DIR}/VERSION")
        message(FATAL_ERROR
            "Unable to retrieve strict Libraries V2 ${INFILTRATR_COMMON_EXPECTED_VERSION}.")
    endif()
endif()

file(READ "${INFILTRATR_COMMON_DIR}/VERSION" INFILTRATR_COMMON_VERSION)
string(STRIP "${INFILTRATR_COMMON_VERSION}" INFILTRATR_COMMON_VERSION)
if(NOT INFILTRATR_COMMON_VERSION STREQUAL INFILTRATR_COMMON_EXPECTED_VERSION)
    message(FATAL_ERROR
        "Libraries ${INFILTRATR_COMMON_EXPECTED_VERSION} is required; found ${INFILTRATR_COMMON_VERSION}.")
endif()
if(EXISTS "${INFILTRATR_COMMON_DIR}/.git")
    find_program(LD_GIT_EXECUTABLE git REQUIRED)
    execute_process(
        COMMAND "${LD_GIT_EXECUTABLE}" -C "${INFILTRATR_COMMON_DIR}" rev-parse HEAD
        OUTPUT_VARIABLE INFILTRATR_COMMON_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE LD_COMMON_COMMIT_RESULT)
    if(NOT LD_COMMON_COMMIT_RESULT EQUAL 0 OR
       NOT INFILTRATR_COMMON_COMMIT STREQUAL INFILTRATR_COMMON_EXPECTED_COMMIT)
        message(FATAL_ERROR
            "Libraries must be pinned to ${INFILTRATR_COMMON_EXPECTED_COMMIT}; found ${INFILTRATR_COMMON_COMMIT}.")
    endif()
endif()

option(LD_ENABLE_WERROR "Treat first-party compiler warnings as errors" OFF)
option(LD_ENABLE_SANITIZERS "Enable address and undefined-behaviour sanitizers" OFF)
option(LD_ENABLE_HARDENING "Enable release compiler/linker hardening" ON)
option(LD_GENERIC_AMD64 "Build for the baseline x86-64 instruction set" OFF)
option(LD_NATIVE_OPTIMIZATION "Optimise native code for this build machine" OFF)

if(LD_GENERIC_AMD64)
    set(DEFRAGMENTER_BUILD_PROFILE "generic")
    set(DEFRAGMENTER_BUILD_LABEL "Generic / APT package")
elseif(LD_NATIVE_OPTIMIZATION)
    set(DEFRAGMENTER_BUILD_PROFILE "native")
    set(DEFRAGMENTER_BUILD_LABEL "Native / local machine compile")
else()
    set(DEFRAGMENTER_BUILD_PROFILE "source")
    set(DEFRAGMENTER_BUILD_LABEL "Source / development build")
endif()

if(LD_GENERIC_AMD64 AND LD_NATIVE_OPTIMIZATION)
    message(FATAL_ERROR
        "LD_GENERIC_AMD64 and LD_NATIVE_OPTIMIZATION are mutually exclusive")
endif()

# Release artifacts deliberately have two CPU policies.  The distributed
# amd64 package targets the original x86-64 baseline, while the local .run
# installer selects the compiler's complete native target for that machine.
include(CheckCCompilerFlag)
set(LD_CPU_FLAGS)
if(LD_GENERIC_AMD64)
    check_c_compiler_flag("-march=x86-64" LD_HAS_MARCH_X86_64)
    check_c_compiler_flag("-mtune=generic" LD_HAS_MTUNE_GENERIC)
    if(NOT LD_HAS_MARCH_X86_64 OR NOT LD_HAS_MTUNE_GENERIC)
        message(FATAL_ERROR
            "The selected compiler cannot produce the generic amd64 build")
    endif()
    list(APPEND LD_CPU_FLAGS -march=x86-64 -mtune=generic)
elseif(LD_NATIVE_OPTIMIZATION)
    check_c_compiler_flag("-march=native" LD_HAS_MARCH_NATIVE)
    check_c_compiler_flag("-mtune=native" LD_HAS_MTUNE_NATIVE)
    if(NOT LD_HAS_MARCH_NATIVE OR NOT LD_HAS_MTUNE_NATIVE)
        message(FATAL_ERROR
            "The selected compiler does not support native CPU optimisation")
    endif()
    list(APPEND LD_CPU_FLAGS -march=native -mtune=native)
endif()

if(LD_CPU_FLAGS)
    add_compile_options(${LD_CPU_FLAGS})
endif()

set(LD_GENERATED_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(MAKE_DIRECTORY "${LD_GENERATED_DIR}")
configure_file(src/core/version.h.in "${LD_GENERATED_DIR}/version.h" @ONLY)

set(LD_WARNING_FLAGS -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Wformat=2)
if(LD_ENABLE_WERROR)
    list(APPEND LD_WARNING_FLAGS -Werror)
endif()
if(LD_ENABLE_SANITIZERS)
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()

if(LD_ENABLE_HARDENING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    include(CheckCXXCompilerFlag)
    include(CheckLinkerFlag)

    check_c_compiler_flag("-fstack-protector-strong" LD_C_STACK_PROTECTOR_STRONG)
    check_cxx_compiler_flag("-fstack-protector-strong" LD_CXX_STACK_PROTECTOR_STRONG)
    if(LD_C_STACK_PROTECTOR_STRONG AND LD_CXX_STACK_PROTECTOR_STRONG)
        add_compile_options(-fstack-protector-strong)
    endif()

    check_c_compiler_flag("-fPIE" LD_C_FPIE)
    check_cxx_compiler_flag("-fPIE" LD_CXX_FPIE)
    if(LD_C_FPIE AND LD_CXX_FPIE)
        add_compile_options($<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-fPIE>)
        check_linker_flag(C "-pie" LD_C_PIE_LINK)
        check_linker_flag(CXX "-pie" LD_CXX_PIE_LINK)
        if(LD_C_PIE_LINK AND LD_CXX_PIE_LINK)
            add_link_options($<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:-pie>)
        endif()
    endif()

    check_linker_flag(C "-Wl,-z,relro" LD_C_RELRO)
    check_linker_flag(CXX "-Wl,-z,relro" LD_CXX_RELRO)
    if(LD_C_RELRO AND LD_CXX_RELRO)
        add_link_options("-Wl,-z,relro")
    endif()

    check_linker_flag(C "-Wl,-z,now" LD_C_BIND_NOW)
    check_linker_flag(CXX "-Wl,-z,now" LD_CXX_BIND_NOW)
    if(LD_C_BIND_NOW AND LD_CXX_BIND_NOW)
        add_link_options("-Wl,-z,now")
    endif()
endif()

# Libraries owns generic parsing, arithmetic, byte-order, exact-I/O,
# checked allocation growth, strings, paths, sysfs primitives and generic
# durable file publication/removal. Consume its authoritative package target
# so every source dependency and transitive platform library remains defined by
# Common itself. Application-specific device safety, staging, Stop and
# filesystem transaction mechanics remain local to Defragmenter.
set(INFILTRATR_COMMON_BUILD_TESTS OFF)
set(INFILTRATR_COMMON_BUILD_SHARED OFF)
set(INFILTRATR_COMMON_WARNINGS_AS_ERRORS "${LD_ENABLE_WERROR}")
add_subdirectory(
    "${INFILTRATR_COMMON_DIR}"
    "${CMAKE_CURRENT_BINARY_DIR}/infiltratr-common"
    EXCLUDE_FROM_ALL)

add_library(defragmenter-core STATIC
    src/core/ld_generic_layout.c
    src/core/ld_runtime.c
    src/core/ld_io.c
    src/core/ld_device.c
    src/core/ld_stop.c
    src/core/ld_path.c
    src/core/ld_protocol.c)
target_include_directories(defragmenter-core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-core PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-core PUBLIC _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-core PUBLIC InfiltratrCommon::Common ${CMAKE_DL_LIBS})

# A Common V2 provider obtains its host I/O through the exact runtime in
# filesystem_module_host.c; no historical service table is compiled.
add_library(defragmenter-fs-host-services INTERFACE)
target_link_libraries(defragmenter-fs-host-services INTERFACE defragmenter-core)

# C++17 owns application-level contracts and orchestration where value types,
# scoped state and RAII improve the implementation. Filesystem parsing and
# mutation remain in the existing native C engines.
add_library(defragmenter-runtime-cpp STATIC
    native/desktop_live_map.cpp
    native/desktop_map_geometry.cpp
    native/desktop_policy.cpp
    native/helper_policy.cpp
    native/json.cpp
    native/map.cpp
    native/process.cpp
    native/runtime.cpp)
target_include_directories(defragmenter-runtime-cpp PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-runtime-cpp PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-runtime-cpp PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-runtime-cpp PUBLIC
    defragmenter-core InfiltratrCommon::Common Threads::Threads OpenSSL::Crypto)

add_executable(defragmenter-operation-engine-cpp
    native/operation_engine.cpp)
set_target_properties(defragmenter-operation-engine-cpp PROPERTIES
    OUTPUT_NAME defragmenter-operation-engine)
target_include_directories(defragmenter-operation-engine-cpp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-operation-engine-cpp PRIVATE
    ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-operation-engine-cpp PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-operation-engine-cpp PRIVATE
    defragmenter-runtime-cpp defragmenter-core)

add_executable(defragmenter-mapper-cpp
    native/mapper.cpp)
set_target_properties(defragmenter-mapper-cpp PROPERTIES
    OUTPUT_NAME defragmenter-mapper)
target_include_directories(defragmenter-mapper-cpp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-mapper-cpp PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-mapper-cpp PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-mapper-cpp PRIVATE
    defragmenter-runtime-cpp defragmenter-core)

add_executable(defragmenter-privileged-helper-cpp
    native/privileged_helper.cpp)
set_target_properties(defragmenter-privileged-helper-cpp PROPERTIES
    OUTPUT_NAME defragmenter-privileged-helper)
target_include_directories(defragmenter-privileged-helper-cpp PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-privileged-helper-cpp PRIVATE
    ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-privileged-helper-cpp PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-privileged-helper-cpp PRIVATE
    defragmenter-runtime-cpp defragmenter-core Threads::Threads)

# A child-process host locates the matching root-owned Filesystems module.
# The filesystem algorithms and durable journal implementation live in FAT*.so.
add_executable(defragmenter-fat-worker native/fat_module_loader.c)
target_include_directories(defragmenter-fat-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-fat-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-fat-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-fat-worker PRIVATE
    defragmenter-core defragmenter-filesystem-module-host
    Threads::Threads ${CMAKE_DL_LIBS})

# Test-only overrides are compiled into a separate binary, never the installed host.
set(FAT_DEFRAG_SOURCE_DIR "" CACHE PATH "Filesystems FAT defrag source for unit tests")
set(OFS_DEFRAG_TEST_MODULE_PARENT "" CACHE PATH "Disposable Common V2 module test parent")
set(FAT_DEFRAG_TEST_MODULE_PARENT "" CACHE PATH "Disposable FAT module test parent")
set(FAT_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-fat-worker>")
if(BUILD_TESTING AND (FAT_DEFRAG_TEST_MODULE_PARENT OR OFS_DEFRAG_TEST_MODULE_PARENT))
    add_executable(defragmenter-fat-test-worker native/fat_module_loader.c)
    target_include_directories(defragmenter-fat-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-fat-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-fat-test-worker PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE IFS_FAT_TESTING
        "IFS_FAT_MODULE_PARENT=\"${FAT_DEFRAG_TEST_MODULE_PARENT}\"")
    # Where the isolated host exists, FAT V2 reads use the same trusted
    # disposable module root as the other Common V2 test workers.
    if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
        target_link_libraries(defragmenter-fat-test-worker PRIVATE
            defragmenter-core defragmenter-filesystem-module-test-host
            Threads::Threads ${CMAKE_DL_LIBS})
    else()
        target_link_libraries(defragmenter-fat-test-worker PRIVATE
            defragmenter-core defragmenter-filesystem-module-host
            Threads::Threads ${CMAKE_DL_LIBS})
    endif()
    set(FAT_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-fat-test-worker>")
endif()

# Only APFS.so owns APFS filesystem analysis, staged writes and recovery.
add_executable(defragmenter-apfs-worker native/apfs_module_loader.c)
target_include_directories(defragmenter-apfs-worker PRIVATE
 "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-apfs-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-apfs-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-apfs-worker PRIVATE defragmenter-fs-host-services defragmenter-filesystem-module-host)
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
 add_executable(defragmenter-apfs-test-worker native/apfs_module_loader.c)
 target_include_directories(defragmenter-apfs-test-worker PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
 target_compile_options(defragmenter-apfs-test-worker PRIVATE ${LD_WARNING_FLAGS})
 target_compile_definitions(defragmenter-apfs-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
 target_link_libraries(defragmenter-apfs-test-worker PRIVATE defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
endif()
set(APFS_NATIVE_TEST_SOURCE_DIR "" CACHE PATH "Independent APFS source checkout for test oracles")
if(BUILD_TESTING AND APFS_NATIVE_TEST_SOURCE_DIR)
 add_library(defragmenter-apfs-fixture-native STATIC "${APFS_NATIVE_TEST_SOURCE_DIR}/native/apfs_native.c")
 target_include_directories(defragmenter-apfs-fixture-native PUBLIC "${APFS_NATIVE_TEST_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
 target_compile_options(defragmenter-apfs-fixture-native PRIVATE ${LD_WARNING_FLAGS})
 target_compile_definitions(defragmenter-apfs-fixture-native PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
 target_link_libraries(defragmenter-apfs-fixture-native PUBLIC defragmenter-core)
endif()

# Minix exact analysis, offline staging, mutation and recovery are native C.
# Minix layout and writer own canonical MINIX.so; host is format-neutral.
add_executable(defragmenter-minix-worker native/minix_module_loader.c)
target_include_directories(defragmenter-minix-worker PRIVATE
 "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-minix-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-minix-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-minix-worker PRIVATE
 defragmenter-fs-host-services defragmenter-filesystem-module-host)

# XFS filesystem logic and all native regression tests belong exclusively to
# Filesystem-XFS, which builds XFS.so. The application runs that module through
# native/xfs_module_loader.c and test_media/test_media_xfs_module.c.
file(GLOB_RECURSE LD_EMBEDDED_XFS_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/xfs/native/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/xfs/native/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media/test_media_raw_xfs.c")
if(LD_EMBEDDED_XFS_SOURCES)
    message(FATAL_ERROR "XFS filesystem implementation must be in Filesystem-XFS/XFS.so, never in Defragmenter")
endif()
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/test_media/test_media_raw_ntfs.c")
    message(FATAL_ERROR "NTFS filesystem codec must be in Filesystem-NTFS/NTFS.so, never in Defragmenter")
endif()

# EXT2/3/4 have independent EXT2.so, EXT3.so and EXT4.so engines.
# Defragmenter owns the trusted module loader and host services, not the
# filesystem on-disk codec, planner, metadata parser, worker, or formatter.
file(GLOB_RECURSE LD_EMBEDDED_EXT_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/ext4/native/*.c"
    "${CMAKE_CURRENT_SOURCE_DIR}/gui/filesystems/ext4/native/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media/test_media_raw_unix.c")
if(LD_EMBEDDED_EXT_SOURCES)
    message(FATAL_ERROR "EXT2/3/4 filesystem engines must be inside EXT*.so, not Defragmenter")
endif()
add_executable(defragmenter-ext-worker native/ext_module_loader.c)
target_include_directories(defragmenter-ext-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-ext-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-ext-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-ext-worker PRIVATE
    defragmenter-fs-host-services defragmenter-filesystem-module-host)

if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
    add_executable(defragmenter-ext-test-worker native/ext_module_loader.c)
    target_include_directories(defragmenter-ext-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-ext-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-ext-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-ext-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
endif()

# NTFS implementations are now owned by independent NTFS.so.
add_executable(defragmenter-ntfs-worker native/ntfs_module_loader.c)
target_include_directories(defragmenter-ntfs-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-ntfs-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-ntfs-worker PRIVATE _GNU_SOURCE _FILE_OFFSET_BITS=64)
target_link_libraries(defragmenter-ntfs-worker PRIVATE
    defragmenter-filesystem-module-host defragmenter-fs-host-services)
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
    add_executable(defragmenter-ntfs-test-worker native/ntfs_module_loader.c)
    target_include_directories(defragmenter-ntfs-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-ntfs-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-ntfs-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-ntfs-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
endif()

# The canonical exFAT.so owns the filesystem's analyser, allocation planner,
# relayout, journal and recovery. Only the trusted, format-neutral host remains.
add_executable(defragmenter-exfat-worker native/exfat_module_loader.c)
target_include_directories(defragmenter-exfat-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-exfat-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-exfat-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-exfat-worker PRIVATE
    defragmenter-fs-host-services defragmenter-filesystem-module-host)
set(EXFAT_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-exfat-worker>")

# Test-only parser oracle lives in Filesystem-FFS, not in Defragmenter.
# No production target compiles or links an internal Amiga filesystem engine.
set(FFS_NATIVE_TEST_SOURCE_DIR "" CACHE PATH "Canonical external FFS native test oracle")
if(BUILD_TESTING AND FFS_NATIVE_TEST_SOURCE_DIR)
    add_library(defragmenter-affs-test-native STATIC
        "${FFS_NATIVE_TEST_SOURCE_DIR}/affs_native.c")
    target_include_directories(defragmenter-affs-test-native PUBLIC
        "${FFS_NATIVE_TEST_SOURCE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
    target_compile_options(defragmenter-affs-test-native PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-affs-test-native PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-affs-test-native PUBLIC defragmenter-core)
endif()

# Filesystem-neutral process host: the loaded SO owns the on-disk semantics,
# placement algorithm and journal schema. The existing AFFS registry entry
# delegates to OFS.so or FFS.so without a local filesystem engine.
add_library(defragmenter-filesystem-module-host STATIC native/filesystem_module_host.c)
target_include_directories(defragmenter-filesystem-module-host PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-filesystem-module-host PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-filesystem-module-host PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-filesystem-module-host PUBLIC
    defragmenter-core OpenSSL::Crypto ${CMAKE_DL_LIBS})

# The universal operation dispatcher can discover and invoke any newly
# installed root-owned filesystem SO implementing the common Defrag V2 ABI.
# Format-specific command wrappers are regression harnesses, not installed consumers.
target_link_libraries(defragmenter-runtime-cpp PUBLIC
    defragmenter-filesystem-module-host)
target_link_libraries(defragmenter-operation-engine-cpp PRIVATE
    defragmenter-filesystem-module-host)

# SWAP owns its native analyser, map and Test Media formatter.
# The installed application has only a trusted process-hosted SO loader.
add_executable(defragmenter-swap-worker native/swap_module_loader.c)
target_include_directories(defragmenter-swap-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-swap-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-swap-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-swap-worker PRIVATE defragmenter-filesystem-module-host)

# OFS and FFS are always dispatched to their independent filesystem SO.
# This process owns only signature-based dispatch and trusted module loading.
add_executable(defragmenter-affs-worker native/affs_module_loader.c)
target_include_directories(defragmenter-affs-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-affs-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-affs-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-affs-worker PRIVATE
    defragmenter-filesystem-module-host defragmenter-fs-host-services)

set(AFFS_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-affs-worker>")
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
    add_library(defragmenter-filesystem-module-test-host STATIC native/filesystem_module_host.c)
    target_include_directories(defragmenter-filesystem-module-test-host PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-filesystem-module-test-host PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-filesystem-module-test-host PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE IFS_MODULE_TESTING)
    target_link_libraries(defragmenter-filesystem-module-test-host PUBLIC
        defragmenter-core OpenSSL::Crypto ${CMAKE_DL_LIBS})
    # Exercise the *actual universal engine* against independent strict
    # Common V2 filesystem SOs in a disposable, user-owned module root.
    # Production continues to require root-owned /System/Libraries/Filesystems.
    add_executable(defragmenter-operation-engine-v2-test
        native/operation_engine.cpp)
    target_include_directories(defragmenter-operation-engine-v2-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-operation-engine-v2-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-operation-engine-v2-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-operation-engine-v2-test PRIVATE
        defragmenter-runtime-cpp defragmenter-core
        defragmenter-filesystem-module-test-host)

    # Identical mapper source, with an isolated module root for tests only.
    # Never install this target or compile its override into production.
    add_executable(defragmenter-mapper-v2-test native/mapper.cpp)
    target_compile_options(defragmenter-mapper-v2-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-mapper-v2-test PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-mapper-v2-test PRIVATE
        defragmenter-runtime-cpp defragmenter-filesystem-module-test-host)

    # Test-only SO lookup is isolated from the installed /System/Libraries/Filesystems.
    add_executable(defragmenter-exfat-test-worker native/exfat_module_loader.c)
    target_include_directories(defragmenter-exfat-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-exfat-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-exfat-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-exfat-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
    set(EXFAT_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-exfat-test-worker>")
    add_executable(defragmenter-affs-test-worker native/affs_module_loader.c)
    target_include_directories(defragmenter-affs-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-affs-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-affs-test-worker PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE IFS_MODULE_TESTING)
    target_link_libraries(defragmenter-affs-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
    set(AFFS_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-affs-test-worker>")
    add_executable(defragmenter-minix-test-worker native/minix_module_loader.c)
    target_include_directories(defragmenter-minix-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-minix-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-minix-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-minix-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
    # Test worker shares the exact production loader but trusts only a
    # disposable, user-owned SO root. Never install the test worker.
    add_executable(defragmenter-swap-test-worker native/swap_module_loader.c)
    target_include_directories(defragmenter-swap-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-swap-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-swap-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-swap-test-worker PRIVATE defragmenter-filesystem-module-test-host)

endif()
# HFS+/HFSX parse, Defrag, Growth Defrag and recovery are in HFSPLUS.so.
# Only this format-neutral, fail-closed loader remains in Defragmenter.
add_executable(defragmenter-hfsplus-worker native/hfsplus_module_loader.c)
target_include_directories(defragmenter-hfsplus-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-hfsplus-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-hfsplus-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-hfsplus-worker PRIVATE
    defragmenter-fs-host-services defragmenter-filesystem-module-host)
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
    add_executable(defragmenter-hfsplus-test-worker native/hfsplus_module_loader.c)
    target_include_directories(defragmenter-hfsplus-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-hfsplus-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-hfsplus-test-worker PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-hfsplus-test-worker PRIVATE
        defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
endif()

# The native XFS engine runs inside XFS.so; Defragmenter owns only
# trusted module discovery and filesystem-neutral host safety services.
add_executable(defragmenter-xfs-worker native/xfs_module_loader.c)
target_include_directories(defragmenter-xfs-worker PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-xfs-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-xfs-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-xfs-worker PRIVATE
    defragmenter-filesystem-module-host defragmenter-fs-host-services)
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
    add_executable(defragmenter-xfs-test-worker native/xfs_module_loader.c)
    target_include_directories(defragmenter-xfs-test-worker PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-xfs-test-worker PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-xfs-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-xfs-test-worker PRIVATE
        defragmenter-filesystem-module-test-host defragmenter-fs-host-services)
endif()

# Classic HFS belongs to the independent trusted HFS.so.
# The executable retains its original hfs_analyser name for compatibility.
add_executable(defragmenter-hfs-worker native/hfs_module_loader.c)
target_include_directories(defragmenter-hfs-worker PRIVATE
 "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-hfs-worker PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-hfs-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-hfs-worker PRIVATE
 defragmenter-fs-host-services defragmenter-filesystem-module-host)
set_target_properties(defragmenter-hfs-worker PROPERTIES OUTPUT_NAME hfs_analyser)
if(BUILD_TESTING AND OFS_DEFRAG_TEST_MODULE_PARENT)
 add_executable(defragmenter-hfs-test-worker native/hfs_module_loader.c)
 target_include_directories(defragmenter-hfs-test-worker PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/native" "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
 target_compile_options(defragmenter-hfs-test-worker PRIVATE ${LD_WARNING_FLAGS})
 target_compile_definitions(defragmenter-hfs-test-worker PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
 target_link_libraries(defragmenter-hfs-test-worker PRIVATE
  defragmenter-fs-host-services defragmenter-filesystem-module-test-host)
endif()


# Native C++ application services are the only mapper, operation dispatcher
# and privileged helper in both source and installed application.
install(PROGRAMS "$<TARGET_FILE:defragmenter-mapper-cpp>" DESTINATION "/System/Commands/Defragmenter" RENAME "Mapper")
install(PROGRAMS "$<TARGET_FILE:defragmenter-operation-engine-cpp>" DESTINATION "/System/Commands/Defragmenter" RENAME "Operation Engine")
install(PROGRAMS "$<TARGET_FILE:defragmenter-privileged-helper-cpp>" DESTINATION "/System/Commands/Defragmenter" RENAME "Privileged Helper")

# The installed product is native C/C++. The retired Python presentation
# tree remains source/test material only and is never installed at runtime.
install(FILES packaging/io.github.defragmenter.desktop
        DESTINATION share/applications)
install(FILES packaging/io.github.defragmenter.png
        DESTINATION share/icons/hicolor/96x96/apps)
install(FILES packaging/io.github.defragmenter.png
        DESTINATION share/app-install/icons
        RENAME defragmenter.png)
install(FILES packaging/io.github.defragmenter.png
        DESTINATION /System/Resources/Icons/Programs
        RENAME Defragmenter.png)
install(FILES "gui/ui/art/hero-landscape.jpg" DESTINATION "/System/Resources/Themes/Defragmenter" RENAME "Hero Landscape.jpg")
install(FILES "gui/ui/art/sidebar-workbench.jpg" DESTINATION "/System/Resources/Themes/Defragmenter" RENAME "Sidebar Workbench.jpg")
install(FILES "gui/ui/art/drive-ssd.jpg" DESTINATION "/System/Resources/Themes/Defragmenter" RENAME "SSD Drive.jpg")

# The package builder creates one illustrated PDF, embedding the complete GPL
# licence, in the shared flat Documentation directory. Source docs remain in Git.

include(CTest)
if(BUILD_TESTING)
    add_executable(defragmenter-desktop-live-map-test
        tests/test_desktop_live_map.cpp)
    target_link_libraries(defragmenter-desktop-live-map-test PRIVATE
        defragmenter-runtime-cpp)
    target_compile_options(defragmenter-desktop-live-map-test PRIVATE
        ${LD_WARNING_FLAGS})
    add_test(NAME defragmenter-desktop-live-map
        COMMAND defragmenter-desktop-live-map-test)
    add_executable(defragmenter-desktop-policy-test
        tests/test_desktop_policy.cpp)
    target_link_libraries(defragmenter-desktop-policy-test PRIVATE
        defragmenter-runtime-cpp)
    target_compile_options(defragmenter-desktop-policy-test PRIVATE
        ${LD_WARNING_FLAGS})
    add_test(NAME defragmenter-desktop-policy
        COMMAND defragmenter-desktop-policy-test)
    add_executable(defragmenter-cpp-runtime-test
        tests/test_cpp_runtime.cpp)
    target_include_directories(defragmenter-cpp-runtime-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-cpp-runtime-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-cpp-runtime-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-cpp-runtime-test PRIVATE
        defragmenter-runtime-cpp defragmenter-core)
    add_test(NAME defragmenter-cpp-runtime
        COMMAND defragmenter-cpp-runtime-test)

    # Shared, filesystem-neutral layout planning is proven without a disk.
    # A filesystem SO still owns metadata, safe relocation and recovery.
    add_executable(defragmenter-generic-layout-test
        tests/test_generic_layout.c)
    target_include_directories(defragmenter-generic-layout-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
    target_compile_options(defragmenter-generic-layout-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-generic-layout-test PRIVATE
        defragmenter-core)
    add_test(NAME defragmenter-generic-layout
        COMMAND defragmenter-generic-layout-test)
    # Native C++ test: inventories CORE-only modules without falsely treating
    # them as qualified defragmentation engines. No Python driver is needed.
    add_executable(defragmenter-generic-module-dispatch-test
        tests/test_generic_module_dispatch.cpp)
    target_include_directories(defragmenter-generic-module-dispatch-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native")
    target_compile_options(defragmenter-generic-module-dispatch-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-generic-module-dispatch-test PRIVATE
        defragmenter-runtime-cpp defragmenter-core)
    add_test(NAME defragmenter-generic-module-dispatch
        COMMAND "$<TARGET_FILE:defragmenter-generic-module-dispatch-test>"
            "$<TARGET_FILE:defragmenter-operation-engine-cpp>")

    # Test-only rootless authority and disposable Common V2 provider.
    # No mock SO is ever installed or packaged with Defragmenter.
    add_library(defragmenter-common-v2-test-provider SHARED
        tests/mock_common_v2_provider.c)
    set_target_properties(defragmenter-common-v2-test-provider PROPERTIES
        PREFIX "" OUTPUT_NAME "TESTV2" SUFFIX ".so")
    target_include_directories(defragmenter-common-v2-test-provider PRIVATE
        "${INFILTRATR_COMMON_DIR}/include")
    target_compile_options(defragmenter-common-v2-test-provider PRIVATE
        -Wall -Wextra -Wpedantic -Werror -fPIC)
    # Independent strict V2 provider without a recovery capability. It must
    # still be eligible for mapping and PLAN/EXECUTE/VERIFY operations.
    add_library(defragmenter-common-v2-test-no-recovery SHARED
        tests/mock_common_v2_provider.c)
    set_target_properties(defragmenter-common-v2-test-no-recovery PROPERTIES
        PREFIX "" OUTPUT_NAME "TESTV2NORECOV" SUFFIX ".so")
    target_compile_definitions(defragmenter-common-v2-test-no-recovery PRIVATE
        IFS_TEST_NO_RECOVERY=1)
    target_include_directories(defragmenter-common-v2-test-no-recovery PRIVATE
        "${INFILTRATR_COMMON_DIR}/include")
    target_compile_options(defragmenter-common-v2-test-no-recovery PRIVATE
        -Wall -Wextra -Wpedantic -Werror -fPIC)

    # Negative provider: one short MAP page followed by an explicit error.
    # The operation consumer must never mark its incomplete extent map green.
    add_library(defragmenter-common-v2-test-broken-map SHARED
        tests/mock_common_v2_provider.c)
    set_target_properties(defragmenter-common-v2-test-broken-map PROPERTIES
        PREFIX "" OUTPUT_NAME "TESTV2BROKENMAP" SUFFIX ".so")
    target_compile_definitions(defragmenter-common-v2-test-broken-map PRIVATE
        IFS_TEST_BROKEN_MAP=1)
    target_include_directories(defragmenter-common-v2-test-broken-map PRIVATE
        "${INFILTRATR_COMMON_DIR}/include")
    target_compile_options(defragmenter-common-v2-test-broken-map PRIVATE
        -Wall -Wextra -Wpedantic -Werror -fPIC)

    add_library(defragmenter-common-v2-test-host STATIC
        native/filesystem_module_host.c)
    target_include_directories(defragmenter-common-v2-test-host PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
                "${LD_GENERATED_DIR}")
    target_compile_definitions(defragmenter-common-v2-test-host PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE IFS_MODULE_TESTING)
    target_compile_options(defragmenter-common-v2-test-host PRIVATE
        ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-common-v2-test-host PUBLIC
        defragmenter-core OpenSSL::Crypto ${CMAKE_DL_LIBS})

    # The same test engine is already created by the independent-SO
    # integration setup when OFS_DEFRAG_TEST_MODULE_PARENT is provided.
    # Reuse that executable rather than defining its CMake target twice.
    if(NOT TARGET defragmenter-operation-engine-v2-test)
    add_executable(defragmenter-operation-engine-v2-test
        native/operation_engine.cpp)
    target_include_directories(defragmenter-operation-engine-v2-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-operation-engine-v2-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-operation-engine-v2-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-operation-engine-v2-test PRIVATE
        defragmenter-runtime-cpp defragmenter-core
        defragmenter-common-v2-test-host)
    endif()
    if(NOT TARGET defragmenter-mapper-v2-test)
        add_executable(defragmenter-mapper-v2-test native/mapper.cpp)
        target_compile_options(defragmenter-mapper-v2-test PRIVATE ${LD_WARNING_FLAGS})
        target_compile_definitions(defragmenter-mapper-v2-test PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
        target_link_libraries(defragmenter-mapper-v2-test PRIVATE
            defragmenter-runtime-cpp defragmenter-common-v2-test-host)
    endif()
    add_executable(defragmenter-system-interface-test tests/test_system_interface.cpp)
    target_compile_options(defragmenter-system-interface-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-system-interface-test PRIVATE IFS_MODULE_TESTING _GNU_SOURCE)
    target_link_libraries(defragmenter-system-interface-test PRIVATE ${CMAKE_DL_LIBS})
    # Integration with all independently built providers is opt-in.
    # The helper creates new regular images only and is never installed.
    set(IFS_IDENTITY_MODULE_PARENT "" CACHE PATH "Test parent containing Libraries/Filesystems")
    if(IFS_IDENTITY_MODULE_PARENT)
        find_package(Python3 REQUIRED COMPONENTS Interpreter)
        add_executable(defragmenter-identity-image tests/identity_image.c)
        target_include_directories(defragmenter-identity-image PRIVATE "${INFILTRATR_COMMON_DIR}/include")
        target_compile_definitions(defragmenter-identity-image PRIVATE _FILE_OFFSET_BITS=64)
        target_compile_options(defragmenter-identity-image PRIVATE -Wall -Wextra -Wpedantic -Werror)
        target_link_libraries(defragmenter-identity-image PRIVATE ${CMAKE_DL_LIBS})
        add_test(NAME defragmenter-provider-identity-matrix
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_identity_matrix.py"
                "$<TARGET_FILE:defragmenter-mapper-v2-test>"
                "$<TARGET_FILE:defragmenter-operation-engine-v2-test>"
                "$<TARGET_FILE:defragmenter-identity-image>"
                "${IFS_IDENTITY_MODULE_PARENT}")
        set_tests_properties(defragmenter-provider-identity-matrix PROPERTIES TIMEOUT 1200)
        if(EXISTS "${IFS_IDENTITY_MODULE_PARENT}/Libraries/Interface")
            add_test(NAME defragmenter-system-interface
                COMMAND "${CMAKE_COMMAND}" -E env "IFS_TEST_MODULE_PARENT=${IFS_IDENTITY_MODULE_PARENT}"
                    "$<TARGET_FILE:defragmenter-system-interface-test>")
        endif()
    endif()
    add_test(NAME defragmenter-strict-common-v2-host
        COMMAND /bin/bash
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_common_v2_dispatch.sh"
            "$<TARGET_FILE:defragmenter-operation-engine-v2-test>"
            "$<TARGET_FILE:defragmenter-common-v2-test-provider>"
            "$<TARGET_FILE:defragmenter-common-v2-test-no-recovery>"
            "$<TARGET_FILE:defragmenter-common-v2-test-broken-map>"
            "$<TARGET_FILE:defragmenter-mapper-v2-test>")


    # EXT bitmap-cache and descriptor-race regression now runs in Filesystem-EXT4 CI.

    # NTFS native stream-index tests run from Filesystem-NTFS CI.

    add_executable(defragmenter-privileged-helper-test
        native/privileged_helper.cpp)
    target_include_directories(defragmenter-privileged-helper-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
        "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-privileged-helper-test PRIVATE
        ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-privileged-helper-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE LD_PRIVILEGED_HELPER_TEST_MODE=1)
    target_link_libraries(defragmenter-privileged-helper-test PRIVATE
        defragmenter-runtime-cpp defragmenter-core Threads::Threads)
    add_test(NAME defragmenter-privileged-helper-protocol
        COMMAND /bin/bash
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_privileged_helper_protocol.sh"
            "$<TARGET_FILE:defragmenter-privileged-helper-test>")
    # The supervised child itself must be a native executable, not Python.
    add_executable(defragmenter-helper-child-test tests/helper_child.c)
    target_compile_definitions(defragmenter-helper-child-test PRIVATE
        _POSIX_C_SOURCE=200809L)
    target_compile_options(defragmenter-helper-child-test PRIVATE
        ${LD_WARNING_FLAGS})
    find_program(LD_HELPER_TEST_PYTHON NAMES python3 REQUIRED)
    add_test(NAME defragmenter-privileged-helper-lifecycle
        COMMAND "${LD_HELPER_TEST_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_privileged_helper_lifecycle.py"
            "$<TARGET_FILE:defragmenter-privileged-helper-test>"
            "$<TARGET_FILE:defragmenter-helper-child-test>")
    set_tests_properties(defragmenter-privileged-helper-lifecycle
        PROPERTIES TIMEOUT 90)

    add_test(NAME defragmenter-operation-engine-cpp-manifest
        COMMAND defragmenter-operation-engine-cpp --list-plugins)
    add_test(NAME defragmenter-mapper-cpp-manifest
        COMMAND defragmenter-mapper-cpp --list-backends)

    add_test(NAME defragmenter-native-malformed-matrix
        COMMAND "${LD_HELPER_TEST_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_native_malformed_matrix.py")
    set_tests_properties(defragmenter-native-malformed-matrix PROPERTIES
        ENVIRONMENT "DEFRAGMENTER_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
        TIMEOUT 180)

    if(APFS_NATIVE_TEST_SOURCE_DIR)
    add_executable(defragmenter-apfs-native-test
        tests/test_apfs_native.c)
    target_include_directories(defragmenter-apfs-native-test PRIVATE
        "${APFS_NATIVE_TEST_SOURCE_DIR}/native"
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-apfs-native-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-apfs-native-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-apfs-native-test PRIVATE
        defragmenter-apfs-fixture-native defragmenter-core)
    add_test(NAME defragmenter-apfs-native COMMAND defragmenter-apfs-native-test)
    add_test(NAME defragmenter-apfs-native-integration
        COMMAND "${LD_HELPER_TEST_PYTHON}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_apfs_native.py")
    set_tests_properties(defragmenter-apfs-native-integration PROPERTIES
        ENVIRONMENT "DEFRAGMENTER_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}"
        TIMEOUT 120)

    endif()
    # Original Minix native fixture and regression now live in Filesystem-Minix.
    # Only the independently built fixture is used to exercise Defragmenter's
    # SO loader in transaction tests.
    set(MINIX_NATIVE_FIXTURE_PATH "" CACHE FILEPATH
        "Path to the qualified independent Minix test-media fixture")
    if(MINIX_NATIVE_FIXTURE_PATH AND BUILD_TESTING)
        add_test(NAME defragmenter-minix-transaction
            COMMAND "${LD_HELPER_TEST_PYTHON}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_minix_transaction.py")
        if(TARGET defragmenter-minix-test-worker)
            set(MINIX_TEST_WORKER "$<TARGET_FILE:defragmenter-minix-test-worker>")
        else()
            set(MINIX_TEST_WORKER "$<TARGET_FILE:defragmenter-minix-worker>")
        endif()
        set_tests_properties(defragmenter-minix-transaction PROPERTIES
            ENVIRONMENT "PYTHONDONTWRITEBYTECODE=1;DEFRAGMENTER_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR};DEFRAGMENTER_MINIX_FIXTURE=${MINIX_NATIVE_FIXTURE_PATH};DEFRAGMENTER_MINIX_WORKER=${MINIX_TEST_WORKER}"
            TIMEOUT 120)
    endif()

    # Native SWAP engine regression moved to Filesystem-Swap's independent CI.

    # XFS native and metadata regression tests are compiled and run by the
    # independent Filesystem-XFS build, not from copied source here.

    # libext2fs is a test-only independent fixture/oracle. A production build
    # with BUILD_TESTING=OFF must configure and link without e2fsprogs headers
    # or libraries.
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(EXT2FS REQUIRED IMPORTED_TARGET ext2fs)
    find_library(COM_ERR_LIBRARY com_err REQUIRED)

    add_executable(defragmenter-ext-fixture tests/make_ext4_image.c)
    target_compile_options(defragmenter-ext-fixture PRIVATE
        ${LD_WARNING_FLAGS} -Wno-deprecated-declarations)
    target_link_libraries(defragmenter-ext-fixture PRIVATE
        PkgConfig::EXT2FS ${COM_ERR_LIBRARY})

    add_executable(defragmenter-native-core-test tests/test_native_core.c)
    target_include_directories(defragmenter-native-core-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-native-core-test PRIVATE ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-native-core-test PRIVATE defragmenter-core)
    add_test(NAME defragmenter-native-core COMMAND defragmenter-native-core-test)
    add_executable(defragmenter-mounted-image-identity-test
        tests/test_mounted_image_identity.c)
    target_include_directories(defragmenter-mounted-image-identity-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-mounted-image-identity-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-mounted-image-identity-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-mounted-image-identity-test PRIVATE defragmenter-core)
    add_test(NAME defragmenter-mounted-image-identity
        COMMAND defragmenter-mounted-image-identity-test)
    # Filesystem-owned FAT Common V2 tests compile with their independent SOs.
    # Defragmenter never embeds the obsolete FAT V1 process-host worker.

    # Derive the consumer programs from targets in this build. A cached
    # production build may still contain stale disposable worker binaries.
    set(V2_CONSUMER_ENV
        "IFS_TEST_MODULE_PARENT=${OFS_DEFRAG_TEST_MODULE_PARENT}"
        "DEFRAGMENTER_FAT_WORKER=${FAT_WORKER_FOR_TESTS}")
    foreach(format IN ITEMS affs btrfs exfat ext hfs hfsplus ntfs xfs)
        string(TOUPPER "${format}" upper)
        if(TARGET defragmenter-${format}-test-worker)
            list(APPEND V2_CONSUMER_ENV
                "DEFRAGMENTER_${upper}_WORKER=$<TARGET_FILE:defragmenter-${format}-test-worker>")
        endif()
    endforeach()
    if(TARGET defragmenter-mapper-v2-test)
        list(APPEND V2_CONSUMER_ENV "DEFRAGMENTER_MAPPER=$<TARGET_FILE:defragmenter-mapper-v2-test>")
    endif()
    add_test(NAME defragmenter-tests
             COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/tests/run_tests.sh
                     ${FAT_WORKER_FOR_TESTS})
    set_tests_properties(defragmenter-tests PROPERTIES RESOURCE_LOCK defragmenter_media_space
        ENVIRONMENT "${V2_CONSUMER_ENV}")
    # Legacy crash-journal tests depend on the retired process-host ABI.
    # Provider-owned V2 recovery tests must run before any FAT SO advertises
    # DEFRAG.RECOVER; the current reader has only the verified MAP capability.
endif()
