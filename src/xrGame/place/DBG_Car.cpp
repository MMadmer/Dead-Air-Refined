#include "StdAfx.h"
#ifdef DEBUG
#include "base/PHDebug.h"
#include "base/alife_space.h"
#include "base/Hit.h"
#include "object/PHDestroyable.h"
#include "place/Car.h"
#include "object/Level.h"
#include "xrUICore/ui_base.h"
#include "xrEngine/GameFont.h"
#include "object/vehicles/WheelMover.h"

void CCar::InitDebug()
{
    m_dbg_power_rpm.Clear();
    m_dbg_torque_rpm.Clear();
    m_dbg_dynamic_plot = nullptr;
    b_plots = false;
}
void CCar::DbgSheduleUpdate()
{
    if (ph_dbg_draw_mask.test(phDbgDrawCarPlots) && m_pPhysicsShell && chassis().train() && occupant(SeatRole::Driver) &&
        occupant(SeatRole::Driver) == Level().CurrentViewEntity())
    {
        DbgCreatePlots();
    }
    else
    {
        DBgClearPlots();
    }
}

static float torq_pow_max_ratio = 1.f;
static float rpm_pow_max_ratio = 1.f;

void CCar::DbgCreatePlots()
{
    if (b_plots)
        return;
    const DriveTrainDef& train = chassis().train()->def();
    int y_pos = 0, y_w = 100;
    m_dbg_power_rpm.Init(MakeDelegate<&CCar::DbgPower>(this), train.idles, train.tops, 0, y_pos, 500, y_w,
        1000, color_xrgb(0, 0, 255));
    m_dbg_power_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(255, 0, 0));
    m_dbg_power_rpm.AddMarker(CStatGraph::stHor, 0, color_xrgb(0, 0, 255));
    m_dbg_power_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(0, 0, 0));

    m_dbg_power_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(127, 0, 0));
    m_dbg_power_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(0, 0, 127));

    y_pos += y_w + 10;

    m_dbg_torque_rpm.Init(
        MakeDelegate<&CCar::DbgTorque>(this), train.idles, train.tops, 0, y_pos, 500, y_w, 1000);
    m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(255, 0, 0));
    m_dbg_torque_rpm.AddMarker(CStatGraph::stHor, 0, color_xrgb(0, 255, 0));
    m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(0, 0, 0));

    m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(127, 0, 0));
    m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, 0, color_xrgb(0, 0, 127));

    y_pos += y_w + 10;

    if (train.shifts_itself && ph_dbg_draw_mask.test(phDbgDrawCarAllTrnsm))
    {
        for (const GearDef& gear : std::span(train.gears).subspan(1))
        {
            float r = 4 * m_dbg_torque_rpm.ResolutionX();
            m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, gear.down + r, color_xrgb(255, 255, 0));
            m_dbg_torque_rpm.AddMarker(CStatGraph::stVert, gear.up + r, color_xrgb(0, 255, 255));
            r = 4 * m_dbg_power_rpm.ResolutionX();
            m_dbg_power_rpm.AddMarker(CStatGraph::stVert, gear.down + r, color_xrgb(255, 255, 0));
            m_dbg_power_rpm.AddMarker(CStatGraph::stVert, gear.up + r, color_xrgb(0, 255, 255));
        }
    }
    //--------------------------------------
    m_dbg_dynamic_plot = xr_new<CStatGraph>();
    m_dbg_dynamic_plot->SetRect(0, y_pos, 500, y_w, color_xrgb(255, 255, 255), color_xrgb(255, 255, 255));
    m_dbg_dynamic_plot->SetMinMax(DbgPower(train.idles), train.power, 1000);
    m_dbg_dynamic_plot->AppendSubGraph(CStatGraph::stCurve);
    torq_pow_max_ratio = DbgTorque(train.torque_at) / train.power;

    m_dbg_dynamic_plot->AppendSubGraph(CStatGraph::stCurve);
    rpm_pow_max_ratio = train.tops / train.power;
    //--------------------------------------
    m_dbg_dynamic_plot->AddMarker(CStatGraph::stHor, 0, color_xrgb(255, 0, 0));
    for (const GearDef& gear : std::span(train.gears).subspan(1))
    {
        m_dbg_dynamic_plot->AddMarker(CStatGraph::stHor, gear.down / rpm_pow_max_ratio, color_xrgb(127, 0, 0));
        m_dbg_dynamic_plot->AddMarker(CStatGraph::stHor, gear.up / rpm_pow_max_ratio, color_xrgb(0, 0, 127));
    }
    b_plots = true;
}
void CCar::DBgClearPlots()
{
    if (!b_plots)
        return;
    ////////////////////////////////
    m_dbg_power_rpm.Clear();
    m_dbg_torque_rpm.Clear();
    xr_delete(m_dbg_dynamic_plot);
    ////////////////////////////////
    b_plots = false;
}

