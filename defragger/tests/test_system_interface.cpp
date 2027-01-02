// SPDX-License-Identifier: GPL-3.0-or-later
// Run against the same four installed libraries as the desktop, without a display.
#include "../native/system/interface.hpp"
#include <array>
#include <cstdio>
#include <cstring>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Failed at line %d\n", __LINE__); return 1; } } while (false)
int main(int argc, char **argv) {
    try {
        const auto &api = defragger::ui::libraries();
        std::array<std::uint32_t, 10> pixels{};
        defragger::ui::MapRaster paint(pixels.data(), 4, 2, 5, 7);
        paint.put(2); paint.repeat(); paint.put(3); paint.repeat(); paint.repeat(); paint.put(8);
        paint.flush();
        CHECK((pixels == std::array<std::uint32_t,10>{2,2,3,3,0,3,8,7,7,0}));
        CHECK(api.visual->GT_FilterIMsg(gadtools::Scope::SingleSelection, 1));
        CHECK(!api.visual->GT_FilterIMsg(gadtools::Scope::SingleSelection, 0));
        CHECK(api.visual->GT_SetGadgetAttrsA({0,0,3,4,false}).fraction == 0.75);
        int count = 0;
        const gadtools::Renderer renderer{
            [](const gadtools::Gadget &g) -> void * { return g.model; },
            [](void *p, void *, gadtools::Kind) { ++*static_cast<int *>(p); },
            [](void *, void *) {}
        };
        gadtools::Gadget gadget{gadtools::Kind::Row};
        gadget.model = gadget.child = &count;
        CHECK(api.visual->CreateGadgetA(renderer, gadget) == &count && count == 1);
        const intuition::WindowHost window{
            sizeof(intuition::WindowHost), [](void *p) { return p; }, [](void *,const char *) {},
            [](void *,void *) {}, [](void *,bool) {}, [](void *,bool) {}, [](void *,bool) {},
            [](void *p,int w,int h) { *static_cast<int *>(p) = w + h; }
        };
        const intuition::WindowTags tags{&count,nullptr,"Defragmenter",1480,900,false,false,true};
        CHECK(api.OpenWindowTagList(&window,&tags) == &count && count == 2380);
        const intuition::RequestHost request{
            sizeof(intuition::RequestHost), [](const char *) -> void * { static int object; return &object; },
            [](void *,const char *) {}, [](void *,const char *const *,int,int) {}, [](void *,void *) {},
            [](void *,void *,intuition::Response response,void *p) { response(-4,nullptr,p); },
            [](void *) {}
        };
        const char *buttons[]{"Cancel","Continue",nullptr};
        const intuition::EasyRequest spec{&count,"Confirm",nullptr,buttons,0,0};
        auto *q = api.BuildEasyRequestArgs(&request,&spec);
        CHECK(q && api.SysReqHandler(q,[](int n,void *,void *p) { *static_cast<int *>(p) = n; },&count));
        api.FreeSysRequest(q);
        CHECK(count == 0);
        if (argc == 2 && !std::strcmp(argv[1],"--no-asl")) return api.AslRequest ? 1 : 0;
        CHECK(api.AslRequest && api.AllocAslRequest && api.FreeAslRequest);
        const AslHost host{
            sizeof(AslHost), [](void *p) { return p; }, [](void *) {},
            [](const char *,void *) -> void * { static int object; return &object; },
            [](void *,void *,AslDone done,void *p) { done(p,"/disk.img",nullptr); },
            [](void *,void *,AslDone,void *) {}
        };
        auto *file = api.AllocAslRequest(&host,ASL_OPEN,"Image",&count,nullptr,
            [](void *p,const char *name,const char *err) {
                *static_cast<int *>(p) = !err && name && !std::strcmp(name,"/disk.img");
            },&count);
        CHECK(file && api.AslRequest(file,nullptr,0) == ASL_OK);
        api.FreeAslRequest(file);
        CHECK(count == 1);
        return 0;
    } catch (const std::exception &ex) { std::fprintf(stderr,"%s\n",ex.what()); return 2; }
}
