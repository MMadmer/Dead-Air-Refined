#pragma once

namespace xray::render
{
struct light_indirect
{
    Fvector P;
    Fvector D;
    float E;
};
} // namespace xray::render
