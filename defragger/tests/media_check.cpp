// SPDX-License-Identifier: GPL-3.0-or-later
// Structural and numerical invariants for the Common V2 consumer tests.
#include "../ci/record.hpp"
#include <limits>
using namespace records;
static void fat(const Value &v, const string &format) {
    require(v.at("backend_id").text() == format && v.at("fragmented_files").count() >= 8 &&
            v.at("unknown_bytes").count() == 0 && v.at("map_accuracy").text()=="exact-allocation",
            "Expected a fragmented FAT image and exact mapping");
    const auto &dirs = v.at("fragmented_directories");
    require(v.at("directory_fragmentation_available").flag() ? dirs.count()==0 : dirs.type==Value::Null,
            "Incorrect directory count");
    const auto &cells = v.at("cells").array();
    require(v.at("cell_count").count()==1 && cells.size()==1 && cells.front().at("fragmented").count()>0,
            "Expected a fragmented overview cell");
}
int main(int argc, char **argv) try {
    require(argc==4 || argc==5, "Expected check, format and record");
    string mode=argv[1], fs=argv[2];
    auto v=load(argv[3]);
    if (mode=="fat") {
        fat(v,fs);
    } else if (mode=="detail" && argc==5) {
        auto one=load(argv[4]);
        fat(one,fs);
        for (auto key : {"fragmented_files","free_bytes","used_bytes"})
            require(v.at(key).count()==one.at(key).count(), "Map totals changed");
        auto &cells=v.at("cells").array();
        require(v.at("cell_count").count()==128 && cells.size()==128, "Incorrect detail resolution");
        std::uint64_t sum=0;
        for (auto &cell:cells) {
            auto n=cell.at("fragmented").count();
            require(n <= std::numeric_limits<std::uint64_t>::max()-sum,"Cell total overflow");
            sum+=n;
        }
        require(sum==one.at("cells").array().front().at("fragmented").count(), "Fragmented total changed");
    } else if (mode=="inventory") {
        bool found=false;
        for (auto &m:v.at("modules").array()) {
            if (m.at("format_id").text()!=fs || m.at("abi").count()!=2) continue;
            if (fs=="ffs" && !(m.at("group_mask").count()==76 && m.at("capabilities").count()==1 &&
                              m.at("defrag_group").flag())) continue;
            found=true;
        }
        require(found,"Missing Common V2 module or capabilities");
    } else {
        require(v.at("filesystem").text()==fs,"Wrong filesystem");
        if (mode!="sector") require(v.at("abi").count()==2,"Expected ABI 2");
        if (mode=="map" || mode=="mapped" || mode=="paged") {
            auto n=v.at("extent_count").count();
            require(n==v.at("extents").array().size(), "Extent count mismatch");
            if (mode=="mapped") require(n>0,"Missing extent");
            if (mode=="paged") require(n>32,"Map did not require pagination");
        } else {
            require(mode=="source" || mode=="volume" || mode=="sector" || mode=="query" || mode=="ufs",
                    "Unknown volume check");
            if (mode!="source") require(v.at("total_bytes").count()>0,"Missing volume size");
            if (mode=="source" || mode=="query" || mode=="ufs")
                require(v.at("source").text()=="Common V2 VOLUME_QUERY","Wrong query source");
            if (mode=="ufs")
                require(v.at("variant").count()==3 && v.at("block_bytes").count()==65536 &&
                        v.at("free_bytes").count()>0 && v.at("free_bytes").count()<v.at("total_bytes").count(),
                        "Invalid UFS geometry");
        }
    }
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
