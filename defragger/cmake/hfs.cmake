# SPDX-License-Identifier: GPL-3.0-or-later

# Classic HFS keeps its compatibility binary name while the target now owns
# exact analysis plus bounded Defragment/Growth Defrag/Recover.
if(BUILD_TESTING)
    add_executable(defragmenter-hfs-native-test tests/test_hfs_worker.c)
    target_compile_options(defragmenter-hfs-native-test PRIVATE ${LD_WARNING_FLAGS})
    target_compile_definitions(defragmenter-hfs-native-test PRIVATE
        _FILE_OFFSET_BITS=64 _GNU_SOURCE)
    set(HFS_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-hfs-worker>")
    if(TARGET defragmenter-hfs-test-worker)
        set(HFS_WORKER_FOR_TESTS "$<TARGET_FILE:defragmenter-hfs-test-worker>")
    endif()
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    add_test(NAME defragmenter-hfs-native
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/common_v2_relayout.py" hfs)
    set_tests_properties(defragmenter-hfs-native PROPERTIES
        ENVIRONMENT "${V2_CONSUMER_ENV};DEFRAGMENTER_BUILD_DIR=${CMAKE_CURRENT_BINARY_DIR};DEFRAGMENTER_HFS_WORKER=${HFS_WORKER_FOR_TESTS};PYTHONDONTWRITEBYTECODE=1")
endif()
