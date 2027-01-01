# SPDX-License-Identifier: GPL-3.0-or-later
# Separate all-C GTK companion for creating and verifying sacrificial test media.

pkg_check_modules(GTK3 REQUIRED IMPORTED_TARGET gtk+-3.0)

add_executable(defragmenter-desktop
    native/desktop.cpp
    native/desktop_map_render.cpp
    native/desktop_process_session.cpp)
target_include_directories(defragmenter-desktop PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/native")
target_compile_options(defragmenter-desktop PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-desktop PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-desktop PRIVATE
    defragmenter-runtime-cpp PkgConfig::GTK3)
set_target_properties(defragmenter-desktop PROPERTIES OUTPUT_NAME defragmenter)
install(PROGRAMS "$<TARGET_FILE:defragmenter-desktop>" DESTINATION "/Programs" RENAME "Defragmenter")

add_library(defragmenter-test-media-core STATIC
    test_media/test_media_core.c
    test_media/test_media_catalogue.c
    test_media/test_media_raw.c
    test_media/test_media_common_v2.c
    test_media/test_media_worker.c
    test_media/test_media_reserved.c)
target_include_directories(defragmenter-test-media-core PUBLIC
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media"
    "${CMAKE_CURRENT_SOURCE_DIR}/native"
    "${LD_GENERATED_DIR}")
target_include_directories(defragmenter-test-media-core PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core"
    "${CMAKE_CURRENT_SOURCE_DIR}/native")
target_compile_options(defragmenter-test-media-core PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-test-media-core PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-test-media-core PUBLIC
    Threads::Threads OpenSSL::Crypto InfiltratrCommon::Common defragmenter-core defragmenter-filesystem-module-host defragmenter-fs-host-services)

add_executable(defragmenter-test-media
    test_media/test_media_main.c
    test_media/test_media_gui.c
    test_media/test_media_theme.c)
target_include_directories(defragmenter-test-media PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/test_media"
    "${LD_GENERATED_DIR}")
target_compile_options(defragmenter-test-media PRIVATE ${LD_WARNING_FLAGS})
target_compile_definitions(defragmenter-test-media PRIVATE
    _FILE_OFFSET_BITS=64 _GNU_SOURCE)
target_link_libraries(defragmenter-test-media PRIVATE
    defragmenter-test-media-core PkgConfig::GTK3 OpenSSL::Crypto)

install(PROGRAMS "$<TARGET_FILE:defragmenter-test-media>" DESTINATION "/Programs" RENAME "Defragmenter Test Media")
install(FILES packaging/io.github.defragmenter.TestMedia.desktop
        DESTINATION share/applications)

if(BUILD_TESTING)
    # Production discovery must accept arbitrary exported IDs, not a
    # curated set of known formats. These providers exist only in tests.
    add_library(defragmenter-catalogue-test-provider SHARED tests/mock_test_media_catalogue_provider.c)
    add_library(defragmenter-catalogue-test-long-provider SHARED tests/mock_test_media_catalogue_provider.c)
    foreach(provider defragmenter-catalogue-test-provider defragmenter-catalogue-test-long-provider)
        target_include_directories(${provider} PRIVATE "${INFILTRATR_COMMON_DIR}/include")
        target_compile_options(${provider} PRIVATE -Wall -Wextra -Wpedantic -Werror)
    endforeach()
    target_compile_definitions(defragmenter-catalogue-test-long-provider PRIVATE
        TEST_CATALOGUE_ID="a-very-long-future-native-provider-identifier-for-gpt")
    add_executable(defragmenter-test-media-catalogue-test tests/test_test_media_catalogue.c)
    target_compile_options(defragmenter-test-media-catalogue-test PRIVATE ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-test-media-catalogue-test PRIVATE
        defragmenter-test-media-core defragmenter-common-v2-test-host)
    add_test(NAME defragmenter-test-media-catalogue
        COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_test_media_catalogue.sh"
          "$<TARGET_FILE:defragmenter-test-media-catalogue-test>"
          "$<TARGET_FILE:defragmenter-catalogue-test-provider>"
          "$<TARGET_FILE:defragmenter-catalogue-test-long-provider>"
          "$<TARGET_FILE:defragmenter-common-v2-test-provider>")
    # The standalone hosted integration runs this on its own disposable image.
    add_executable(defragmenter-test-media-raw-test tests/test_test_media_raw.c tests/test_media_catalogue_fixture.c)
    target_include_directories(defragmenter-test-media-raw-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core")
    target_compile_options(defragmenter-test-media-raw-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-test-media-raw-test PRIVATE _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-test-media-raw-test PRIVATE
        defragmenter-test-media-core)
    add_test(NAME defragmenter-test-media-corpus-contract COMMAND defragmenter-test-media-raw-test)
    # Every fixture creates private media and a private journal. Register them
    # independently so CTest can bound and schedule each complete destructive
    # qualification instead of timing out one serial multi-filesystem command.
    # Start the longer EXT family early; no format, payload or assertion is skipped.
    set(LDTM_NATIVE_FIXTURE_FORMATS
        ext2 ext3 ext4 xfs xfs4 btrfs ntfs
        fat12 fat16 fat32 exfat hfs hfsplus minix3 ufs1 ufs2 zfs)
    foreach(ldtm_fs IN LISTS LDTM_NATIVE_FIXTURE_FORMATS)
        add_test(NAME "defragmenter-test-media-native-${ldtm_fs}"
            COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_test_media_raw.py"
                "${CMAKE_BINARY_DIR}" "${ldtm_fs}")
        set_tests_properties("defragmenter-test-media-native-${ldtm_fs}"
            # Some native profiles fill almost the entire volume.
            # Share a scratch-space lock when running ctest -j.
            PROPERTIES TIMEOUT 1800 RESOURCE_LOCK defragmenter_media_space
                ENVIRONMENT "DEFRAGMENTER_FAT_WORKER=${FAT_WORKER_FOR_TESTS};DEFRAGMENTER_EXT_WORKER=${EXT_WORKER_FOR_TESTS};DEFRAGMENTER_EXT_METADATA_WORKER=${EXT_METADATA_WORKER_FOR_TESTS}")
    endforeach()
    # A missing provider must be refused before any target bytes change.
    add_executable(defragmenter-test-media-missing-so-test
        tests/test_media_missing_so.c)
    target_compile_options(defragmenter-test-media-missing-so-test PRIVATE ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-test-media-missing-so-test PRIVATE OpenSSL::Crypto)
    add_test(NAME defragmenter-test-media-missing-so
        COMMAND "$<TARGET_FILE:defragmenter-test-media-missing-so-test>"
            "$<TARGET_FILE:defragmenter-test-media-raw-test>")
    set_tests_properties(defragmenter-test-media-missing-so PROPERTIES TIMEOUT 300)

    add_executable(defragmenter-swap-native-v2-test tests/test_swap_native_v2.c)
    target_compile_options(defragmenter-swap-native-v2-test PRIVATE ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-swap-native-v2-test PRIVATE OpenSSL::Crypto)
    foreach(swap_id IN ITEMS swap swap0)
        add_test(NAME defragmenter-test-media-native-${swap_id}
            COMMAND "$<TARGET_FILE:defragmenter-swap-native-v2-test>"
                "$<TARGET_FILE:defragmenter-test-media-raw-test>"
                "$<TARGET_FILE:defragmenter-mapper-v2-test>" "${swap_id}")
        set_tests_properties(defragmenter-test-media-native-${swap_id} PROPERTIES TIMEOUT 240
            ENVIRONMENT "IFS_TEST_MODULE_PARENT=${OFS_DEFRAG_TEST_MODULE_PARENT}")
    endforeach()
    add_executable(defragmenter-test-media-gui-test
        tests/test_test_media_gui.c tests/test_media_catalogue_fixture.c test_media/test_media_theme.c)
    target_include_directories(defragmenter-test-media-gui-test PRIVATE
        "${CMAKE_CURRENT_SOURCE_DIR}/test_media" "${LD_GENERATED_DIR}")
    target_compile_options(defragmenter-test-media-gui-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-test-media-gui-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-test-media-gui-test PRIVATE
        defragmenter-test-media-core PkgConfig::GTK3 OpenSSL::Crypto)
    find_program(LDTM_XVFB_RUN xvfb-run)
    if(LDTM_XVFB_RUN)
        add_test(NAME defragmenter-test-media-gui
            COMMAND "${LDTM_XVFB_RUN}" -a -s "-screen 0 1024x768x24"
                "$<TARGET_FILE:defragmenter-test-media-gui-test>")
        set_tests_properties(defragmenter-test-media-gui PROPERTIES TIMEOUT 20)
    endif()
    add_executable(defragmenter-desktop-analysis-test tests/test_desktop_analysis.cpp)
    target_compile_options(defragmenter-desktop-analysis-test PRIVATE ${LD_WARNING_FLAGS})
    target_link_libraries(defragmenter-desktop-analysis-test PRIVATE
        defragmenter-runtime-cpp)
    add_test(NAME defragmenter-desktop-analysis
        COMMAND "$<TARGET_FILE:defragmenter-desktop-analysis-test>")
    set_tests_properties(defragmenter-desktop-analysis PROPERTIES TIMEOUT 20)
    # Pure application policy and geometry checks; no filesystem source,
    # private native engine or alternate fixture constructor is linked.
    add_executable(defragmenter-test-media-test tests/test_test_media.c tests/test_media_catalogue_fixture.c)
    target_compile_options(defragmenter-test-media-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-test-media-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    target_link_libraries(defragmenter-test-media-test PRIVATE
        defragmenter-test-media-core)
    add_test(NAME defragmenter-test-media-core COMMAND defragmenter-test-media-test)
    add_test(NAME defragmenter-test-media-install
        COMMAND "${CMAKE_COMMAND}"
            -DLD_BINARY_DIR=${CMAKE_BINARY_DIR}
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_test_media_install.cmake")
endif()

# Test processes resolve modules only from the explicitly provisioned disposable
# root. Installed tools remain linked to the production host without overrides.
if(TARGET defragmenter-filesystem-module-test-host)
    foreach(test_program defragmenter-test-media-test defragmenter-test-media-raw-test)
        if(TARGET ${test_program})
            target_link_libraries(${test_program} PRIVATE defragmenter-filesystem-module-test-host)
        endif()
    endforeach()
endif()
