#pragma once

namespace xray::render
{
// The rows a shader reads of a matrix: 2, 3 or 4 of its columns, and 0 of a constant that is no matrix.
ICF u32 MatrixRows(u16 cls)
{
    return cls >= RC_2x4 && cls <= RC_4x4 ? cls - RC_2x4 + 2 : 0;
}

ICF void MatrixColumns(const Fmatrix& A, __m128 (&columns)[4])
{
    for (u32 i = 0; i < 4; ++i)
        columns[i] = _mm_loadu_ps(A[i]);
    _MM_TRANSPOSE4_PS(columns[0], columns[1], columns[2], columns[3]);
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fmatrix& A)
{
    VERIFY(RC_float == C->type);
    const u32 rows = MatrixRows(L.cls);
    if (!rows)
        return RefuseMatrix(*C);
    __m128 columns[4];
    MatrixColumns(A, columns);
    values.update_rows(L.index, columns, rows);
}

IC void CConstantBuffer::set(ConstantValues& values, R_constant* C, R_constant_load& L, const Fvector4& A)
{
    VERIFY(RC_float == C->type);
    VERIFY(RC_1x4 == L.cls || RC_1x3 == L.cls || RC_1x2 == L.cls);

    VERIFY(u32((u32)L.index + lineSize) <= values.size());

    if (L.cls == RC_1x2 || L.cls == RC_1x3)
        return values.update(L.index, &A[0], (L.cls == RC_1x2 ? 2 : 3) * sizeof(float));
    const __m128 value = _mm_loadu_ps(&A[0]);
    values.update_rows(L.index, &value, 1);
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
    const u32 rows = MatrixRows(L.cls);
    if (!rows)
        return RefuseMatrix(*C);
    const u32 base = (u32)L.index + rows * lineSize * e;
    if ((base + rows * lineSize) > values.size())
        return;
    __m128 columns[4];
    MatrixColumns(A, columns);
    values.update_rows(base, columns, rows);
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
    const __m128 value = _mm_loadu_ps(&A[0]);
    values.update_rows(base, &value, 1);
}
} // namespace xray::render
