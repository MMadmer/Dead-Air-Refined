// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#include "physics_stage.h"

#include "xrCore/FS.h"

#include "check.h"

#include <filesystem>
#include <fstream>
#include <sstream>

namespace physics_stage
{
void load_materials()
{
    struct Numbers
    {
        pcstr name;
        u32 flags;
        float friction, damping, spring, bounce_start, bouncing, flotation;
    };
    // The order is the enumeration's.
    static constexpr Numbers table[mCount]{
        {"materials\\concrete", 0x40000018, 1.f, 1.f, 0.8f, 0.f, 0.f, 1.f},
        {"materials\\metal", 0x4000001c, 1.f, 1.f, 1.f, 0.f, 0.1f, 1.f},
        {"materials\\bricks", 0x40000016, 1.f, 1.f, 1.f, 5.f, 0.3f, 1.f},
        {"materials\\glass", 0x40000012, 1.f, 1.f, 1.f, 0.f, 0.27f, 1.f},
        {"materials\\earth_slide", 0xc0002018, 0.3f, 1.f, 0.8f, 0.f, 0.f, 0.9f},
        {"materials\\bush", 0x20002c82, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f},
        {"objects\\small_box", 0x40000107, 1.f, 1.f, 1.f, 0.f, 0.f, 1.f},
        {"objects\\barrel", 0x40000112, 1.5f, 1.f, 0.75f, 0.f, 0.f, 1.f},
        {"objects\\car_cabine", 0x40000112, 0.3f, 2.f, 1.f, 0.f, 0.f, 1.f},
        {"objects\\car_wheel", 0x4000011a, 1.f, 2.f, 2.f, 0.f, 0.f, 1.f},
        {"objects\\dead_body", 0x40000112, 0.5f, 1.f, 0.8f, 0.f, 0.f, 1.f},
        {"creatures\\actor", 0x40002112, 0.8f, 1.f, 0.8f, 0.f, 0.f, 1.f},
        {"creatures\\human", 0x40002112, 0.8f, 1.f, 0.8f, 0.f, 0.f, 1.f},
        {"objects\\tin_can", 0x40000102, 1.f, 1.f, 1.f, 0.f, 0.f, 1.f},
        {"materials\\fake", 0x20003c80, 1.f, 1.f, 0.7f, 0.f, 0.01f, 1.f},
    };
    static bool loaded = false;
    if (loaded)
        return;
    loaded = true;
    tests::start_file_system(); // the material of the ice is a setting

    CMemoryWriter file;
    file.open_chunk(GAMEMTLS_CHUNK_VERSION);
    file.w_u16(GAMEMTL_CURRENT_VERSION);
    file.close_chunk();
    file.open_chunk(GAMEMTLS_CHUNK_AUTOINC);
    file.w_u32(mCount);
    file.w_u32(0);
    file.close_chunk();
    file.open_chunk(GAMEMTLS_CHUNK_MTLS);
    for (u32 i = 0; i < mCount; ++i)
    {
        const Numbers& m = table[i];
        file.open_chunk(i);
        file.open_chunk(GAMEMTL_CHUNK_MAIN);
        file.w_u32(i);
        file.w_stringZ(m.name);
        file.close_chunk();
        file.open_chunk(GAMEMTL_CHUNK_FLAGS);
        file.w_u32(m.flags);
        file.close_chunk();
        file.open_chunk(GAMEMTL_CHUNK_PHYSICS);
        for (const float number : {m.friction, m.damping, m.spring, m.bounce_start, m.bouncing})
            file.w_float(number);
        file.close_chunk();
        file.open_chunk(GAMEMTL_CHUNK_FACTORS);
        for (const float number : {1.f, 1.f, 0.f, 0.f})
            file.w_float(number);
        file.close_chunk();
        file.open_chunk(GAMEMTL_CHUNK_FLOTATION);
        file.w_float(m.flotation);
        file.close_chunk();
        file.close_chunk();
    }
    file.close_chunk();
    IReader reader(file.pointer(), file.size());
    CHECK(GMLib.Load(reader));
}

//
// Ground
//
void Ground::quad(Fvector a, Fvector b, Fvector c, Fvector d, u16 material)
{
    const u32 first = u32(verts.size());
    verts.insert(verts.end(), {a, b, c, d});
    for (const auto& [u, v, w] : {std::array{0u, 1u, 2u}, std::array{0u, 2u, 3u}})
    {
        CDB::TRI& tri = tris.emplace_back();
        tri.verts[0] = first + u;
        tri.verts[1] = first + v;
        tri.verts[2] = first + w;
        tri.dummy = 0;
        tri.face.material = material;
    }
}

void Ground::floor(const Fvector& center, float half, u16 material)
{
    constexpr float face = 5.f;
    const int count = iCeil(half * 2.f / face);
    const float size = half * 2.f / float(count), y = center.y;
    for (int ix = 0; ix < count; ++ix)
    {
        for (int iz = 0; iz < count; ++iz)
        {
            const float x = center.x - half + float(ix) * size, z = center.z - half + float(iz) * size;
            quad(vec(x, y, z), vec(x, y, z + size), vec(x + size, y, z + size), vec(x + size, y, z), material);
        }
    }
}

void Ground::box(const Fvector& lo, const Fvector& hi, u16 material)
{
    const Fvector a = lo, b = hi;
    quad(vec(a.x, b.y, a.z), vec(a.x, b.y, b.z), vec(b.x, b.y, b.z), vec(b.x, b.y, a.z), material); // up
    quad(vec(a.x, a.y, a.z), vec(b.x, a.y, a.z), vec(b.x, a.y, b.z), vec(a.x, a.y, b.z), material); // down
    quad(vec(a.x, a.y, a.z), vec(a.x, b.y, a.z), vec(b.x, b.y, a.z), vec(b.x, a.y, a.z), material); // -z
    quad(vec(b.x, a.y, b.z), vec(b.x, b.y, b.z), vec(a.x, b.y, b.z), vec(a.x, a.y, b.z), material); // +z
    quad(vec(a.x, a.y, b.z), vec(a.x, b.y, b.z), vec(a.x, b.y, a.z), vec(a.x, a.y, a.z), material); // -x
    quad(vec(b.x, a.y, a.z), vec(b.x, b.y, a.z), vec(b.x, b.y, b.z), vec(b.x, a.y, b.z), material); // +x
}

void Ground::slope(const Fvector& from, float half_width, float length, float degrees, u16 material)
{
    const float rise = length * tanf(deg2rad(degrees));
    const float x0 = from.x - half_width, x1 = from.x + half_width;
    quad(vec(x0, from.y, from.z), vec(x0, from.y + rise, from.z + length), vec(x1, from.y + rise, from.z + length),
        vec(x1, from.y, from.z), material);
}

void Ground::stairs(const Fvector& from, float half_width, float rise, float run, int count, u16 material)
{
    const float x0 = from.x - half_width, x1 = from.x + half_width;
    for (int i = 0; i < count; ++i)
    {
        const float y0 = from.y + rise * float(i), y1 = y0 + rise, z0 = from.z + run * float(i), z1 = z0 + run;
        quad(vec(x0, y0, z0), vec(x0, y1, z0), vec(x1, y1, z0), vec(x1, y0, z0), material);
        quad(vec(x0, y1, z0), vec(x0, y1, z1), vec(x1, y1, z1), vec(x1, y1, z0), material);
    }
}

//
// Skeleton
//
Skeleton::~Skeleton()
{
    for (CBoneData* bone : bones)
        xr_delete(bone);
}

CBoneData& Skeleton::add(pcstr name, int parent, const Fvector& at, float mass, u16 material)
{
    CBoneData* bone = xr_new<CBoneData>(u16(bones.size()));
    bone->name = name;
    bone->bind_transform.translate(at);
    bone->game_mtl_name = GMLib.GetMaterialByIdx(material)->m_Name;
    bone->game_mtl_idx = material;
    bone->mass = mass;
    bone->center_of_mass.set(0.f, 0.f, 0.f);
    bone->obb.invalidate();
    if (parent >= 0)
    {
        bone->SetParentID(u16(parent));
        bones[parent]->children.push_back(bone);
    }
    bones.push_back(bone);
    return *bone;
}

void Skeleton::box(CBoneData& bone, const Fvector& half, const Fvector& center)
{
    bone.shape.type = SBoneShape::stBox;
    bone.shape.box.m_rotate.identity();
    bone.shape.box.m_translate = center;
    bone.shape.box.m_halfsize = half;
    bone.obb = bone.shape.box;
    bone.center_of_mass = center;
}

void Skeleton::sphere(CBoneData& bone, float radius, const Fvector& center)
{
    box(bone, vec(radius, radius, radius), center);
    bone.shape.type = SBoneShape::stSphere;
    bone.shape.sphere.set(center, radius);
}

void Skeleton::cylinder(CBoneData& bone, float radius, float height, const Fvector& direction, const Fvector& center)
{
    Fvector half;
    for (int i = 0; i < 3; ++i)
        half[i] = _max(_abs(direction[i]) * height * 0.5f, radius);
    box(bone, half, center);
    bone.shape.type = SBoneShape::stCylinder;
    bone.shape.cylinder.m_center = center;
    bone.shape.cylinder.m_direction = direction;
    bone.shape.cylinder.m_height = height;
    bone.shape.cylinder.m_radius = radius;
}

void Skeleton::joint(CBoneData& bone, EJointType type, float friction)
{
    bone.IK_data.type = type;
    bone.IK_data.friction = friction;
}

void Skeleton::limit(CBoneData& bone, int axis, float lo_degrees, float hi_degrees)
{
    bone.IK_data.limits[axis].limit.set(deg2rad(lo_degrees), deg2rad(hi_degrees));
}

void Skeleton::bind()
{
    instances.resize(bones.size());
    m_visible.clear();
    for (u32 id = 0; id < bones.size(); ++id)
        m_visible.set(id);
    m_root = 0;
    m_box.invalidate();
    for (CBoneData* bone : bones)
    {
        CBoneInstance& instance = instances[bone->GetSelfID()];
        instance.construct();
        instance.mTransform = bone->bind_transform;
        if (bone->GetParentID() != BI_NONE)
            instance.mTransform.mulA_43(instances[bone->GetParentID()].mTransform);
        if (bone->shape.type == SBoneShape::stNone)
            continue;
        Fbox box;
        box.setb(bone->obb.m_translate, bone->obb.m_halfsize);
        box.xform(instance.mTransform);
        m_box.merge(box);
    }
}

void Skeleton::user_data(pcstr ini)
{
    IReader reader(const_cast<char*>(ini), xr_strlen(ini));
    m_user_data = std::make_unique<CInifile>(&reader);
}

u16 Skeleton::LL_BoneID(LPCSTR name)
{
    for (const CBoneData* bone : bones)
    {
        if (bone->name == name)
            return bone->GetSelfID();
    }
    return BI_NONE;
}

void Skeleton::LL_SetBoneVisible(u16 id, BOOL visible, BOOL recursive)
{
    m_visible.set(id, visible);
    ++m_visible_stamp;
    if (!recursive)
        return;
    for (const CBoneData* child : bones[id]->children)
        LL_SetBoneVisible(child->GetSelfID(), visible, TRUE);
}

//
// Body
//
Body::Body()
{
    static u16 count = 0;
    m_id = count++;
    xform.identity();
}

Body::~Body() { remove(); }

CPhysicsShell* Body::build(const Fvector& at, bool asleep, float yaw_degrees)
{
    skeleton.bind();
    xform.rotateY(deg2rad(yaw_degrees));
    xform.c = at;
    shell = P_build_Shell(this, asleep);
    return shell;
}

void Body::remove()
{
    if (shell)
        destroy_physics_shell(shell);
}

void Body::throw_at(const Fvector& linear, const Fvector& angular)
{
    shell->Enable();
    shell->set_LinearVel(linear);
    shell->set_AngularVel(angular);
}

Fvector Body::position() const { return shell->get_ElementByStoreOrder(0)->mass_Center(); }

Fvector Body::velocity() const
{
    Fvector v;
    shell->get_ElementByStoreOrder(0)->get_LinearVel(v);
    return v;
}

CPhysicsElement& Body::part(pcstr bone) { return *shell->get_Element(bone); }

//
// Walker
//
Walker::Walker(Kind kind, const Fvector& at, float height) : m_kind(kind)
{
    const bool is_actor = kind == actor;
    character = xr_new<CPHCharacter>(is_actor ? CPHCharacter::Kind::actor : CPHCharacter::Kind::creature);
    character->SetMas(is_actor ? 80.f : 100.f);
    character->SetPosition(at);
    const Fvector size = {0.6f, height, 0.6f};
    character->Create(size);
    character->SetMaterial(is_actor ? mActor : mHuman);
    character->SetAirControlFactor(0.02f);
    character->SetPosition(at);
    character->SetCollisionDamageFactor(0.5f * 0.5f);
    character->SetPhysicsRefObject(&body);
    character->SetPLastMaterialIDX(&m_last_material);
    character->SetRestrictionType(is_actor ? rtActor : rtStalker);
    character->SetRestrictorRadius(rtStalker, 0.55f);
    character->SetRestrictorRadius(rtMonsterMedium, 0.1f);
    character->SetJupmUpVelocity(6.85f);
    body.xform.c = at;
}

Walker::~Walker()
{
    if (body.capture)
        phcapture_destroy(body.capture);
    character->Destroy();
    xr_delete(character);
}

void Walker::ask(const Fvector& velocity, bool jump)
{
    const float speed = velocity.magnitude();
    // The player's control is an acceleration ten times the speed it stands for.
    const Fvector control = m_kind == actor ? Fvector().mul(velocity, 10.f) : velocity;
    character->IPosition(body.xform.c);
    character->SetCamDir(speed > EPS ? Fvector().normalize(velocity) : vec(0.f, 0.f, 1.f));
    character->SetMaximumVelocity(speed);
    character->SetAcceleration(control);
    if (jump)
        character->Jump(control);
    m_contact_speed = character->CollisionDamageInfo()->ContactVelocity();
    character->Reinit();
}

bool Walker::lead(const Fvector& velocity)
{
    // One that stands is told so only while its physics is awake, as the game does.
    if (fis_zero(velocity.magnitude()) && character->IsEnabled())
    {
        ask({});
        return false;
    }
    character->SetVelocity(velocity);
    if (place(Fvector().mad(position(), velocity, frame_time)))
    {
        m_contact_speed = 0.f;
        return true;
    }
    ask(velocity);
    return false;
}

Fvector Walker::position() const
{
    Fvector p;
    character->GetPosition(p);
    return p;
}

Fvector Walker::velocity() const
{
    Fvector v;
    character->GetVelocity(v);
    return v;
}

//
// Stage
//
Stage::Stage(const char* scene, const Ground& ground) : m_scene(scene)
{
    load_materials();
    // The world is a hundred metres of air around the ground.
    Fbox bounds;
    bounds.invalidate();
    for (const Fvector& v : ground.verts)
        bounds.modify(v);
    xr_vector<Fvector> verts = ground.verts;
    verts.push_back(Fvector().add(bounds.vMin, vec(-50.f, 0.f, -50.f)));
    verts.push_back(Fvector().add(bounds.vMax, vec(50.f, 50.f, 50.f)));
    m_space.Edit({}, verts, ground.tris);
    Device.fTimeDelta = frame_time;
    Device.dwTimeGlobal = 0;
    create_physics_world(&m_space, nullptr, Device);
}

Stage::~Stage()
{
    destroy_physics_world();

    const std::string path = tests::golden_folder() + "/physics/" + m_scene + ".txt";
    char trace[32];
    snprintf(trace, sizeof(trace), "%016" PRIx64, m_trace);
    if (tests::recording())
    {
        std::filesystem::create_directories(std::filesystem::path(path).parent_path());
        std::ofstream file(path, std::ios::binary);
        for (const Value& v : m_values)
        {
            char line[256];
            snprintf(line, sizeof(line), "%-32s %10.4f +- %.4f\n", v.name.c_str(), v.is, v.tolerance);
            file << line;
        }
        file << "trace " << trace << '\n';
        return;
    }

    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        tests::fail(m_scene.c_str(), 0, "the scene is recorded", "run with --record");
        return;
    }
    size_t at = 0;
    for (std::string line; std::getline(file, line);)
    {
        std::istringstream words(line);
        std::string name, sign;
        words >> name;
        if (name == "trace")
        {
            std::string recorded;
            words >> recorded;
            CHECK(recorded == trace || !tests::same_maths, "%s: every state is the recorded one (%s, now %s)", m_scene.c_str(), recorded.c_str(), trace);
            continue;
        }
        double was = 0, tolerance = 0;
        words >> was >> sign >> tolerance;
        if (at == m_values.size() || m_values[at].name != name)
        {
            tests::fail(m_scene.c_str(), int(at) + 1, "the scene measures what is recorded", "'%s'", name.c_str());
            return;
        }
        // (Half of the last digit of the record.)
        CHECK_NEAR(m_values[at].is, was, tolerance + 0.00005, "%s: %s was %.4f, now %.4f", m_scene.c_str(), name.c_str(), was,
            m_values[at].is);
        ++at;
    }
    CHECK(at == m_values.size(), "%s: %s is not recorded", m_scene.c_str(), at < m_values.size() ? m_values[at].name.c_str() : "");
}

