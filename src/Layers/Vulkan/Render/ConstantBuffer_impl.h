#pragma once

namespace xray::render
{
IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fmatrix& A)
{
    VERIFY(RC_float == C->type);
    Fvector4 data[4];
    u32 rows = 0;
    switch (L.cls)
    {
    case RC_2x4:
        VERIFY(u32((u32)L.index + 2 * lineSize) <= values.size());
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        rows = 2;
        break;
    case RC_3x4:
        VERIFY(u32((u32)L.index + 3 * lineSize) <= values.size());
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        data[2].set(A.i.z, A.j.z, A.k.z, A.c.z);
        rows = 3;
        break;
    case RC_4x4:
        VERIFY(u32((u32)L.index + 4 * lineSize) <= values.size());
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        data[2].set(A.i.z, A.j.z, A.k.z, A.c.z);
        data[3].set(A._14_, A._24_, A._34_, A._44_);
        rows = 4;
        break;
    default: return RefuseMatrix(*C);
    }
    values.update(L.index, data, rows * lineSize);
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fvector4& A)
{
    VERIFY(RC_float == C->type);
    VERIFY(RC_1x4 == L.cls || RC_1x3 == L.cls || RC_1x2 == L.cls);

    VERIFY(u32((u32)L.index + lineSize) <= values.size());

    size_t count = 4;
    switch (L.cls)
    {
    case RC_1x2: count = 2; break;
    case RC_1x3: count = 3; break;
    case RC_1x4: count = 4; break;
    default: break;
    }

    values.update(L.index, &A[0], count * sizeof(float));
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, const Ivector4& A)
{
    VERIFY(RC_float != C->type);
    VERIFY(RC_1x4 == L.cls);
    VERIFY(u32((u32)L.index + sizeof(A)) <= values.size());
    values.update(L.index, &A, sizeof(A));
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, float A)
{
    VERIFY(RC_float == C->type);
    VERIFY(RC_1x1 == L.cls);
    VERIFY(u32((u32)L.index + sizeof(float)) <= values.size());
    values.update(L.index, &A, sizeof(A));
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, int A)
{
    VERIFY(RC_int == C->type);
    VERIFY(RC_1x1 == L.cls);
    VERIFY(u32((u32)L.index + sizeof(int)) <= values.size());
    values.update(L.index, &A, sizeof(A));
}

IC void CConstantBuffer::seta(ConstantValues& values, R_constant* C, R_constant_load& L, u32 e, const Fmatrix& A)
{
    VERIFY(RC_float == C->type);
    u32 base = 0;
    Fvector4 data[4];
    u32 rows = 0;
    switch (L.cls)
    {
    case RC_2x4:
        base = (u32)L.index + 2 * lineSize * e;
        if ((base + 2 * lineSize) > values.size())
            return;
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        rows = 2;
        break;
    case RC_3x4:
        base = (u32)L.index + 3 * lineSize * e;
        if ((base + 3 * lineSize) > values.size())
            return;
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        data[2].set(A.i.z, A.j.z, A.k.z, A.c.z);
        rows = 3;
        break;
    case RC_4x4:
        base = (u32)L.index + 4 * lineSize * e;
        if ((base + 4 * lineSize) > values.size())
            return;
        data[0].set(A.i.x, A.j.x, A.k.x, A.c.x);
        data[1].set(A.i.y, A.j.y, A.k.y, A.c.y);
        data[2].set(A.i.z, A.j.z, A.k.z, A.c.z);
        data[3].set(A._14_, A._24_, A._34_, A._44_);
        rows = 4;
        break;
    default: return RefuseMatrix(*C);
    }
    values.update(base, data, rows * lineSize);
}

IC void CConstantBuffer::seta(ConstantValues& values, R_constant* C, R_constant_load& L, u32 e, const Fvector4& A)
{
    VERIFY(RC_float == C->type);
    VERIFY(RC_1x4 == L.cls || RC_1x3 == L.cls || RC_1x2 == L.cls);

    static const u16 lineSize = 4 * sizeof(float);
    // e is a runtime array index (bone palette, light arrays): the bound has to hold in release.
    u32 base = (u32)L.index + lineSize * e;
    if ((base + lineSize) > values.size())
        return;
    values.update(base, &A, sizeof(A));
}
} // namespace xray::render
