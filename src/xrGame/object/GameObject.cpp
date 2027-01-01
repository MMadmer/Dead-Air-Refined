#include "pch_script.h"
#include "object/GameObject.h"

#include "Include/xrRender/RenderVisual.h"
#include "xrPhysics/PhysicsShell.h"
#include "base/ai_space.h"
#include "xrAICore/Navigation/level_graph.h"
#include "object/script_game_object.h"
#include "alife/xrServer_Objects_ALife.h"
#include "alife/xrServer_Objects_ALife_Items.h"
#include "base/object_factory.h"
#include "Include/xrRender/Kinematics.h"
#include "xrAICore/Navigation/ai_object_location.h"
#include "xrAICore/Navigation/ai_object_location_impl.h"
#include "xrAICore/Navigation/game_graph.h"
#include "xrEngine/IGame_Level.h"
#include "object/Level.h"
#include "xrScriptEngine/script_callback_ex.h"
#include "xrPhysics/MathUtils.h"
#include "xrAICore/Navigation/game_level_cross_table.h"
#include "object/ai_obstacle.h"
#include "object/attached_visuals.h"
#include "object/animation_movement_controller.h"
#include "xrEngine/xr_collide_form.h"
#include "xrEngine/game_object_space.h"
#include "object/triggers/LevelTriggers.h"
#include "object/triggers/TriggerWorld.h"
#include "base/game_event.h"
#include "base/Hit.h"
#include "xrEngine/IGame_Persistent.h"
#include "xrEngine/xr_object_list.h"
#include "xrEngine/ObjectTurns.h"
#include "alife/xrServer.h"
#include "base/xrMessages.h"
#include "alife/xrServer_Object_Base.h"
#include "alife/xrServer_Objects.h"
#include "alife/xrServer_Objects_Abstract.h"
#include "base/xrServer_Space.h"
#include "xrCore/Tuning.h"

namespace
{
struct AnyObject
{
    float moved, moved_seen, followed_least;

    void Read(const Tuning::Section& in)
    {
        in(moved, "moved");
        in(moved_seen, "moved_seen");
        in(followed_least, "followed_least", EPS_L);
    }
};
const Tuning::Table<AnyObject> g_any_object{"engine_objects"};
} // namespace

CGameObject::CGameObject() : GameObjectSides(g_pGamePersistent->SpatialSpace), scriptBinder(this)
{
    Parent = nullptr;
    NameObject = nullptr;
    NameSection = nullptr;
    NameVisual = nullptr;
    // ~IGameObject ctor
    // CUsableScriptObject init
    m_bNonscriptUsable = true;
    set_tip_text_default();
    //
    m_ai_obstacle = nullptr;

    init();
    //-----------------------------------------
    m_spawn_time = 0;
    m_ai_location = xr_new<CAI_ObjectLocation>();
    m_server_flags.one();

    m_anim_mov_ctrl = nullptr;
}

CGameObject::~CGameObject()
{
    VERIFY(!animation_movement());
    VERIFY(!m_ini_file);
    VERIFY(!m_lua_game_object);
    VERIFY(!m_spawned);
    xr_delete(m_ai_location);
    xr_delete(m_ai_obstacle);
    cNameVisual_set(nullptr);
    cName_set(nullptr);
    cNameSect_set(nullptr);
}

void CGameObject::MakeMeCrow()
{
    if (processing_enabled())
        g_pGameLevel->Objects.o_crow(ID());
}

void CGameObject::cName_set(shared_str N) { NameObject = N; }
void CGameObject::cNameSect_set(shared_str N) { NameSection = N; }
void CGameObject::cNameVisual_set(shared_str N)
{
    // check if equal
    if (N.c_str() && NameVisual.c_str())
        if (N == NameVisual)
            return;
    // The old model goes after everybody was told of the new one: a physics shell and its bodies let go of its bones there.
    IRenderVisual* old_v = std::exchange(renderable.visual, nullptr);
    if (N.c_str() && N[0])
    {
        NameVisual = N;
        renderable.visual = GEnv.Render->model_Create(N.c_str());
        IKinematics* old_k = old_v ? old_v->dcast_PKinematics() : nullptr;
        IKinematics* new_k = renderable.visual->dcast_PKinematics();
        if (old_k && new_k)
        {
            new_k->SetUpdateCallback(old_k->GetUpdateCallback());
            new_k->SetUpdateCallbackParam(old_k->GetUpdateCallbackParam());
        }
    }
    else
        NameVisual = nullptr;
    OnChangeVisual();
    GEnv.Render->model_Delete(old_v);
}

// flagging
void CGameObject::processing_activate()
{
    VERIFY3(255 != Props.bActiveCounter, "Invalid sequence of processing enable/disable calls: overflow", cName().c_str());
    Props.bActiveCounter++;
    if (!(Props.bActiveCounter - 1))
        g_pGameLevel->Objects.o_activate(this);
}