void Stage::trace(const void* data, size_t size)
{
    for (size_t i = 0; i < size; ++i)
        m_trace = (m_trace ^ static_cast<const u8*>(data)[i]) * 0x100000001b3ull;
}

void Stage::frame(float dt)
{
    Device.fTimeDelta = dt;
    Device.dwTimeDelta = iFloor(dt * 1000.f + 0.5f);
    Device.dwTimeGlobal += Device.dwTimeDelta;
    ++Device.dwFrame;
    physics_world()->FrameStep(dt);
    for (const CPhysicsShell* shell : m_shells)
    {
        for (u16 i = 0; i < shell->get_ElementsNumber(); ++i)
        {
            const CPhysicsElement& element = *shell->get_ElementByStoreOrder(i);
            Fmatrix place;
            element.GetGlobalTransformDynamic(&place);
            Fvector linear, angular;
            element.get_LinearVel(linear);
            element.get_AngularVel(angular);
            trace(&place, sizeof(place));
            trace(&linear, sizeof(linear));
            trace(&angular, sizeof(angular));
        }
    }
    for (const Walker* walker : m_walkers)
    {
        const Fvector position = walker->position(), velocity = walker->velocity();
        trace(&position, sizeof(position));
        trace(&velocity, sizeof(velocity));
    }
}

void Stage::run(float seconds)
{
    for (int left = iFloor(seconds / frame_time + 0.5f); left > 0; --left)
        frame();
}

float Stage::settle(CPhysicsShell& shell, float limit)
{
    float seconds = 0.f;
    for (; seconds < limit && shell.isEnabled(); seconds += frame_time)
        frame();
    return seconds;
}

void Stage::value(const char* quantity, float is, float tolerance) { m_values.push_back({quantity, is, tolerance}); }

void Stage::forget()
{
    m_shells.clear();
    m_walkers.clear();
}
} // namespace physics_stage
