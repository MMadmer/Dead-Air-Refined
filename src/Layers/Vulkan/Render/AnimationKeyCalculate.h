#pragma once

#include "xrCore/Animation/AnimationBlendSettings.hpp"

namespace xray::render
{
// Spherical interpolation without trigonometry: the series of D. Eberly, "A Fast and Accurate Algorithm for Computing
// SLERP", eight terms for the shares of both ends at once. It is off by 2e-5 at most, for two keys a right angle apart,
// and by less than the step of a stored key for neighbours in a clip.
ICF __m128 Slerp(const __m128 from, __m128 to, const float t)
{
    constexpr float last = 1.90110745351730037f;
    static constexpr float u[8] = { 1.f / (1 * 3), 1.f / (2 * 5), 1.f / (3 * 7), 1.f / (4 * 9), 1.f / (5 * 11),
        1.f / (6 * 13), 1.f / (7 * 15), last / (8 * 17) };
    static constexpr float v[8] = { 1.f / 3, 2.f / 5, 3.f / 7, 4.f / 9, 5.f / 11, 6.f / 13, 7.f / 15, last * 8 / 17 };

    __m128 cosine = _mm_mul_ps(from, to);
    cosine = _mm_add_ps(cosine, _mm_movehl_ps(cosine, cosine));
    cosine = _mm_add_ss(cosine, _mm_shuffle_ps(cosine, cosine, _MM_SHUFFLE(1, 1, 1, 1)));
    cosine = _mm_shuffle_ps(cosine, cosine, _MM_SHUFFLE(0, 0, 0, 0));
    // The shorter way round.
    const __m128 sign = _mm_and_ps(cosine, _mm_set1_ps(-0.f));
    to = _mm_xor_ps(to, sign);

    const __m128 one = _mm_set1_ps(1.f);
    const __m128 less = _mm_sub_ps(_mm_xor_ps(cosine, sign), one);
    const __m128 share = _mm_setr_ps(1.f - t, t, 0.f, 0.f);
    const __m128 square = _mm_mul_ps(share, share);
    __m128 series = one;
    for (int i = 7; i >= 0; --i)
    {
        const __m128 term = _mm_mul_ps(_mm_sub_ps(_mm_mul_ps(_mm_set1_ps(u[i]), square), _mm_set1_ps(v[i])), less);
        series = _mm_add_ps(one, _mm_mul_ps(term, series));
    }
    const __m128 weights = _mm_mul_ps(share, series);
    return _mm_add_ps(_mm_mul_ps(from, _mm_shuffle_ps(weights, weights, _MM_SHUFFLE(0, 0, 0, 0))),
        _mm_mul_ps(to, _mm_shuffle_ps(weights, weights, _MM_SHUFFLE(1, 1, 1, 1))));
}

IC void KEY_Interp(CKey& D, const CKey& K1, const CKey& K2, float delta)
{
    VERIFY(_valid(delta));
    VERIFY(delta >= 0.f && delta <= 1.f);
    _mm_storeu_ps(&D.Q.x, Slerp(_mm_loadu_ps(&K1.Q.x), _mm_loadu_ps(&K2.Q.x), delta));
    D.T.lerp(K1.T, K2.T, delta);
}
struct ConsistantKey
{
    const CKey* K;
    float w;

