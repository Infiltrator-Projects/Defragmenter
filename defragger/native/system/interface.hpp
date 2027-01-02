// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "library.h"
#include "asl_host.hpp"
#include "graphics.hpp"
#include "visual.hpp"
#include "window_host.hpp"
#include <stdexcept>

namespace defragger::ui {
// Loaded once on first use, after the program has entered graphical mode.
// Each object retains the descriptor from which its code was loaded.
class Interface {
    struct Module {
        LdLibrary lib{};
        ~Module() { ld_library_close(&lib); }
    } intuitionLib, graphicsLib, gadgetsLib, aslLib;
public:
    decltype(&intuition::OpenWindowTagList) OpenWindowTagList{};
    decltype(&intuition::BuildEasyRequestArgs) BuildEasyRequestArgs{};
    decltype(&intuition::SysReqHandler) SysReqHandler{};
    decltype(&intuition::FreeSysRequest) FreeSysRequest{};
    decltype(&graphics::RectFill) RectFill{};
    decltype(&gadtools::GetVisualInfoA) GetVisualInfoA{};
    const gadtools::VisualInfo *visual{};
    decltype(&::AllocAslRequest) AllocAslRequest{};
    decltype(&::AslRequest) AslRequest{};
    decltype(&::FreeAslRequest) FreeAslRequest{};

    Interface(const Interface &) = delete;
    Interface &operator=(const Interface &) = delete;
    Interface() {
        struct Directory {
            int fd = ld_library_directory(1);
            ~Directory() { if (fd >= 0) close(fd); }
        } dir;
        if (ld_library_open(&intuitionLib.lib, dir.fd, "Intuition.so") ||
            LD_LIBRARY_SYMBOL(intuitionLib.lib, this, OpenWindowTagList) ||
            LD_LIBRARY_SYMBOL(intuitionLib.lib, this, BuildEasyRequestArgs) ||
            LD_LIBRARY_SYMBOL(intuitionLib.lib, this, SysReqHandler) ||
            LD_LIBRARY_SYMBOL(intuitionLib.lib, this, FreeSysRequest))
            throw std::runtime_error("Intuition.so is required for windows and requesters.");
        if (ld_library_open(&graphicsLib.lib, dir.fd, "Graphics.so") ||
            LD_LIBRARY_SYMBOL(graphicsLib.lib, this, RectFill))
            throw std::runtime_error("Graphics.so is required for the allocation map.");
        if (ld_library_open(&gadgetsLib.lib, dir.fd, "GadTools.so") ||
            LD_LIBRARY_SYMBOL(gadgetsLib.lib, this, GetVisualInfoA) ||
            !(visual = GetVisualInfoA(sizeof(gadtools::VisualInfo))) ||
            visual->size != sizeof(*visual) || !visual->CreateGadgetA ||
            !visual->GT_SetGadgetAttrsA || !visual->GT_FilterIMsg)
            throw std::runtime_error("GadTools.so is required for desktop controls.");
        // A missing file requester must not disable disk analysis.
        if (ld_library_open(&aslLib.lib, dir.fd, "ASL.so") ||
            LD_LIBRARY_SYMBOL(aslLib.lib, this, AllocAslRequest) ||
            LD_LIBRARY_SYMBOL(aslLib.lib, this, AslRequest) ||
            LD_LIBRARY_SYMBOL(aslLib.lib, this, FreeAslRequest)) {
            AllocAslRequest = nullptr;
            AslRequest = nullptr;
            FreeAslRequest = nullptr;
        }
    }
};

inline const Interface &libraries() {
    static const Interface api;
    return api;
}

// Consecutive source cells with the same colour form one inclusive span.
// Never let a span cross a row boundary or overwrite the clipped area.
class MapRaster {
    const Interface &api = libraries();
    graphics::RastPort port;
    int left = 0, x = 0, y = 0;
public:
    MapRaster(std::uint32_t *data, int width, int height, int stride, std::uint32_t background)
        : port{data, static_cast<std::size_t>(stride) * static_cast<std::size_t>(height),
               stride, height, 0, 0, width, height, background} {
        api.RectFill(port, 0, 0, width - 1, height - 1);
    }
    void flush() {
        if (x > left) api.RectFill(port, left, y, x - 1, y);
        left = x;
    }
    void put(std::uint32_t colour) {
        if (colour != port.colour) {
            flush();
            port.colour = colour;
        }
        if (++x == port.right) {
            flush();
            x = left = 0;
            ++y;
        }
    }
    void repeat() { put(port.colour); }
};
} // namespace defragger::ui
