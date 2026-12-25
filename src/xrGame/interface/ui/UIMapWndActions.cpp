#include "StdAfx.h"
#include "interface/ui/UIMapWndActions.h"
#include "interface/ui/UIMapWndActionsSpace.h"
#include "interface/ui/UIMap.h"
#include "interface/ui/UIMapWnd.h"
#include "creature/action_base.h"
#include "creature/property_evaluator.h"
#include "base/property_storage.h"
#include "xrAICore/Components/problem_solver.h"
#include "xrUICore/Windows/UIWindow.h"

using WORLD_OPERATOR = CActionBase<CUIMapWnd>;
static const float map_resize_speed = 350.f; // y.e./sec
static const float map_zoom_time = 0.5f; // sec
static const float min_move_time = 0.25f; // sec
// actions
class CSomeMapAction : public WORLD_OPERATOR
{
private:
    using inherited = WORLD_OPERATOR;

public:
    CSomeMapAction(LPCSTR action_name) : inherited((CUIMapWnd*)nullptr, action_name) {}
    void initialize() override { inherited::initialize(); };
    void execute() override { inherited::execute(); };
    void finalize() override { inherited::finalize(); };
};

class CMapActionZoomControl : public CSomeMapAction
{
private:
    using inherited = CSomeMapAction;

protected:
    float m_endMovingTime;
    float m_targetZoom;
    Frect m_desiredMapRect;
    void init_internal();
    void update_target_state();

public:
    CMapActionZoomControl(LPCSTR action_name) : inherited(action_name) {}
    void execute() override;
    void initialize() override;
    void finalize() override;
};

class CMapActionResize : public CMapActionZoomControl
{
private:
    using inherited = CMapActionZoomControl;

public:
    CMapActionResize(LPCSTR action_name) : inherited(action_name) {}
    void initialize() override;
    void finalize() override;
};

class CMapActionMinimize : public CMapActionZoomControl
{
private:
    using inherited = CMapActionZoomControl;

public:
    CMapActionMinimize(LPCSTR action_name) : inherited(action_name) {}
    void initialize() override;
    void finalize() override;
};

class CMapActionIdle : public CSomeMapAction
{
private:
    using inherited = CSomeMapAction;

public:
    CMapActionIdle(LPCSTR action_name) : inherited(action_name) {}
    void initialize() override;
    void execute() override;
    void finalize() override;
};

// evaluators
class CSomeMapEvaluator : public CPropertyEvaluator<CUIMapWnd>
{
private:
    using inherited = CPropertyEvaluator<CUIMapWnd>;

public:
    CSomeMapEvaluator(LPCSTR evaluator_name) : inherited((CUIMapWnd*)nullptr, evaluator_name) {}
    ~CSomeMapEvaluator() override{};
};

class CEvaluatorTargetMapShown : public CSomeMapEvaluator
{
private:
    using inherited = CSomeMapEvaluator;

public:
    CEvaluatorTargetMapShown(LPCSTR evaluator_name = nullptr) : inherited(evaluator_name){};
    bool evaluate() override;
};

class CEvaluatorMapMinimized : public CSomeMapEvaluator
{
private:
    using inherited = CSomeMapEvaluator;

public:
    CEvaluatorMapMinimized(LPCSTR evaluator_name = nullptr) : inherited(evaluator_name){};
    bool evaluate() override;
};

class CEvaluatorMapResized : public CSomeMapEvaluator
{
private:
    using inherited = CSomeMapEvaluator;

public:
    CEvaluatorMapResized(LPCSTR evaluator_name = nullptr) : inherited(evaluator_name){};
    bool evaluate() override;
};

class CEvaluatorMapConst : public CSomeMapEvaluator
{
private:
    using inherited = CSomeMapEvaluator;
    bool ret_value;

public:
    CEvaluatorMapConst(bool val = false, LPCSTR evaluator_name = nullptr) : inherited(evaluator_name) { ret_value = val; };
    bool evaluate() override { return ret_value; };
};

using namespace UIMapWndActionsSpace;

CMapActionPlanner::CMapActionPlanner() {}
CMapActionPlanner::~CMapActionPlanner() {}
LPCSTR CMapActionPlanner::object_name() const { return (""); }
void CMapActionPlanner::setup(CUIMapWnd* object)
{
    set_use_log(false);
    inherited::setup(object);
    clear();
    m_storage.set_property(1, false);
    m_storage.set_property(2, false);
    m_storage.set_property(3, false);

    add_evaluator(ePropTargetMapShown, xr_new<CEvaluatorTargetMapShown>("ePropTargetMapShown"));
    add_evaluator(ePropMapMinimized, xr_new<CEvaluatorMapMinimized>("ePropMapMinimized"));
    add_evaluator(ePropMapResized, xr_new<CEvaluatorMapResized>("ePropMapResized"));
    add_evaluator(ePropMapIdle, xr_new<CEvaluatorMapConst>(false, "ePropMapIdle"));

    // final world state
    world_operator* action = xr_new<CMapActionIdle>("eOperatorMapIdle");
    add_condition(action, ePropMapResized, true);
    add_condition(action, ePropTargetMapShown, true);
    add_condition(action, ePropMapIdle, false);
    add_effect(action, ePropMapIdle, true);
    add_operator(eOperatorMapIdle, action);

    action = xr_new<CMapActionResize>("eOperatorMapResize");
    add_condition(action, ePropTargetMapShown, true);
    add_condition(action, ePropMapResized, false);
    add_effect(action, ePropMapResized, true);
    add_operator(eOperatorMapResize, action);

    action = xr_new<CMapActionMinimize>("eOperatorMapMinimize");
    add_condition(action, ePropTargetMapShown, false);
    add_effect(action, ePropTargetMapShown, true);
    add_operator(eOperatorMapMinimize, action);

    CWorldState target_state;
    target_state.add_condition(CWorldProperty(ePropMapIdle, true));
    set_target_state(target_state);
}