void CGameObject::processing_deactivate()
{
    VERIFY3(Props.bActiveCounter, "Invalid sequence of processing enable/disable calls: underflow", cName().c_str());
    Props.bActiveCounter--;
    if (!Props.bActiveCounter)
        g_pGameLevel->Objects.o_sleep(this);
}

void CGameObject::setEnabled(bool _enabled)
{
    if (_enabled)
    {
        Props.bEnabled = 1;
        if (CForm && !(spatial.type & STYPE_COLLIDEABLE))
        {
            spatial.type |= STYPE_COLLIDEABLE;
            if (spatial_registered())
                LevelTriggers::moved(*this, spatial.sphere);
        }
    }
    else
    {
        Props.bEnabled = 0;
        spatial.type &= ~STYPE_COLLIDEABLE;
    }
}

void CGameObject::setVisible(bool _visible)
{
    if (_visible)
    {
        // Parent should control object visibility itself (??????)
        Props.bVisible = 1;
        if (renderable.visual)
            spatial.type |= STYPE_RENDERABLE;
    }
    else
    {
        Props.bVisible = 0;
        spatial.type &= ~STYPE_RENDERABLE;
    }
}

void CGameObject::Center(Fvector& C) const
{
    VERIFY2(renderable.visual, cName().c_str());
    renderable.xform.transform_tiny(C, renderable.visual->getVisData().sphere.P);
}

float CGameObject::Radius() const
{
    VERIFY2(renderable.visual, cName().c_str());
    return renderable.visual->getVisData().sphere.R;
}

const Fbox& CGameObject::BoundingBox() const
{
    VERIFY2(renderable.visual, cName().c_str());
    return renderable.visual->getVisData().box;
}

void CGameObject::Load(LPCSTR section)
{
    // Name
    R_ASSERT(section);
    cName_set(section);
    cNameSect_set(section);
    m_ghost = READ_IF_EXISTS(pSettings, r_bool, section, "ghost", false);
    // Visual and light-track
    if (pSettings->line_exist(section, "visual"))
    {
        string_path tmp;
        xr_strcpy(tmp, pSettings->r_string(section, "visual"));
        if (strext(tmp))
            *strext(tmp) = 0;
        xr_strlwr(tmp);
        cNameVisual_set(tmp);
    }
    setVisible(false);
    // ~
    ISpatial* self = smart_cast<ISpatial*>(this);
    if (self)
    {
        // self->spatial.type	|=	STYPE_VISIBLEFORAI;
        self->GetSpatialData().type &= ~STYPE_REACTTOSOUND;
    }
    LoadParts(section);
}

void CGameObject::AddPart(const ObjectPartKind& kind)
{
    VERIFY(!m_spawned);
    if (!m_parts)
        m_parts = xr_make_unique<ObjectParts>();
    m_parts->add(kind, *this);
}

void CGameObject::LoadParts(const pcstr section)
{
    if (pSettings->line_exist(section, "object_parts"))
    {
        const pcstr names = pSettings->r_string(section, "object_parts");
        for (int i = 0, count = _GetItemCount(names); i < count; ++i)
        {
            string128 name;
            if (const ObjectPartKind* const kind = find_object_part(_GetItem(names, i, name)))
                AddPart(*kind);
            else
                Msg("! [%s] object_parts: there is no part '%s', the object is made without it", section, name);
        }
    }
    if (m_parts)
        m_parts->load(section);
}

void CGameObject::UpdateParts()
{
    if (m_parts)
        m_parts->frame();
}

void CGameObject::TakeHit(SHit& hit)
{
    if (m_parts)
        m_parts->hit(hit);
    Hit(&hit);
}

void CGameObject::PostLoad(LPCSTR section) {}

void CGameObject::init()
{
    m_lua_game_object = nullptr;
    m_script_clsid = -1;
    m_ini_file = nullptr;
    m_spawned = false;
}

void CGameObject::reinit()
{
    m_visual_callback.clear();
    ai_location().reinit();

    m_callbacks.clear();
}

void CGameObject::reload(LPCSTR section)
{
    m_script_clsid = object_factory().script_clsid(CLS_ID);
}

void CGameObject::net_Destroy()
{
    VERIFY(m_spawned);
    if (m_parts)
        m_parts->leaving();
    if (m_anim_mov_ctrl)
        destroy_anim_mov_ctrl();

    xr_delete(m_ini_file);

    if (Visual() && smart_cast<IKinematics*>(Visual()))
        smart_cast<IKinematics*>(Visual())->Callback(nullptr, nullptr);
    //
    VERIFY(getDestroy());
    // The volume it watches is the collision form's.
    if (TriggerVolume* volume = cast_trigger_volume())
        volume->stop_watching();
    // Leave the spatial base before deleting the collision form: ray and sphere queries were
    // still finding this object in the window between the two, then touched the freed form.
    // spatial_unregister only detaches the spatial node, it never reads the form or visual.
    spatial_unregister();
    xr_delete(CForm);
    if (register_schedule())
        shedule_unregister();
    // setDestroy (true); // commented in original src
    m_attached.reset();
    // remove visual
    cNameVisual_set(nullptr);
    // ~
    setReady(FALSE);

    // While the level finds it by its id still: the entity is told that it is the current one no longer.
    if (this == Level().CurrentEntity())
    {
        Level().SetEntity(nullptr); // do not switch !!!
    }

    g_pGameLevel->Objects.net_Unregister(this);

    scriptBinder.net_Destroy();
    m_script_clsid = -1;

    CScriptGameObject::Retire(m_lua_game_object);
    m_spawned = false;
}

