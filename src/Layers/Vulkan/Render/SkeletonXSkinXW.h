#pragma once

namespace xray::render
{
void Skin1W(vertRender* D, vertBoned1W* S, u32 vCount, const Fmatrix* Bones);
void Skin2W(vertRender* D, vertBoned2W* S, u32 vCount, const Fmatrix* Bones);
void Skin3W(vertRender* D, vertBoned3W* S, u32 vCount, const Fmatrix* Bones);
void Skin4W(vertRender* D, vertBoned4W* S, u32 vCount, const Fmatrix* Bones);
} // namespace xray::render
