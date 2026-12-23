#pragma once

namespace xray::render
{
#pragma pack(push, 2)
struct vertRender // T&B are not skinned, because skinning occurs always in hardware
{
    Fvector P;
    Fvector N;
    float u, v;
};
#pragma pack(pop)
} // namespace xray::render
