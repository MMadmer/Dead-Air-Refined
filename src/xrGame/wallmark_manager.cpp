#include "StdAfx.h"
#include "wallmark_manager.h"
#include "Level.h"
#include "xrMaterialSystem/GameMtlLib.h"
#include "xrPhysics/CalculateTriangle.h"
#include "xrEngine/profiler.h"
#ifdef DEBUG
#include "PHDebug.h"
#endif

CWalmarkManager::~CWalmarkManager() { m_wallmarks->clear(); }

void CWalmarkManager::Load(IGameObject* owner)
{
    m_owner = owner;
    m_wallmarks->clear();

    pcstr section = "explosion_marks";
    if (!pSettings->section_exist(section))
        return;
    m_trace_dist = pSettings->r_float(section, "dist");
    m_size = pSettings->r_float(section, "size");
    m_max_count = pSettings->r_u32(section, "max_count");

    string256 tmp;
    pcstr marks = pSettings->r_string(section, "wallmarks");
    const int count = _GetItemCount(marks);
    for (int k = 0; k < count; ++k)
        m_wallmarks->AppendMark(_GetItem(marks, k, tmp));
}

float Distance(
    const Fvector& rkPoint, const Fvector rkTri[3], float& pfSParam, float& pfTParam, Fvector& closest, Fvector& dir);

void CWalmarkManager::PlaceWallmarks(const Fvector& pos)
{
    if (m_wallmarks->empty())
        return;

    XRC.box_query(0, Level().ObjectSpace.GetStaticModel(), pos, Fvector().set(m_trace_dist, m_trace_dist, m_trace_dist));

    CDB::TRI* T_array = Level().ObjectSpace.GetStaticTris();
    Fvector* V_array = Level().ObjectSpace.GetStaticVerts();
    u32 wm_count = 0;

    for (auto &Res : *XRC.r_get())
    {

        if (wm_count >= m_max_count)
            break;

        //.		Triangle					tri;
        Fvector end_point;
        //.		ETriDist					c;
        Fvector pdir;
        float pfSParam;
        float pfTParam;

        Fvector _tri[3];

        CDB::TRI* _t = T_array + Res.id;

        _tri[0] = V_array[_t->verts[0]];
        _tri[1] = V_array[_t->verts[1]];
        _tri[2] = V_array[_t->verts[2]];

        float dist = Distance(pos, _tri, pfSParam, pfTParam, end_point, pdir);

        float test = dist - EPS_L;

        if (test > 0.f)
        {
            if (Level().ObjectSpace.RayTest(pos, pdir, test, collide::rqtStatic, nullptr, m_owner))
                continue;
        }
        if (fis_zero(pfSParam) || fis_zero(pfTParam) || fsimilar(pfSParam, 1.0f) || fsimilar(pfTParam, 1.0f))
            continue;

        if (dist <= m_trace_dist)
        {
            GEnv.Render->add_StaticWallmark(&*m_wallmarks, end_point, m_size, _t, V_array);
            ++wm_count;
        }
    }
}