void CMapActionZoomControl::initialize()
{
    inherited::initialize();
    init_internal();
}

void CMapActionZoomControl::init_internal()
{
    float dist = m_object->GlobalMap()->CalcOpenRect(m_object->m_tgtCenter, m_desiredMapRect, m_targetZoom);
    bool bMove = !fis_zero(dist, EPS_L);
    bool bZoom = !fsimilar(m_targetZoom, m_object->GlobalMap()->GetCurrentZoom().x, EPS_L);
    m_endMovingTime = Device.fTimeGlobal;
    if (bZoom && bMove)
        m_endMovingTime += std::max(map_zoom_time, dist / map_resize_speed) * Device.time_factor();
    else if (bZoom)
        m_endMovingTime += map_zoom_time * Device.time_factor();
    else if (bMove)
        m_endMovingTime += std::max(dist / map_resize_speed, min_move_time) * Device.time_factor();
}

void CMapActionZoomControl::update_target_state()
{
    float cur_map_zoom = m_object->GetZoom();
    if (!fsimilar(cur_map_zoom, m_targetZoom))
    { // re-init
        m_targetZoom = cur_map_zoom;
        init_internal();
    }
}

void CMapActionZoomControl::finalize()
{
    inherited::finalize();
    m_object->UpdateScroll();
}

void CMapActionZoomControl::execute()
{
    update_target_state();
    inherited::execute();
    CUIGlobalMap* gm = m_object->GlobalMap();
    float gt = Device.fTimeGlobal;
    float time_to = m_endMovingTime - gt;
    float dt = _min(Device.fTimeDelta, time_to);

    if (m_endMovingTime > Device.fTimeGlobal)
    {
        Frect current_rect = gm->GetWndRect();
        current_rect.lt.x += ((m_desiredMapRect.lt.x - current_rect.lt.x) / time_to) * dt;
        current_rect.lt.y += ((m_desiredMapRect.lt.y - current_rect.lt.y) / time_to) * dt;
        current_rect.rb.x += ((m_desiredMapRect.rb.x - current_rect.rb.x) / time_to) * dt;
        current_rect.rb.y += ((m_desiredMapRect.rb.y - current_rect.rb.y) / time_to) * dt;
        gm->SetWndRect(current_rect);
    }
    else
    {
        gm->SetWndRect(m_desiredMapRect);
        m_storage->set_property(3, true);
    }

    gm->Update();
    m_object->UpdateScroll();
}

void CMapActionResize::initialize()
{
    m_targetZoom = m_object->GetZoom();
    inherited::initialize();
}

void CMapActionResize::finalize() { inherited::finalize(); }
void CMapActionMinimize::initialize()
{
    m_targetZoom = m_object->GlobalMap()->GetMinZoom();
    inherited::initialize();
    m_endMovingTime = Device.fTimeGlobal + map_zoom_time;
}

void CMapActionMinimize::finalize() { inherited::finalize(); }
void CMapActionIdle::initialize()
{
    inherited::initialize();
    m_object->UpdateScroll();
}

void CMapActionIdle::finalize() { inherited::finalize(); }
void CMapActionIdle::execute()
{
    inherited::execute();
    m_storage->set_property(1, true);
    m_storage->set_property(2, false);
    m_storage->set_property(3, false);
}

bool CEvaluatorTargetMapShown::evaluate()
{
    if (m_storage->property(1))
        return true;
    if (m_storage->property(2))
        return true;
    Fvector2 pt = m_object->m_tgtCenter;
    pt.mul(m_object->GlobalMap()->GetCurrentZoom());
    Fvector2 _p;
    m_object->GlobalMap()->GetAbsolutePos(_p);
    pt.add(_p);
    Frect rect = m_object->ActiveMapRect();
    rect.grow(rect.width(), rect.height());
    if (rect.in(pt))
    {
        m_storage->set_property(2, true);
        return true;
    }
    return false;
}

bool CEvaluatorMapMinimized::evaluate()
{
    if (m_storage->property(1))
        return true;
    bool res = !!fsimilar(m_object->GlobalMap()->GetCurrentZoom().x, m_object->GlobalMap()->GetMinZoom(), EPS_L);
    return res;
}

bool CEvaluatorMapResized::evaluate()
{
    if (m_storage->property(1))
        return true;
    return m_storage->property(3);
}