void CCar::DbgUbdateCl()
{
    const DriveTrain* const train = chassis().train();
    const WheelMover* const wheels = chassis().wheels();
    if (!train || !wheels || !occupant(SeatRole::Driver) || occupant(SeatRole::Driver) != Level().CurrentViewEntity())
        return;

    const GearDef& gear = train->def().gears[train->gear()];
    if (ph_dbg_draw_mask.test(phDbgDrawCarDynamics))
    {
        auto& font = *UI().Font().pFontStat;
        font.SetColor(color_rgba(0xff, 0xff, 0xff, 0xff));
        font.OutSet(120, 530);
        font.OutNext("speed, %f km/hour", wheels->speed() / 1000.f * 3600.f);
        font.OutNext("Transmission num:      [%d]", train->gear());
        font.OutNext("gear ratio:			  [%3.2f]", gear.ratio);
        font.OutNext("Power:      [%3.2f]", train->power() / (0.8f * 1000.f));
        font.OutNext("rpm:      [%3.2f]", train->turns() / (1.f / 60.f * 2.f * M_PI));
        font.OutNext("load:      [%3.2f]", train->load());
        font.OutNext("fuel:      [%3.2f]", train->fuel());
        if (train->runs())
        {
            font.SetColor(color_xrgb(0, 255, 0));
            font.OutNext("ENGINE ON");
            font.SetColor(color_rgba(0xff, 0xff, 0xff, 0xff));
        }
    }

    if (ph_dbg_draw_mask.test(phDbgDrawCarPlots) && b_plots)
    {
        const float torque = train->turns() > EPS_L ? train->power() / train->turns() : 0.f;
        m_dbg_dynamic_plot->AppendItem(train->power(), color_xrgb(0, 0, 255));
        m_dbg_dynamic_plot->AppendItem(torque / torq_pow_max_ratio, color_xrgb(0, 255, 0), 1);
        m_dbg_dynamic_plot->AppendItem(train->turns() / rpm_pow_max_ratio, color_xrgb(255, 0, 0), 2);
        m_dbg_dynamic_plot->UpdateMarkerPos(0, train->turns() / rpm_pow_max_ratio);

        const float from_wheels = _abs(wheels->turns() * gear.ratio);
        m_dbg_power_rpm.UpdateMarker(0, train->turns());
        m_dbg_power_rpm.UpdateMarker(1, train->power());
        m_dbg_power_rpm.UpdateMarker(2, from_wheels);
        m_dbg_power_rpm.UpdateMarker(3, gear.up);
        m_dbg_power_rpm.UpdateMarker(4, gear.down);

        m_dbg_torque_rpm.UpdateMarker(0, train->turns());
        m_dbg_torque_rpm.UpdateMarker(1, torque);
        m_dbg_torque_rpm.UpdateMarker(2, from_wheels);
        m_dbg_torque_rpm.UpdateMarker(3, gear.up);
        m_dbg_torque_rpm.UpdateMarker(4, gear.down);
    }
}

#endif
