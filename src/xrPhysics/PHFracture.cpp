#include "StdAfx.h"

#include "PHFracture.h"

#include "PHElement.h"
#include "PHShell.h"
#include "PHWorld.h"
#include "Solver/SolverWorld.h"
#include "console_vars.h"

#include "Include/xrRender/Kinematics.h"
#include "xrCore/Animation/Bone.hpp"

extern CPHWorld* ph_world;

static const float torque_factor = 10000000.f;

void CPHFracturesHolder::ApplyImpactsToElement(CPHElement* E)
{
    auto i = m_impacts.begin(), e = m_impacts.end();
    BOOL ac_state = E->isActive();
    E->m_flags.set(CPHElement::flActive, TRUE);
    for (; e != i; ++i)
    {
        E->applyImpact(*i);
    }
    E->m_flags.set(CPHElement::flActive, ac_state);
}
element_fracture CPHFracturesHolder::SplitFromEnd(CPHElement* element, u16 fracture)
{
    FRACTURE_I fract_i = m_fractures.begin() + fracture;
    u16 geom_num = fract_i->m_start_geom_num;
    u16 end_geom_num = fract_i->m_end_geom_num;
    SubFractureMass(fracture);
    const float density = element->getDensity();

    CPHElement* new_element = cast_PHElement(P_create_Element());
    new_element->m_SelfID = fract_i->m_bone_id;
    new_element->mXFORM.set(element->mXFORM);
    element->PassEndGeoms(geom_num, end_geom_num, new_element);
    /////////////////////////////////////////////
    IKinematics* pKinematics = element->m_shell->PKinematics();
    const CBoneInstance& new_bi = pKinematics->LL_GetBoneInstance(new_element->m_SelfID);
    const CBoneInstance& old_bi = pKinematics->LL_GetBoneInstance(element->m_SelfID);

    Fmatrix shift_pivot;
    shift_pivot.set(new_bi.mTransform);
    shift_pivot.invert();
    shift_pivot.mulB_43(old_bi.mTransform);
    /////////////////////////////////////////////
    new_element->SetShell(element->PHShell());
    const Fmatrix place = Fmatrix().mul_43(element->stands_at(), Fmatrix().invert(shift_pivot));
    new_element->InitFromParts(shift_pivot, density, place);

    ApplyImpactsToElement(new_element);

    element_fracture ret = std::make_pair(new_element, (CShellSplitInfo)(*fract_i));

    if (m_fractures.size() - fracture > 0)
    {
        if (!new_element->m_fractures_holder) // create fractures holder if it was not created before
        {
            new_element->m_fractures_holder = xr_new<CPHFracturesHolder>();
        }
        PassEndFractures(fracture, new_element);
    }

    return ret;
}