float Distance(
    const Fvector& rkPoint, const Fvector rkTri[3], float& pfSParam, float& pfTParam, Fvector& closest, Fvector& dir)
{
    Fvector kDiff;
    kDiff.sub(rkTri[0], rkPoint); //

    Fvector Edge0;
    Edge0.sub(rkTri[1], rkTri[0]); //
    Fvector Edge1;
    Edge1.sub(rkTri[2], rkTri[0]); //

    float fA00 = Edge0.square_magnitude();

    float fA01 = Edge0.dotproduct(Edge1);

    float fA11 = Edge1.square_magnitude();

    float fB0 = kDiff.dotproduct(Edge0);

    float fB1 = kDiff.dotproduct(Edge1);

    float fC = kDiff.square_magnitude();

    float fDet = _abs(fA00 * fA11 - fA01 * fA01);

    float fS = fA01 * fB1 - fA11 * fB0;
    float fT = fA01 * fB0 - fA00 * fB1;
    float fSqrDist;

    if (fS + fT <= fDet)
    {
        if (fS < 0.0f)
        {
            if (fT < 0.0f) // region 4
            {
                if (fB0 < 0.0f)
                {
                    fT = 0.0f;
                    if (-fB0 >= fA00)
                    {
                        fS = 1.0f;
                        fSqrDist = fA00 + 2.0f * fB0 + fC;
                    }
                    else
                    {
                        fS = -fB0 / fA00;
                        fSqrDist = fB0 * fS + fC;
                    }
                }
                else
                {
                    fS = 0.0f;
                    if (fB1 >= 0.0f)
                    {
                        fT = 0.0f;
                        fSqrDist = fC;
                    }
                    else if (-fB1 >= fA11)
                    {
                        fT = 1.0f;
                        fSqrDist = fA11 + 2.0f * fB1 + fC;
                    }
                    else
                    {
                        fT = -fB1 / fA11;
                        fSqrDist = fB1 * fT + fC;
                    }
                }
            }
            else // region 3
            {
                fS = 0.0f;
                if (fB1 >= 0.0f)
                {
                    fT = 0.0f;
                    fSqrDist = fC;
                }
                else if (-fB1 >= fA11)
                {
                    fT = 1.0f;
                    fSqrDist = fA11 + 2.0f * fB1 + fC;
                }
                else
                {
                    fT = -fB1 / fA11;
                    fSqrDist = fB1 * fT + fC;
                }
            }
        }
        else if (fT < 0.0f) // region 5
        {
            fT = 0.0f;
            if (fB0 >= 0.0f)
            {
                fS = 0.0f;
                fSqrDist = fC;
            }
            else if (-fB0 >= fA00)
            {
                fS = 1.0f;
                fSqrDist = fA00 + 2.0f * fB0 + fC;
            }
            else
            {
                fS = -fB0 / fA00;
                fSqrDist = fB0 * fS + fC;
            }
        }
        else // region 0
        {
            // minimum at interior point
            float fInvDet = 1.0f / fDet;
            fS *= fInvDet;
            fT *= fInvDet;
            fSqrDist = fS * (fA00 * fS + fA01 * fT + 2.0f * fB0) + fT * (fA01 * fS + fA11 * fT + 2.0f * fB1) + fC;
        }
    }
    else
    {
        float fTmp0, fTmp1, fNumer, fDenom;

        if (fS < 0.0f) // region 2
        {
            fTmp0 = fA01 + fB0;
            fTmp1 = fA11 + fB1;
            if (fTmp1 > fTmp0)
            {
                fNumer = fTmp1 - fTmp0;
                fDenom = fA00 - 2.0f * fA01 + fA11;
                if (fNumer >= fDenom)
                {
                    fS = 1.0f;
                    fT = 0.0f;
                    fSqrDist = fA00 + 2.0f * fB0 + fC;
                }
                else
                {
                    fS = fNumer / fDenom;
                    fT = 1.0f - fS;
                    fSqrDist =
                        fS * (fA00 * fS + fA01 * fT + 2.0f * fB0) + fT * (fA01 * fS + fA11 * fT + 2.0f * fB1) + fC;
                }
            }
            else
            {
                fS = 0.0f;
                if (fTmp1 <= 0.0f)
                {
                    fT = 1.0f;
                    fSqrDist = fA11 + 2.0f * fB1 + fC;
                }
                else if (fB1 >= 0.0f)
                {
                    fT = 0.0f;
                    fSqrDist = fC;
                }
                else
                {
                    fT = -fB1 / fA11;
                    fSqrDist = fB1 * fT + fC;
                }
            }
        }
        else if (fT < 0.0f) // region 6
        {
            fTmp0 = fA01 + fB1;
            fTmp1 = fA00 + fB0;
            if (fTmp1 > fTmp0)
            {
                fNumer = fTmp1 - fTmp0;
                fDenom = fA00 - 2.0f * fA01 + fA11;
                if (fNumer >= fDenom)
                {
                    fT = 1.0f;
                    fS = 0.0f;
                    fSqrDist = fA11 + 2.0f * fB1 + fC;
                }
                else
                {
                    fT = fNumer / fDenom;
                    fS = 1.0f - fT;
                    fSqrDist =
                        fS * (fA00 * fS + fA01 * fT + 2.0f * fB0) + fT * (fA01 * fS + fA11 * fT + 2.0f * fB1) + fC;
                }
            }
            else
            {
                fT = 0.0f;
                if (fTmp1 <= 0.0f)
                {
                    fS = 1.0f;
                    fSqrDist = fA00 + 2.0f * fB0 + fC;
                }
                else if (fB0 >= 0.0f)
                {
                    fS = 0.0f;
                    fSqrDist = fC;
                }
                else
                {
                    fS = -fB0 / fA00;
                    fSqrDist = fB0 * fS + fC;
                }
            }
        }
        else // region 1
        {
            fNumer = fA11 + fB1 - fA01 - fB0;
            if (fNumer <= 0.0f)
            {
                fS = 0.0f;
                fT = 1.0f;
                fSqrDist = fA11 + 2.0f * fB1 + fC;
            }
            else
            {
                fDenom = fA00 - 2.0f * fA01 + fA11;
                if (fNumer >= fDenom)
                {
                    fS = 1.0f;
                    fT = 0.0f;
                    fSqrDist = fA00 + 2.0f * fB0 + fC;
                }
                else
                {
                    fS = fNumer / fDenom;
                    fT = 1.0f - fS;
                    fSqrDist =
                        fS * (fA00 * fS + fA01 * fT + 2.0f * fB0) + fT * (fA01 * fS + fA11 * fT + 2.0f * fB1) + fC;
                }
            }
        }
    }

    pfSParam = fS;
    pfTParam = fT;

    closest.mad(rkTri[0], Edge0, fS).mad(Edge1, fT);

    dir.sub(closest, rkPoint);
    dir.normalize_safe();
    return _sqrt(_abs(fSqrDist));
}