void CGameObject::OnEvent(const GameEvent& event)
{
    switch (event.type)
    {
    case GE_HIT:
    {
        // The hit of one who is gone meanwhile is dropped.
        SHit hit = event.as<SHit>();
        if (!Level().Server->ID_to_entity(hit.whoID))
            break;
        hit.who = Level().Objects.net_Find(hit.whoID);
        if (!hit.who)
            Msg("! ERROR: hitter object [%d] is NULL on client.", hit.whoID);
        // The type comes from a script as a number. A hit of no type pushes a thing and is no harm for a living body.
        if (hit.hit_type > ALife::eHitTypeMax || (hit.hit_type == ALife::eHitTypeMax && cast_entity_alive()))
        {
            Msg("! [%s] takes no hit of type %u", cName().c_str(), u32(hit.hit_type));
            break;
        }
        TakeHit(hit);
    }
    break;
    case GE_DESTROY:
    {
        if (H_Parent())
        {
            Msg("! ERROR (GameObject): GE_DESTROY arrived to object[%d][%s], that has parent[%d][%s], frame[%d]", ID(),
                cNameSect().c_str(), H_Parent()->ID(), H_Parent()->cName().c_str(), Device.dwFrame);

            // This object will be destroy on call function <H_Parent::Destroy>
            // or it will be call <H_Parent::Reject>  ==>  H_Parent = NULL
            // !!! ___ it is necessary to be check!
            break;
        }

        setDestroy(TRUE);
        //			MakeMeCrow		();
    }
    break;
    }
    if (m_parts)
        m_parts->event(event);
}

void VisualCallback(IKinematics* tpKinematics);