void CPHFracturesHolder::PassEndFractures(u16 from, CPHElement* dest)
{
    FRACTURE_I i = m_fractures.begin(), i_from = m_fractures.begin() + from, e = m_fractures.end();
    u16 end_geom = i_from->m_end_geom_num;
    u16 begin_geom_num = i_from->m_start_geom_num;
    u16 leaved_geoms = begin_geom_num;
    u16 passed_geoms = end_geom - begin_geom_num;
    if (i_from == e)
        return;

    for (; i != i_from; ++i) // correct end geoms for fractures leaved in source
    {
        u16& cur_end_geom = i->m_end_geom_num;
        if (cur_end_geom > begin_geom_num)
            cur_end_geom = cur_end_geom - passed_geoms;
    }

    ++i; // omit used fracture;
    // these to be passed
    for (; i != e; ++i) // itterate antil a fracture where geom num > end geom num
    {
        u16& cur_end_geom = i->m_end_geom_num;
        u16& cur_geom = i->m_start_geom_num;
        if (cur_geom >= end_geom)
            break;
        cur_end_geom = cur_end_geom - leaved_geoms;
        cur_geom = cur_geom - leaved_geoms;
    }
    FRACTURE_I i_to = i;
    for (; i != e; ++i) // correct data in the rest leaved fractures
    {
        u16& cur_end_geom = i->m_end_geom_num;
        u16& cur_geom = i->m_start_geom_num;
        cur_end_geom = cur_end_geom - passed_geoms;
        cur_geom = cur_geom - passed_geoms;
    }

    if (i_from + 1 != i_to) // insure it!!
    {
        CPHFracturesHolder*& dest_fract_holder = dest->m_fractures_holder;
        if (!dest_fract_holder)
            dest_fract_holder = xr_new<CPHFracturesHolder>();
        // pass fractures not including end fracture
        dest_fract_holder->m_fractures.insert(dest_fract_holder->m_fractures.end(), i_from + 1, i_to);

    }
    m_fractures.erase(i_from, i_to); // erase along whith used fracture
}
void CPHFracturesHolder::SplitProcess(CPHElement* element, ELEMENT_PAIR_VECTOR& new_elements)
{
    // FRACTURE_RI i=m_fractures.rbegin(),e=m_fractures.rend();//reversed
    u16 i = u16(m_fractures.size() - 1);

    for (; i != u16(-1); i--)
    {
        if (m_fractures[i].Breaked())
        {
            new_elements.push_back(SplitFromEnd(element, i));
        }
    }
}

void CPHFracturesHolder::find_holds(CPHElement& element)
{
    m_holds.clear();
    const Solver::BodyId body = element.body();
    for (const Solver::Touch& touch : ph_world->Bodies().touches())
    {
        const bool first = touch.first.body == body;
        if (!touch.held || (!first && touch.second.body != body))
            continue;
        const CPHElementShape* const shape = element.ShapeByBoneID(first ? touch.first.bone : touch.second.bone);
        m_holds.push_back({touch.point, shape ? shape->number() : u16(-1)});
    }
    // The joint of a capture is not among them: which of the parts it holds is not known.
    for (CPHJoint* joint : element.PHShell()->Joints())
    {
        const bool first = joint->PFirstElement() == &element;
        if (!first && joint->PSecondElement() != &element)
            continue;
        SPHHold hold{{}, first && joint->RootShape() ? joint->RootShape()->number() : u16(-1)};
        joint->PSecondElement()->InterpolateGlobalPosition(&hold.point);
        m_holds.push_back(hold);
    }
}

bool CPHFracturesHolder::PhDataUpdate(CPHElement* element)
{
    find_holds(*element);
    for (CPHFracture& fracture : m_fractures)
        m_has_breaks = fracture.Update(*element, m_holds, m_impacts) || m_has_breaks;
    if (!m_has_breaks)
        m_impacts.clear();
    return m_has_breaks;
}

