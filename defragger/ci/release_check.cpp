// SPDX-License-Identifier: GPL-3.0-or-later
// Validate Defragmenter's release and catalogue records before use.
#include "record.hpp"
#include <set>
using namespace records;
int main(int argc, char **argv) try {
    require(argc>=2,"Missing release check");
    const string operation = argv[1];
    if (operation=="payload" && argc==6) {
        std::cout << "{\"tag_name\":" << quote(argv[2]) << ",\"target_commitish\":" << quote(argv[3])
                  << ",\"name\":" << quote(argv[4]) << ",\"body\":" << quote(argv[5])
                  << ",\"draft\":false,\"prerelease\":false}\n";
        return 0;
    }
    auto r=load();
    if (operation=="protections") {
        std::set<string> required{"deletion","non_fast_forward","required_linear_history"};
        for (auto &item:r.array()) required.erase(item.at("type").text());
        if (!required.empty()) throw std::runtime_error("Missing main protection: "+*required.begin());
    } else if (operation=="identity" && argc==3) {
        require(!r.at("draft").flag() && !r.at("prerelease").flag() &&
                r.at("target_commitish").line()==argv[2],"Unqualified release identity");
    } else if (operation=="upload" && argc==5) {
        const std::set<string> accepted{argv[2],argv[3],argv[4]};
        std::set<string> seen;
        for (auto &asset:r.at("assets").array()) {
            const auto &name=asset.at("name").line();
            require(accepted.count(name) && seen.insert(name).second,"Unexpected or duplicate release asset");
        }
        auto url=r.at("upload_url").line();
        url=url.substr(0,url.find('{'));
        require(url.find("https://uploads.github.com/repos/")==0,"Invalid GitHub upload URL");
        std::cout << url << '\n';
    } else if (operation=="total") {
        std::cout << r.at("assets").array().size() << '\n';
    } else if ((operation=="count" || operation=="digest") && argc==3) {
        const Value *found=nullptr;
        for (auto &asset:r.at("assets").array()) if (asset.at("name").text()==argv[2]) {
            require(!found,"Duplicate release asset");
            found=&asset;
        }
        if (operation=="count") std::cout << (found ? 1 : 0) << '\n';
        else { require(found,"Missing release asset"); std::cout << found->at("digest").line() << '\n'; }
    } else if (operation=="catalogue" && argc==4) {
        for (auto &app:r.array()) {
            if (!app.fields.count("package") || !app.fields.count("sha256")) continue;
            if (app.at("package").text()!=argv[2] || app.at("sha256").text()!=argv[3]) continue;
            std::cout << app.at("version").line() << '\n';
            return 0;
        }
        return 1;
    } else throw std::runtime_error("Invalid release check");
} catch (const std::exception &e) {
    std::cerr << e.what() << '\n';
    return 1;
}