bool CGameObject::net_Spawn(CSE_Abstract* DC)
{
    VERIFY(!m_spawned);
    m_spawned = true;
    m_spawn_time = Device.dwFrame;
    m_ai_obstacle = xr_new<ai_obstacle>(this);

    CSE_Abstract* E = (CSE_Abstract*)DC;
    VERIFY(E);

    const CSE_Visual* visual = smart_cast<const CSE_Visual*>(E);
    if (visual)
    {
        cNameVisual_set(visual_name(E));
        if (visual->flags.test(CSE_Visual::flObstacle))
        {
            ISpatial* self = smart_cast<ISpatial*>(this);
            self->GetSpatialData().type |= STYPE_OBSTACLE;
        }
    }

    // Naming
    cName_set(E->s_name);
    cNameSect_set(E->s_name);
    if (E->name_replace()[0])
        cName_set(E->name_replace());

    //Alundaio:
    //R_ASSERT(!Level().Objects.net_Find(E->ID));
    if (const auto obj = Level().Objects.net_Find(E->ID))
    {
        Msg("! ERROR: CGameObject:net_spawn() Object with ID[%u] already exists! self=%s other=%s", E->ID, cName().c_str(), obj->cName().c_str());
        return false;
    }
    //-Alundaio

    setID(E->ID);

    // XForm. NaN coordinates or rotation from a save used to flow straight into
    // physics, bones and the spatial DB and crash somewhere else; the graph vertex point
    // is the nearest meaningful place. Fixed IN the server entity too, so the next save
    // stores the repaired values. No `return false`: nine subclasses discard the base
    // result, a refusal here would not stop the spawn anyway.
    if (!_valid(E->o_Position) || !_valid(E->o_Angle))
    {
        Fvector safe_position = {0.f, 0.f, 0.f};
        if (const CSE_ALifeDynamicObject* dynamic = smart_cast<const CSE_ALifeDynamicObject*>(E))
            if (ai().game_graph().valid_vertex_id(dynamic->m_tGraphID))
                safe_position = ai().game_graph().vertex(dynamic->m_tGraphID)->level_point();

        Msg("! Object [%s] section[%s] id[%u] carries invalid position (%f,%f,%f) or angle "
            "(%f,%f,%f) - replaced with graph point (%f,%f,%f), rotation zeroed",
            E->name_replace(), E->s_name.c_str(), E->ID, VPUSH(E->o_Position), VPUSH(E->o_Angle),
            VPUSH(safe_position));

        if (!_valid(E->o_Position))
            E->o_Position = safe_position;
        if (!_valid(E->o_Angle))
            E->o_Angle.set(0.f, 0.f, 0.f);
    }

    XFORM().setXYZ(E->o_Angle);
    Position().set(E->o_Position);
    VERIFY(_valid(renderable.xform));
    VERIFY(!fis_zero(DET(renderable.xform)));
    CSE_ALifeObject* O = smart_cast<CSE_ALifeObject*>(E);
    if (O && xr_strlen(O->m_ini_string))
    {
        IReader reader((void*)((O->m_ini_string).c_str()), O->m_ini_string.size());
        m_ini_file = xr_new<CInifile>(&reader, FS.get_path("$game_config$")->m_Path);
    }

    m_story_id = ALife::_STORY_ID(-1);
    if (O)
        m_story_id = O->m_story_id;

    // Net params

    setReady(TRUE);
    g_pGameLevel->Objects.net_Register(this);

    m_server_flags.one();
    if (O)
    {
        m_server_flags = O->m_flags;
        if (O->m_flags.is(CSE_ALifeObject::flVisibleForAI))
            spatial.type |= STYPE_VISIBLEFORAI;
        else
            spatial.type = (spatial.type | STYPE_VISIBLEFORAI) ^ STYPE_VISIBLEFORAI;
    }

    reload(cNameSect().c_str());
    scriptBinder.reload(cNameSect().c_str());

    reinit();
    scriptBinder.reinit();
    // load custom user data from server
    if (!E->client_data.empty())
    {
        IReader ireader = IReader(&*E->client_data.begin(), E->client_data.size());
        net_Load(ireader);
    }
    else
    {
    }

    // if we have a parent
    if (ai().get_level_graph())
    {
        if (E->ID_Parent == 0xffff)
        {
            CSE_ALifeObject* l_tpALifeObject = smart_cast<CSE_ALifeObject*>(E);
            if (l_tpALifeObject && ai().level_graph().valid_vertex_id(l_tpALifeObject->m_tNodeID))
                ai_location().level_vertex(l_tpALifeObject->m_tNodeID);
            else
            {
                CSE_Temporary* l_tpTemporary = smart_cast<CSE_Temporary*>(E);
                if (l_tpTemporary && ai().level_graph().valid_vertex_id(l_tpTemporary->m_tNodeID))
                    ai_location().level_vertex(l_tpTemporary->m_tNodeID);
            }

            if (l_tpALifeObject && ai().game_graph().valid_vertex_id(l_tpALifeObject->m_tGraphID))
                ai_location().game_vertex(l_tpALifeObject->m_tGraphID);

            validate_ai_locations(false);

            // validating position
            if (UsedAI_Locations() && ai().level_graph().inside(ai_location().level_vertex_id(), Position()) &&
                can_validate_position_on_spawn())
                Position().y = EPS_L +
                    ai().level_graph().vertex_plane_y(*ai_location().level_vertex(), Position().x, Position().z);
        }
        else
        {
            CSE_ALifeObject* const alife_object = smart_cast<CSE_ALifeObject*>(E);
            if (alife_object && ai().level_graph().valid_vertex_id(alife_object->m_tNodeID))
            {
                ai_location().level_vertex(alife_object->m_tNodeID);
                ai_location().game_vertex(alife_object->m_tGraphID);
            }
        }
    }
    //
    PositionStack.clear();
    VERIFY(_valid(renderable.xform));
    if (!Visual() && pSettings->line_exist(cNameSect(), "visual"))
        cNameVisual_set(pSettings->r_string(cNameSect(), "visual"));
    if (!CForm)
    {
        if (pSettings->line_exist(cNameSect(), "cform"))
        {
            VERIFY3(NameVisual.c_str(), "Model isn't assigned for object, but cform requisted", cName().c_str());
            CForm = xr_new<CCF_Skeleton>(this);
        }
    }
    spatial_register();
    if (register_schedule())
        shedule_register();
    // reinitialize flags
    processing_activate();
    setDestroy(false);
    MakeMeCrow();
    // ~
    m_bObjectRemoved = false;
    spawn_supplies();
    return (scriptBinder.net_Spawn(DC));
}

void CGameObject::net_Save(NET_Packet& net_packet)
{
    u32 position;
    net_packet.w_chunk_open16(position);
    save(net_packet);

// Script Binder Save ---------------------------------------

    scriptBinder.save(net_packet);

    // ----------------------------------------------------------

    net_packet.w_chunk_close16(position);
}

void CGameObject::net_Load(IReader& ireader)
{
    load(ireader);

// Script Binder Load ---------------------------------------

    scriptBinder.load(ireader);

// ----------------------------------------------------------
}

