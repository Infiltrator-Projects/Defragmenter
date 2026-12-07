# SPDX-License-Identifier: GPL-3.0-or-later
if(NOT DEFINED LD_BINARY_DIR)
    message(FATAL_ERROR "LD_BINARY_DIR is required")
endif()

set(_root "${LD_BINARY_DIR}/test-media-install-root")
file(REMOVE_RECURSE "${_root}")

execute_process(
    COMMAND "${CMAKE_COMMAND}" -E env "DESTDIR=${_root}"
            "${CMAKE_COMMAND}" --install "${LD_BINARY_DIR}" --prefix /usr
    RESULT_VARIABLE _install_result
    OUTPUT_VARIABLE _install_stdout
    ERROR_VARIABLE _install_stderr)
if(NOT _install_result EQUAL 0)
    message(FATAL_ERROR
        "staged Test Media install failed (${_install_result})\n${_install_stdout}\n${_install_stderr}")
endif()

foreach(_path IN ITEMS
    "Programs/defragmenter-test-media"
    "Programs/defragmenter"
    "System/Commands/Defragmenter/defragmenter-mapper"
    "System/Commands/Defragmenter/defragmenter-operation-engine"
    "System/Commands/Defragmenter/defragmenter-privileged-helper"
    "System/Resources/Icons/defragmenter.png"
    "System/Resources/Themes/Defragmenter/art/hero-landscape.jpg"
    "usr/share/applications/io.github.defragmenter.TestMedia.desktop")
    if(NOT EXISTS "${_root}/${_path}")
        message(FATAL_ERROR "staged Test Media install is missing ${_path}")
    endif()
endforeach()

# Installed Test Media must not contain development-only image creation or
# recovery fault-injection code. These literals uniquely identify the private
# disposable-image routines and the old redundant scratch directory.
file(STRINGS "${_root}/Programs/defragmenter-test-media" _image_fixture_strings
    REGEX "defragmenter-provider-check[.]|defragmenter-recovery[.]|defragmenter-test-media[.]XXXXXX|Disposable Common V2 payload corruption qualification")
if(_image_fixture_strings)
    message(FATAL_ERROR "Installed Test Media includes development fixture code: ${_image_fixture_strings}")
endif()

# CMake only stages binaries and resources. The Debian builder creates the
# one flat Defragmenter.pdf *after* this cmake --install step. The standalone
# package and native-RUN tests assert the document's presence and identity.
# A CMake staged install must never resurrect the obsolete documentation folder.
if(EXISTS "${_root}/System/Resources/Documentation/Defragmenter")
    message(FATAL_ERROR "staged Test Media install resurrected legacy documentation folder")
endif()

foreach(_legacy IN ITEMS ofs ffs ufs)
    if(EXISTS "${_root}/System/Commands/Defragmenter/test-media-mkfs-${_legacy}")
        message(FATAL_ERROR "legacy Test Media helper installed: ${_legacy}")
    endif()
endforeach()
file(GLOB_RECURSE _commands RELATIVE "${_root}/System/Commands/Defragmenter"
    "${_root}/System/Commands/Defragmenter/*")
foreach(_command IN LISTS _commands)
    if(NOT _command MATCHES "^defragmenter-(mapper|operation-engine|privileged-helper)$")
        message(FATAL_ERROR "Unexpected installed filesystem consumer: ${_command}")
    endif()
endforeach()
file(REMOVE_RECURSE "${_root}")
message(STATUS "Test Media staged install contains only generic Common V2 consumers")
