// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>

namespace graphics {
struct RastPort {
    std::uint32_t *pixels;
    std::size_t count;
    int stride, height;
    int left, top, right, bottom; // Exclusive right and bottom clip edges.
    std::uint32_t colour;
    double thickness=1.6;
    double x=0, y=0;
};
extern "C" {
void RectFill(RastPort &,int x1,int y1,int x2,int y2);
void Move(RastPort &,double x,double y);
void Draw(RastPort &,double x,double y);
void DrawEllipse(RastPort &,double cx,double cy,double rx,double ry);
}
}