void CGameObject::save(NET_Packet& output_packet) {}
void CGameObject::load(IReader& input_packet) {}
void CGameObject::spawn_supplies()
{
    if (!spawn_ini() || ai().get_alife())
        return;

    if (!spawn_ini()->section_exist("spawn"))
        return;

    LPCSTR N, V;
    float p;
    bool bScope = false;
    bool bSilencer = false;
    bool bLauncher = false;

    for (u32 k = 0, j; spawn_ini()->r_line("spawn", k, &N, &V); k++)
    {
        VERIFY(xr_strlen(N));
        if (!pSettings->section_exist(N)) //Alundaio: Validate section exists
            continue;

        j = 1;
        p = 1.f;

        float f_cond = 1.0f;
        if (V && xr_strlen(V))
        {
            int n = _GetItemCount(V);
            string16 temp;
            if (n > 0)
                j = atoi(_GetItem(V, 0, temp)); // count

            if (nullptr != strstr(V, "prob="))
                p = (float)atof(strstr(V, "prob=") + 5);
            if (fis_zero(p))
                p = 1.f;
            if (!j)
                j = 1;
            if (nullptr != strstr(V, "cond="))
                f_cond = (float)atof(strstr(V, "cond=") + 5);
            bScope = (nullptr != strstr(V, "scope"));
            bSilencer = (nullptr != strstr(V, "silencer"));
            bLauncher = (nullptr != strstr(V, "launcher"));
        }
        for (u32 i = 0; i < j; ++i)
        {
            if (::Random.randF(1.f) < p)
            {
                CSE_Abstract* A = Level().spawn_item(N, Position(), ai_location().level_vertex_id(), ID(), true);

                CSE_ALifeInventoryItem* pSE_InventoryItem = smart_cast<CSE_ALifeInventoryItem*>(A);
                if (pSE_InventoryItem)
                    pSE_InventoryItem->m_fCondition = f_cond;

                CSE_ALifeItemWeapon* W = smart_cast<CSE_ALifeItemWeapon*>(A);
                if (W)
                {
                    if (W->m_scope_status == ALife::eAddonAttachable)
                        W->m_addon_flags.set(CSE_ALifeItemWeapon::eWeaponAddonScope, bScope);
                    if (W->m_silencer_status == ALife::eAddonAttachable)
                        W->m_addon_flags.set(CSE_ALifeItemWeapon::eWeaponAddonSilencer, bSilencer);
                    if (W->m_grenade_launcher_status == ALife::eAddonAttachable)
                        W->m_addon_flags.set(CSE_ALifeItemWeapon::eWeaponAddonGrenadeLauncher, bLauncher);
                }

                NET_Packet P;
                A->Spawn_Write(P, TRUE);
                Level().Send(P);
                F_entity_Destroy(A);
            }
        }
    }
}

void CGameObject::setup_parent_ai_locations(bool assign_position)
{
    VERIFY(H_Parent());
    CGameObject* l_tpGameObject = smart_cast<CGameObject*>(H_Parent());
    VERIFY(l_tpGameObject);

    // get parent's position
    if (assign_position && use_parent_ai_locations())
        Position().set(l_tpGameObject->Position());

    // setup its ai locations
    if (!UsedAI_Locations())
        return;

    if (!ai().get_level_graph())
        return;

    if (l_tpGameObject->UsedAI_Locations() &&
        ai().level_graph().valid_vertex_id(l_tpGameObject->ai_location().level_vertex_id()))
        ai_location().level_vertex(l_tpGameObject->ai_location().level_vertex_id());
    else
        validate_ai_locations(false);

    if (ai().game_graph().valid_vertex_id(l_tpGameObject->ai_location().game_vertex_id()))
        ai_location().game_vertex(l_tpGameObject->ai_location().game_vertex_id());
    else
        ai_location().game_vertex(ai().cross_table().vertex(ai_location().level_vertex_id()).game_vertex_id());
}

u32 CGameObject::new_level_vertex_id() const
{
    Fvector center;
    Center(center);
    center.x = Position().x;
    center.z = Position().z;
    return (ai().level_graph().vertex(ai_location().level_vertex_id(), center));
}

void CGameObject::update_ai_locations(bool decrement_reference)
{
    // CLevelGraph::vertex() answers u32(-1) on an ordinary search miss, and every check on this
    // path used to be a VERIFY - gone in release, with the id then multiplied by six and read as a
    // cross-table cell. Usually that lands in mapped memory and quietly returns a foreign graph
    // vertex; under a guarded heap it is a plain access violation.
    u32 l_dwNewLevelVertexID = new_level_vertex_id();
    if (!ai().level_graph().valid_vertex_id(l_dwNewLevelVertexID))
    {
        static u32 reported = 0;
        if (reported < 8)
        {
            ++reported;
            Msg("! No level vertex for [%s], placement skipped (id %u)", cName().c_str(), l_dwNewLevelVertexID);
        }
        return;
    }
    if (decrement_reference && (ai_location().level_vertex_id() == l_dwNewLevelVertexID))
        return;

    ai_location().level_vertex(l_dwNewLevelVertexID);

    // The condition was inverted (!graph && table): without a graph AND without a table, or with
    // a graph but no table, it fell through into cross_table(). Either one missing means stop.
    if (!ai().get_game_graph() || !ai().get_cross_table())
        return;

    // The cross table has its own bound, and it need not agree with the level graph - they are
    // different files, and a mismatch between them is exactly what produces these misses.
    const u32 level_vertex_id = ai_location().level_vertex_id();
    if (level_vertex_id >= ai().cross_table().header().level_vertex_count())
    {
        static u32 reported = 0;
        if (reported < 8)
        {
            ++reported;
            Msg("! Level vertex %u is outside the cross table (%u entries) for [%s], graph binding skipped",
                level_vertex_id, ai().cross_table().header().level_vertex_count(), cName().c_str());
        }
        return;
    }

    const GameGraph::_GRAPH_ID game_vertex_id = ai().cross_table().vertex(level_vertex_id).game_vertex_id();
    if (!ai().game_graph().valid_vertex_id(game_vertex_id))
    {
        static u32 reported = 0;
        if (reported < 8)
        {
            ++reported;
            Msg("! Cross table yields an invalid game vertex %u for [%s]", u32(game_vertex_id), cName().c_str());
        }
        return;
    }
    ai_location().game_vertex(game_vertex_id);
}