    void set(const CKey* _K, float _w)
    {
        K = _K;
        w = _w;
    }
};

IC bool operator<(const ConsistantKey& A, const ConsistantKey& B) // note: inverse operator
{
    return A.w > B.w;
}
IC void MakeKeysSelected(ConsistantKey* keys, int count)
{
    // sort in decreasing order
    std::sort(keys, keys + count);
}

ICF __m128 QR2Quat(const CKeyQR& K)
{
    const __m128i packed = _mm_loadl_epi64(reinterpret_cast<const __m128i*>(&K));
    const __m128i wide = _mm_srai_epi32(_mm_unpacklo_epi16(packed, packed), 16);
    return _mm_mul_ps(_mm_cvtepi32_ps(wide), _mm_set1_ps(KEY_QuantI));
}

IC void QR2Quat(const CKeyQR& K, Fquaternion& Q) { _mm_storeu_ps(&Q.x, QR2Quat(K)); }

IC void QT8_2T(const CKeyQT8& K, const CMotion& M, Fvector& T)
{
    T.x = float(K.x1) * M._sizeT.x + M._initT.x;
    T.y = float(K.y1) * M._sizeT.y + M._initT.y;
    T.z = float(K.z1) * M._sizeT.z + M._initT.z;
}

IC void QT16_2T(const CKeyQT16& K, const CMotion& M, Fvector& T)
{
    T.x = float(K.x1) * M._sizeT.x + M._initT.x;
    T.y = float(K.y1) * M._sizeT.y + M._initT.y;
    T.z = float(K.z1) * M._sizeT.z + M._initT.z;
}

IC void Dequantize(CKey& K, const CBlend& BD, const CMotion& M)
{
    CKey* D = &K;
    const CBlend* B = &BD;
    float time = B->timeCurrent * float(SAMPLE_FPS);
    VERIFY(time >= 0.f);
    u32 frame = iFloor(time);
    float delta = time - float(frame);
    u32 count = M.get_count();
    // The blend wraps timeCurrent, so the frame is inside the clip except on the tick it
    // wraps. A branch the predictor gets right beats the integer divide % compiles to for
    // a runtime divisor, and this runs per bone per blend per frame.
    const u32 currentFrame = frame < count ? frame : frame % count;
    const u32 nextFrame = currentFrame + 1 == count ? 0 : currentFrame + 1;
    // rotation
    if (M.test_flag(flRKeyAbsent))
    {
        const CKeyQR* K2 = &M._keysR[0];
        QR2Quat(*K2, D->Q);
    }
    else
    {
        const __m128 q = Slerp(QR2Quat(M._keysR[currentFrame]), QR2Quat(M._keysR[nextFrame]), clampr(delta, 0.f, 1.f));
        _mm_storeu_ps(&D->Q.x, q);
    }

    // translate
    if (M.test_flag(flTKeyPresent))
    {
        Fvector T1, T2;
        if (M.test_flag(flTKey16IsBit))
        {
            const CKeyQT16* K1t = &M._keysT16[currentFrame];
            const CKeyQT16* K2t = &M._keysT16[nextFrame];

            QT16_2T(*K1t, M, T1);
            QT16_2T(*K2t, M, T2);
        }
        else
        {
            const CKeyQT8* K1t = &M._keysT8[currentFrame];
            const CKeyQT8* K2t = &M._keysT8[nextFrame];

            QT8_2T(*K1t, M, T1);
            QT8_2T(*K2t, M, T2);
        }
        D->T.lerp(T1, T2, delta);
    }
    else
    {
        D->T.set(M._initT);
    }
}

IC void MixInterlerp(
    CKey& Result, const CKey* R, const CBlend* const BA[MAX_BLENDED], const float* amounts, u32 b_count)
{
    VERIFY(MAX_BLENDED >= b_count);
    switch (b_count)
    {
    case 0:
        Result.Q.set(0, 0, 0, 0);
        Result.T.set(0, 0, 0);
        break;
    case 1:
        Result = R[0];
        break;
    case 2:
    {
        const float w0 = AnimationBlend::ApplyCurve(amounts[0], BA[0]->blendPower);
        const float w1 = AnimationBlend::ApplyCurve(amounts[1], BA[1]->blendPower);
        float ws = w0 + w1;
        float w;
        if (fis_zero(ws))
            w = 0;
        else
            w = w1 / ws;
        KEY_Interp(Result, R[0], R[1], clampr(w, 0.f, 1.f));
    }
    break;
    default:
    {
        float total = 0;
        ConsistantKey S[MAX_BLENDED];
        for (u32 i = 0; i < b_count; i++)
            S[i].set(R + i, AnimationBlend::ApplyCurve(amounts[i], BA[i]->blendPower));

        std::sort(S, S + b_count);
        CKey tmp;
        total = S[0].w;
        tmp = *S[0].K;
        for (u32 cnt = 1; cnt < b_count; cnt++)
        {
            total += S[cnt].w;
            float d;
            if (fis_zero(total))
                d = 0.0f;
            else
                d = S[cnt].w / total;

            clampr(d, 0.f, 1.f);

            KEY_Interp(Result, tmp, *S[cnt].K, d);
            tmp = Result;
        }
    }
    break;
    }
}

IC void key_sub(CKey& rk, const CKey& k0, const CKey& k1) // sub right
{
    Fquaternion q;
    q.inverse(k1.Q);
    rk.Q.mul(k0.Q, q);
    // rk.Q.normalize();//?
    rk.T.sub(k0.T, k1.T);
}

IC void key_add(CKey& res, const CKey& k0, const CKey& k1) // add right
{
    res.Q.set(Fquaternion().mul(k0.Q, k1.Q));
    res.T.add(k0.T, k1.T);
}
IC void q_scale(Fquaternion& q, float v)
{
    float angl;
    Fvector ax;
    q.get_axis_angle(ax, angl);
    q.rotation(ax, angl * v);
}
IC void key_scale(CKey& res, const CKey& k, float v)
{
    res = k;
    q_scale(res.Q, v);
    res.T.mul(v);
}
IC void key_mad(CKey& res, const CKey& k0, const CKey& k1, float v)
{
    CKey k;
    key_scale(k, k1, v);
    key_add(res, k, k0);
}

IC void keys_substruct(CKey* R, const CKey* BR, int b_count)
{
    for (int i = 0; i < b_count; i++)
    {
        CKey r;
        key_sub(r, R[i], BR[i]);
        R[i] = r;
    }
}

IC float DET(const Fmatrix& a)
{
    return ((a._11 * (a._22 * a._33 - a._23 * a._32) - a._12 * (a._21 * a._33 - a._23 * a._31) +
        a._13 * (a._21 * a._32 - a._22 * a._31)));
}

IC bool check_scale(const Fmatrix& m)
{
    float det = DET(m);
    return (0.8f < det && det < 1.3f);
}

IC void process_single_channel(
    CKey& Result, const animation::channel_def& /*ch*/, const CKey* R, const CBlend* const BA[MAX_BLENDED],
    const float* amounts, int b_count)
{
    MixInterlerp(Result, R, BA, amounts, b_count);
    VERIFY(_valid(Result.T));
    VERIFY(_valid(Result.Q));
}
IC void MixChannels(CKey& Result, const CKey* R, const animation::channel_def* BA, u32 b_count)
{
    VERIFY(b_count > 0);
    Result = R[0];

    float lerp_factor_sum = 0.f;
    for (u32 i = 1; i < b_count; i++)
        switch (BA[i].rule.extern_)
        {
        case animation::add: key_mad(Result, CKey(Result), R[i], BA[i].factor); break;

        case animation::lerp:
            lerp_factor_sum += BA[i].factor;
            KEY_Interp(Result, CKey(Result), R[i], BA[i].factor / lerp_factor_sum);
            break;
        default: NODEFAULT;
        }
    VERIFY(_valid(Result.T));
    VERIFY(_valid(Result.Q));
}
} // namespace xray::render
