// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime.hpp"

extern "C" {
#include "filesystem_module_host.h"
#include "ld_device.h"
#include "version.h"
}

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace {

int usage() {
    std::fputs(
        "usage: defragmenter-operation-engine-cpp "
        "[--list-plugins|--list-installed-modules] OPERATION DEVICE [--filesystem ID] [worker options...]\n"
        "System V hints require --filesystem sysv and "
        "--sysv-layout=pdp-s5-stateless|xenix-v7-le|xenix-v7-be\n",
        stderr);
    return 2;
}

} // namespace

int main(int argc, char** argv) {
    std::string operation;
    std::string device;
    std::string filesystem;
    std::vector<std::string> forwarded;

    for (int index = 1; index < argc; ++index) {
        const std::string token = argv[index];
        if (token == "--version") {
            std::printf("defragmenter-operation-engine-cpp %s\n", LD_VERSION);
            return 0;
        }
        if (token == "--list-plugins") {
            std::puts(defragger::registry_manifest_json().c_str());
            return 0;
        }
        if (token == "--list-installed-modules") {
            return ifs_filesystem_module_list_v2();
        }
        if (token == "--filesystem") {
            if (++index >= argc) return usage();
            filesystem = argv[index];
            continue;
        }
        constexpr const char prefix[] = "--filesystem=";
        if (token.rfind(prefix, 0U) == 0U) {
            filesystem = token.substr(sizeof(prefix) - 1U);
            continue;
        }
        if (operation.empty() && (token.empty() || token[0] != '-')) {
            operation = token;
            continue;
        }
        if (device.empty() && (token.empty() || token[0] != '-')) {
            device = token;
            continue;
        }
        forwarded.push_back(token);
    }

    if (operation.empty() || device.empty()) return usage();

    // Only an exported provider identity may explicitly select a module.
    // Otherwise discover the unique match by probing installed SOs.
    std::transform(filesystem.begin(),filesystem.end(),filesystem.begin(),
        [](unsigned char c){return static_cast<char>(std::tolower(c));});
    if (operation != "defrag" && operation != "growth-defrag" &&
        operation != "recover" && operation != "analyse" &&
        operation != "analyse-json" && operation != "map" &&
        operation != "volume-info" && operation != "map-catalogue") {
        return usage();
    }
    if(!filesystem.empty() && !ifs_fs_format_id_valid(filesystem.c_str())) {
        std::fputs("invalid Common V2 filesystem identifier\n",stderr);
        return 2;
    }
    for (const auto& arg : forwarded) {
        if (arg.rfind("--sysv-layout=",0U)==0U && filesystem!="sysv") {
            std::fputs("An explicit layout requires --filesystem sysv\n",stderr);
            return 2;
        }
    }
    struct stat status {};
    if (stat(device.c_str(), &status) != 0) {
        std::fprintf(stderr,
                     "defragmenter-operation-engine: cannot inspect target "
                     "%s: %s\n",
                     device.c_str(), std::strerror(errno));
        return 2;
    }
    if (!S_ISREG(status.st_mode) && !S_ISBLK(status.st_mode)) {
        std::fprintf(stderr,
                     "defragmenter-operation-engine: target is neither a "
                     "regular image nor a block device\n");
        return 2;
    }
    if (ld_path_is_mounted(device.c_str())) {
        std::fprintf(stderr,
                     "defragmenter-operation-engine: %s or overlapping "
                     "storage is mounted; unmount it before mutation\n",
                     device.c_str());
        return 2;
    }
    if (S_ISBLK(status.st_mode)) {
        bool system_use = true;
        if (ld_block_device_has_system_use(device.c_str(), &system_use) != 0) {
            std::fprintf(stderr,
                         "defragmenter-operation-engine: cannot prove %s "
                         "is free of active system use: %s\n",
                         device.c_str(), std::strerror(errno));
            return 2;
        }
        if (system_use) {
            std::fprintf(stderr,
                         "defragmenter-operation-engine: %s or related "
                         "storage is in active system use (including swap); "
                         "disable that use before mutation\n",
                         device.c_str());
            return 2;
        }
    }

    char module_file[64] = {};
    if(filesystem.empty()) {
        char discovered[IFS_FS_MAX_FORMAT_ID+1u]={};
        const int detection=ifs_filesystem_module_detect_installed_v2(device.c_str(),
            discovered,sizeof(discovered),module_file,sizeof(module_file));
        if(detection!=0) {
            std::fprintf(stderr,"%s\n",ifs_detection_reason(detection));
            return 2;
        }
        filesystem=discovered;
    }
    const bool readonly_volume_query = operation == "volume-info";
    const int lookup_result = readonly_volume_query
        ? ifs_filesystem_module_find_readonly_v2(
              filesystem.c_str(), module_file, sizeof(module_file))
        : ifs_filesystem_module_find_v2(
              filesystem.c_str(), module_file, sizeof(module_file));
    if (lookup_result != 0) {
        std::fprintf(stderr,
                     "defragmenter-operation-engine: no installed trusted "
                     "Common V2 SO qualifies for %s\n", filesystem.c_str());
        return 2;
    }
    const std::string generic_filename(module_file);

    std::vector<std::string> command;
    command.reserve(3U + forwarded.size());
    command.emplace_back("defragmenter-generic-module");
    command.push_back(operation);
    command.push_back(device);
    command.insert(command.end(), forwarded.begin(), forwarded.end());
    std::vector<char*> arguments;
    arguments.reserve(command.size() + 1U);
    for (auto& element : command) arguments.push_back(element.data());
    arguments.push_back(nullptr);
    (void)setenv("LC_ALL", "C", 1);
    (void)setenv("LANG", "C", 1);
    return ifs_filesystem_module_run(
        filesystem.c_str(), generic_filename.c_str(),
        static_cast<int>(command.size()), arguments.data());

}