void CGameObject::validate_ai_locations(bool decrement_reference)
{
    if (!ai().get_level_graph())
        return;

    if (!UsedAI_Locations())
        return;

    update_ai_locations(decrement_reference);
}

void CGameObject::spatial_register()
{
    // One that is to go is in no picture and in no query, however many frames its end is away.
    if (getDestroy())
        return;
    Center(spatial.sphere.P);
    spatial.sphere.R = Radius();
    GameObjectSides::spatial_register();
    LevelTriggers::moved(*this, spatial.sphere);
}

void CGameObject::spatial_unregister()
{
    if (spatial_registered())
        LevelTriggers::moved(*this, spatial.sphere);
    GameObjectSides::spatial_unregister();
}

void CGameObject::spatial_move()
{
    if (H_Parent())
        setup_parent_ai_locations();
    else if (Visual())
        validate_ai_locations();
    //
    const Fsphere from = spatial.sphere;
    Center(spatial.sphere.P);
    spatial.sphere.R = Radius();
    GameObjectSides::spatial_move();
    if (spatial_registered())
        LevelTriggers::moved(*this, from);
}

void CGameObject::spatial_update(float eps_P, float eps_R)
{
    //
    BOOL bUpdate = FALSE;
    if (PositionStack.empty())
    {
        // Empty
        bUpdate = TRUE;
        PositionStack.push_back(GameObjectSavedPosition());
        PositionStack.back().dwTime = Device.dwTimeGlobal;
        PositionStack.back().vPosition = Position();
    }
    else
    {
        if (PositionStack.back().vPosition.similar(Position(), eps_P))
        {
            // Just update time
            PositionStack.back().dwTime = Device.dwTimeGlobal;
        }
        else
        {
            // Register _new_ record
            bUpdate = TRUE;
            if (PositionStack.size() < 4)
            {
                PositionStack.push_back(GameObjectSavedPosition());
            }
            else
            {
                PositionStack[0] = PositionStack[1];
                PositionStack[1] = PositionStack[2];
                PositionStack[2] = PositionStack[3];
            }
            PositionStack.back().dwTime = Device.dwTimeGlobal;
            PositionStack.back().vPosition = Position();
        }
    }

    if (bUpdate)
    {
        spatial_move();
    }
    else
    {
        if (spatial_registered())
        {
            // Object registered!
            if (!fsimilar(Radius(), spatial.sphere.R, eps_R))
                spatial_move();
            else
            {
                Fvector C;
                Center(C);
                if (!C.similar(spatial.sphere.P, eps_P))
                    spatial_move();
            }
            // else nothing to do :_)
        }
    }
}

IGameObject* CGameObject::H_SetParent(IGameObject* new_parent, bool just_before_destroy)
{
    if (new_parent == Parent)
        return new_parent;
    IGameObject* old_parent = Parent;
    VERIFY2(!new_parent || !old_parent, "Before set parent - execute H_SetParent(0)");
    if (!old_parent)
        OnH_B_Chield(); // before attach
    else
        OnH_B_Independent(just_before_destroy); // before detach
    if (new_parent)
        spatial_unregister();
    else
        spatial_register();
    Parent = new_parent;
    if (!old_parent)
        OnH_A_Chield(); // after attach
    else
        OnH_A_Independent(); // after detach
    MakeMeCrow();
    return old_parent;
}

void CGameObject::OnH_A_Chield() {}
void CGameObject::OnH_B_Chield()
{
    //
    setVisible(false);
    // ~
    /// PHSetPushOut();????
}

void CGameObject::OnH_A_Independent() { setVisible(true); }
void CGameObject::OnH_B_Independent(bool just_before_destroy)
{
    setup_parent_ai_locations(false);
    CGameObject* parent = smart_cast<CGameObject*>(H_Parent());
    VERIFY(parent);
    if (ai().get_level_graph() && ai().level_graph().valid_vertex_id(parent->ai_location().level_vertex_id()))
        validate_ai_locations(false);
}

