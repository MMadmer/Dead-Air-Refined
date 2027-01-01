#pragma once

#include "PHDefs.h"
#include "PHImpact.h"
#include "Solver/SolverBody.h"

// How what holds a body together gives way (configs\engine\breaking.ltx); what it bears is its own.
struct Breaking
{
    float felt, hits, turn_strength;

    void Read(const Tuning::Section& in)
    {
        in(felt, "felt", 1.0e-6f);
        in(hits, "hits", 0.f);
        in(turn_strength, "turn_strength", 0.f);
    }
};
inline const Tuning::Table<Breaking> g_breaking{"engine_breaking"};

class CPHFracture;
class CPHElement;

IC void sub_diapasones(u16& from1, u16& to1, const u16& from0, const u16& to0);

class CShellSplitInfo
{
    friend class CPHFracturesHolder;
    friend class CPHShellSplitterHolder;
    friend class CPHElement;
    bool HaveElements() { return m_end_el_num != m_start_el_num; }
    bool HaveJoints() { return m_start_jt_num != m_end_jt_num; }

public:
    void sub_diapasone(const CShellSplitInfo& sub)
    {
        sub_diapasones(m_start_el_num, m_end_el_num, sub.m_start_el_num, sub.m_end_el_num);
        sub_diapasones(m_start_jt_num, m_end_jt_num, sub.m_start_jt_num, sub.m_end_jt_num);
    }

protected:
    u16 m_start_el_num;
    u16 m_end_el_num;
    u16 m_start_jt_num;
    u16 m_end_jt_num;
    u16 m_start_geom_num;
    u16 m_end_geom_num;
    u16 m_bone_id;
};

// Where a body was held in the last step.
struct SPHHold
{
    Fvector point; // in the world
    u16 shape; // of the element, by its number; -1 when it is none in particular
};

// Holds two parts of one element together: the shapes in its range and the rest.
class CPHFracture : public CShellSplitInfo
{
    friend class CPHFracturesHolder;
    friend class CPHElement;
    friend class CPHShell;
    bool m_breaked{};
    // In the frame of the element.
    Solver::Mass m_firstM;
    Solver::Mass m_secondM;
    float m_break_force;
    float m_break_torque;
    CPHFracture();

public:
    // Whether what the element bore in the last step tears the parts from each other.
    bool Update(const CPHElement& element, const xr_vector<SPHHold>& holds, const PH_IMPACT_STORAGE& impacts);
    bool Breaked() const { return m_breaked; }
    void MassAddToFirst(const Solver::Mass& m) { m_firstM.add(m); }
    void MassAddToSecond(const Solver::Mass& m) { m_secondM.add(m); }
    void MassSubFromFirst(const Solver::Mass& m) { m_firstM.take(m); }
    void MassSubFromSecond(const Solver::Mass& m) { m_secondM.take(m); }
    void MassSetFirst(const Solver::Mass& m) { m_firstM = m; }

private:
    bool in_second(u16 shape) const { return shape >= m_start_geom_num && shape < m_end_geom_num; }
};

using FRACTURE_STORAGE = xr_vector<CPHFracture>;
using FRACTURE_I = FRACTURE_STORAGE::iterator;
using FRACTURE_RI = FRACTURE_STORAGE::reverse_iterator;
using element_fracture = std::pair<CPHElement*, CShellSplitInfo>;
using ELEMENT_PAIR_VECTOR = xr_vector<element_fracture>;

class CPHFracturesHolder // stored in CPHElement
{
    friend class CPHElement;
    friend class CPHShellSplitterHolder;
    bool m_has_breaks{};

    FRACTURE_STORAGE m_fractures;
    PH_IMPACT_STORAGE m_impacts; // since the last step
    xr_vector<SPHHold> m_holds; // of the last step

public:
    void DistributeAdditionalMass(const Solver::Mass& m);
    void SubFractureMass(u16 fracture_num);
    void AddImpact(const Fvector& force, const Fvector& point, u16 id);
    CPHFracture& LastFracture() { return m_fractures.back(); }

private:
    element_fracture SplitFromEnd(CPHElement* element, u16 fracture);
    void PassEndFractures(u16 from, CPHElement* dest);
    void find_holds(CPHElement& element);

public:
    void SplitProcess(CPHElement* element, ELEMENT_PAIR_VECTOR& new_elements);
    u16 AddFracture(const CPHFracture& fracture);
    CPHFracture& Fracture(u16 num);
    // Whether anything of the element is broken.
    bool PhDataUpdate(CPHElement* element);
    void ApplyImpactsToElement(CPHElement* element);
};

IC void sub_diapasones(u16& from1, u16& to1, const u16& from0, const u16& to0)
{
    if (from0 == to0 || from1 == to1 || to1 <= from0 || to1 == u16(-1))
        return;
    R_ASSERT(from0 >= from1 && to0 <= to1);
    u16 dip = to0 - from0;
    to1 = to1 - dip;
}