void CPHFracturesHolder::AddImpact(const Fvector& force, const Fvector& point, u16 id)
{
    m_impacts.push_back(SPHImpact(force, point, id));
}
u16 CPHFracturesHolder::AddFracture(const CPHFracture& fracture)
{
    m_fractures.push_back(fracture);
    return u16(m_fractures.size() - 1);
}
CPHFracture& CPHFracturesHolder::Fracture(u16 num)
{
    R_ASSERT2(num < m_fractures.size(), "out of range!");
    return m_fractures[num];
}
void CPHFracturesHolder::DistributeAdditionalMass(const Solver::Mass& m)
{
    FRACTURE_I f_i = m_fractures.begin(), f_e = m_fractures.end();
    for (; f_i != f_e; ++f_i)
    {
        R_ASSERT2(u16(-1) != f_i->m_start_geom_num, "fracture does not initialized!");

        if (f_i->m_end_geom_num == u16(-1))
            f_i->MassAddToSecond(m);
        else
            f_i->MassAddToFirst(m);

    }
}
void CPHFracturesHolder::SubFractureMass(u16 fracture_num)
{
    FRACTURE_I f_i = m_fractures.begin(), f_e = m_fractures.end();
    FRACTURE_I fracture = f_i + fracture_num;
    u16 start_geom = fracture->m_start_geom_num;
    u16 end_geom = fracture->m_end_geom_num;
    const Solver::Mass& second_mass = fracture->m_secondM;
    const Solver::Mass& first_mass = fracture->m_firstM;
    for (; f_i != f_e; ++f_i)
    {
        if (f_i == fracture)
            continue;
        R_ASSERT2(start_geom != f_i->m_start_geom_num, "Double fracture!!!");

        if (start_geom > f_i->m_start_geom_num)
        {
            if (end_geom <= f_i->m_end_geom_num)
                f_i->MassSubFromSecond(second_mass); // tag fracture is in current
            else
            {
                R_ASSERT2(start_geom >= f_i->m_end_geom_num, "Odd fracture!!!");
                f_i->MassSubFromFirst(second_mass); // tag fracture is ouside current
            }
        }
        else
        {
            if (end_geom >= f_i->m_end_geom_num)
                f_i->MassSubFromFirst(first_mass); // current fracture is in tag
            else
            {
                R_ASSERT2(end_geom <= f_i->m_start_geom_num, "Odd fracture!!!");
                f_i->MassSubFromFirst(second_mass); // tag fracture is ouside current
            }
        }
    }
}

CPHFracture::CPHFracture()
{
    m_start_geom_num = u16(-1);
    m_end_geom_num = u16(-1);
}

bool CPHFracture::Update(const CPHElement& element, const xr_vector<SPHHold>& holds, const PH_IMPACT_STORAGE& impacts)
{
    struct Part
    {
        Fvector center;
        Fvector force{}, torque{}; // about its own center

        void bear(const Fvector& at, const Fvector& by)
        {
            force.add(by);
            torque.add(Fvector().crossproduct(Fvector().sub(at, center), by));
        }
    };
    // Everything is along the axes of the body and from the frame its parts are in.
    Part first{m_firstM.center}, second{m_secondM.center};
    const Solver::Mass& whole = element.Mass();
    const Fmatrix to_body = Fmatrix().invert(element.stands_at());

    // Every point the body is held at bears all of its load: the strengths of the game's models are set by this rule.
    Fvector load;
    to_body.transform_dir(load, ph_world->Bodies().load(element.body()).force);
    for (const SPHHold& hold : holds)
    {
        Fvector at;
        to_body.transform_tiny(at, hold.point);
        (in_second(hold.shape) ? second : first).bear(at, load);
    }
    for (const SPHImpact& impact : impacts)
    {
        Fvector force;
        to_body.transform_dir(force, impact.force);
        force.mul(ph_console::phRigidBreakWeaponFactor);
        (in_second(impact.geom) ? second : first).bear(Fvector().add(impact.point, whole.center), force);
    }
    Fvector weight;
    to_body.transform_dir(weight, {0.f, -ph_world->Gravity(), 0.f});
    first.force.mad(weight, m_firstM.amount);
    second.force.mad(weight, m_secondM.amount);

    // The parts turn as one, so the velocity they turn with is left out: what one of them needs to follow the other is
    // what the fracture bears. Their inertia is about the center the body turns about.
    const Fvector break_torque =
        Fvector().sub(m_secondM.about(whole.center).torque_for(whole.turned_by(first.torque)),
            m_firstM.about(whole.center).torque_for(whole.turned_by(second.torque)));
    if (break_torque.magnitude() * ph_console::phBreakCommonFactor > m_break_torque * torque_factor)
    {
        m_breaked = true;
        return m_breaked;
    }

    // 1 / (m1 + m2) * (F1 * m2 - F2 * m1)
    const Fvector break_force = Fvector()
                                    .mul(first.force, m_secondM.amount)
                                    .mad(second.force, -m_firstM.amount)
                                    .mul(1.f / whole.amount);
    if (m_break_force < break_force.magnitude() * ph_console::phBreakCommonFactor)
        m_breaked = true;
    return m_breaked;
}