void CGameObject::setDestroy(bool _destroy)
{
    if (_destroy == (BOOL)Props.bDestroy)
        return;
    Props.bDestroy = _destroy ? 1 : 0;
    if (_destroy)
    {
        spatial_unregister();
        g_pGameLevel->Objects.register_object_to_destroy(this);
    }
}

void CGameObject::renderable_Parts(SceneParts& parts)
{
    const CGameObject* parent = smart_cast<CGameObject*>(H_Parent());
    const bool ghost = IsGhost() || (parent && parent->IsGhost());
    parts.add(*this, Visual(), XFORM(), (ghost ? ScenePart::Ghost : 0) | (eyes_shut() ? ScenePart::EyesShut : 0));
    if (m_attached)
        m_attached->Show(*this, parts, ghost ? ScenePart::Ghost : 0);
}

AttachedVisuals& CGameObject::make_attached_visuals()
{
    if (!m_attached)
        m_attached = xr_make_unique<AttachedVisuals>();
    return *m_attached;
}

void CGameObject::renderable_Drawn()
{
    MakeMeCrow();
    m_drawn_frame.store(Device.dwFrame, std::memory_order_relaxed);
}

GameObjectSavedPosition CGameObject::ps_Element(u32 ID) const
{
    VERIFY(ID < ps_Size());
    return PositionStack[ID];
}

bool CGameObject::UsedAI_Locations() { return (m_server_flags.test(CSE_ALifeObject::flUsedAI_Locations)); }
bool CGameObject::TestServerFlag(u32 Flag) const { return (m_server_flags.test(Flag)); }
void CGameObject::add_visual_callback(visual_callback callback)
{
    VERIFY(smart_cast<IKinematics*>(Visual()));
    [[maybe_unused]] auto I = std::find(visual_callbacks().begin(), visual_callbacks().end(), callback);
    VERIFY(I == visual_callbacks().end());

    if (m_visual_callback.empty())
        SetKinematicsCallback(true);
    m_visual_callback.push_back(callback);
}

void CGameObject::remove_visual_callback(visual_callback callback)
{
    CALLBACK_VECTOR_IT I = std::find(m_visual_callback.begin(), m_visual_callback.end(), callback);
    VERIFY(I != m_visual_callback.end());
    m_visual_callback.erase(I);
    if (m_visual_callback.empty())
        SetKinematicsCallback(false);
}

void CGameObject::SetKinematicsCallback(bool set)
{
    if (!Visual())
        return;
    if (set)
        smart_cast<IKinematics*>(Visual())->Callback(VisualCallback, this);
    else
        smart_cast<IKinematics*>(Visual())->Callback(nullptr, nullptr);
};

void VisualCallback(IKinematics* tpKinematics)
{
    if (!tpKinematics)
        return;

    CGameObject* game_object =
        smart_cast<CGameObject*>(static_cast<IGameObject*>(tpKinematics->GetUpdateCallbackParam()));
    VERIFY(game_object);
    if (!game_object)
        return;
    for (const auto& cb : game_object->visual_callbacks())
        cb(tpKinematics);
}

CScriptGameObject* CGameObject::lua_game_object() const
{
    if (!m_spawned)
        Msg("! you are trying to use a destroyed object [%x]", this);
    VERIFY(m_spawned);
    if (!m_lua_game_object)
        m_lua_game_object = xr_new<CScriptGameObject>(const_cast<CGameObject*>(this));
    return (m_lua_game_object);
}

CScriptGameObject* CGameObject::lua_game_object(const IGameObject* object)
{
    const auto* game_object = smart_cast<const CGameObject*>(object);
    return game_object ? game_object->lua_game_object() : nullptr;
}

bool CGameObject::NeedToDestroyObject() const { return false; }
void CGameObject::DestroyObject()
{
    if (m_bObjectRemoved)
        return;
    m_bObjectRemoved = true;
    // What the server has destroyed already is on its way out: an empty box of rounds a script has released, say.
    if (getDestroy() || !Level().Server->ID_to_entity(ID()))
        return;

    Level().Post({ GE_DESTROY, ID() });
}

void CGameObject::shedule_Update(u32 dt)
{
    //уничтожить
    if (NeedToDestroyObject())
    {
        Msg("--NeedToDestroyObject for [%d][%d]", ID(), Device.dwFrame);
        DestroyObject();
    }
    GameObjectSides::shedule_Update(dt);
    spatial_update(g_any_object->moved, g_any_object->moved);
    // Always make me crow on shedule-update
    // Makes sure that update-cl called at least with freq of shedule-update
    MakeMeCrow();
    // ~
    if (m_parts)
        m_parts->think(dt);
    scriptBinder.shedule_Update(dt);
}

bool CGameObject::net_SaveRelevant() { return scriptBinder.net_SaveRelevant(); }
//игровое имя объекта
LPCSTR CGameObject::Name() const { return (cName().c_str()); }
u32 CGameObject::ef_creature_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid creature type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
}

u32 CGameObject::ef_equipment_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid equipment type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
    //	return		(6);
}

u32 CGameObject::ef_main_weapon_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid main weapon type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
    //	return		(5);
}

u32 CGameObject::ef_anomaly_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid anomaly type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
}

u32 CGameObject::ef_weapon_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid weapon type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
}

u32 CGameObject::ef_detector_type() const
{
    string16 temp;
    CLSID2TEXT(CLS_ID, temp);
    R_ASSERT3(false, "Invalid detector type request, virtual function is not properly overridden!", temp);
    return (u32(-1));
}

LPCSTR CGameObject::visual_name(CSE_Abstract* server_entity)
{
    const CSE_Visual* visual = smart_cast<const CSE_Visual*>(server_entity);
    VERIFY(visual);
    return (visual->get_visual());
}
bool CGameObject::animation_movement_controlled() const
{
    return !!animation_movement() && animation_movement()->IsActive();
}

void CGameObject::update_animation_movement_controller()
{
    if (!m_anim_mov_ctrl)
        return;

    if (m_anim_mov_ctrl->IsActive())
    {
        m_anim_mov_ctrl->OnFrame();
        return;
    }

    destroy_anim_mov_ctrl();
}

bool CGameObject::is_ai_obstacle() const { return false; }
void CGameObject::OnChangeVisual()
{
    if (m_anim_mov_ctrl)
        destroy_anim_mov_ctrl();
}

bool CGameObject::InPicture() const { return m_drawn_frame.load(std::memory_order_relaxed) + 2 > Device.dwFrame; }

float CGameObject::scale_by_distance() const
{
    return Device.vCameraPosition.distance_to(Position()) / g_any_object->followed_least;
}

// By the distance to the camera. What is in the picture is as near as the lens shows it: a man in a scope is followed as
// closely as one who stands there without it.
float CGameObject::shedule_Scale() const
{
    const float scale = scale_by_distance();
    return Device.fFOV < g_fov && InPicture() ? scale * tanf(deg2rad(Device.fFOV) * 0.5f) / tanf(deg2rad(g_fov) * 0.5f) :
                                                scale;
}

bool CGameObject::shedule_Needed() { return (!getDestroy()); }
void CGameObject::create_anim_mov_ctrl(const BlendRef& b, Fmatrix* start_pose, bool local_animation)
{
    if (animation_movement_controlled())
    {
        m_anim_mov_ctrl->NewBlend(b, start_pose ? *start_pose : XFORM(), local_animation);
    }
    else
    {
        if (m_anim_mov_ctrl)
            destroy_anim_mov_ctrl();


        VERIFY(Visual());
        IKinematics* K = Visual()->dcast_PKinematics();
        VERIFY(K);

        m_anim_mov_ctrl = xr_new<animation_movement_controller>(&XFORM(), start_pose ? *start_pose : XFORM(), K, b);
    }
}

void CGameObject::destroy_anim_mov_ctrl() { xr_delete(m_anim_mov_ctrl); }
IC bool similar(const Fmatrix& _0, const Fmatrix& _1, const float& epsilon = EPS)
{
    if (!_0.i.similar(_1.i, epsilon))
        return false;

    if (!_0.j.similar(_1.j, epsilon))
        return false;

    if (!_0.k.similar(_1.k, epsilon))
        return false;

    if (!_0.c.similar(_1.c, epsilon))
        return false;

    // note: we do not compare projection here
    return true;
}

void CGameObject::UpdateCL()
{
// IGameObject::UpdateCL();
// consistency check
    spatial_update(g_any_object->moved_seen, g_any_object->moved_seen);
    // crow
    if (Parent == g_pGameLevel->CurrentViewEntity() || AlwaysTheCrow())
        MakeMeCrow();
    else
    {
        float dist = Device.vCameraPosition.distance_to_sqr(Position());
        if (dist < _sqr(g_object_turns->followed_near))
            MakeMeCrow();
        else if (dist < _sqr(g_object_turns->followed_seen) && InPicture())
            MakeMeCrow();
    }

    if (m_parts)
        UpdateParts();

    if (H_Parent())
        return;

    if (similar(XFORM(), m_previous_matrix, EPS))
        return;

    on_matrix_change(m_previous_matrix);
    m_previous_matrix = XFORM();
}

void CGameObject::on_matrix_change(const Fmatrix& previous) { obstacle().on_move(); }

bool CGameObject::use(IGameObject* obj)
{
    VERIFY(obj);
    if (const auto& listener = callback(GameObject::eUseObject))
        listener(lua_game_object(), obj->lua_game_object());
    return true;
}

LPCSTR CGameObject::tip_text() { return m_sTipText.c_str(); }
void CGameObject::set_tip_text(LPCSTR new_text) { m_sTipText = new_text; }
void CGameObject::set_tip_text_default() { m_sTipText = nullptr; }
bool CGameObject::nonscript_usable() { return m_bNonscriptUsable; }
void CGameObject::set_nonscript_usable(bool usable) { m_bNonscriptUsable = usable; }
