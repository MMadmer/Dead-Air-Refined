// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The models by their names (docs/dead-air/ASSETS.md, "Models"). A model is read once, by whichever thread asks for it first;
// the visuals of the game are its instances, which share what was read. A model without instances stays until its room is
// needed or its level goes.
#pragma once

#include "ModelRest.h"
#include "xrAssets/Lane.h"
#include "xrAssets/Store.h"
#include "xrCommon/xr_hash.h"
#include "xrCommon/xr_unordered_map.h"
#include "xrEngine/PictureSettings.h"
#include "xrEngine/Render.h"

#include <memory>
#include <span>

namespace xray::render
{
class dxRender_Visual;
namespace PS
{
class CPEDef;
class CPGDef;
} // namespace PS

struct ModelBase
{
    dxRender_Visual* visual{}; // none when it has no file
    ModelRest rest;
    // The instances in the game, and whoever keeps the model besides them.
    std::atomic<u32> users{};
    // Nothing is left of the rest. The game thread says so.
    std::atomic<bool> whole{};
    // It was kept past the end of a level, which took its textures. The game thread says so and asks for them again.
    std::atomic<bool> cold{};
    bool of_level{};
    size_t system{}, video{};
    // The game thread's: instances nobody has now.
    xr_vector<dxRender_Visual*> idle;
};

struct ModelTraits
{
    static std::atomic<u32>& users(ModelBase& base) { return base.users; }
    static size_t bytes(const ModelBase& base) { return base.system + base.video; }
    static void destroy(ModelBase* base);
};

class CModelPool
{
public:
    CModelPool() { m_settings.Remember(); }
    ~CModelPool();
    CModelPool(const CModelPool&) = delete;
    CModelPool& operator=(const CModelPool&) = delete;

    // From any thread: visuals nobody else knows of.
    static dxRender_Visual* Instance_Create(u32 type);
    static dxRender_Visual* Instance_Duplicate(dxRender_Visual* V);
    // A child inside a model that is being read, and the model of another file it draws far away; null without that file.
    static dxRender_Visual* LoadPart(pcstr name, IReader* data);
    static dxRender_Visual* LoadLod(pcstr name);

    // The game thread's. A model nobody announced is read here and now.
    dxRender_Visual* Create(pcstr name, std::span<const shared_str> motions = {});
    // From any thread (IRender::model_Announce).
    Assets::Ticket Announce(pcstr name, const Assets::Order& order, std::span<const shared_str> motions = {});

    dxRender_Visual* CreatePE(PS::CPEDef* source);
    dxRender_Visual* CreatePG(PS::CPGDef* source);
    void Delete(dxRender_Visual*& V, bool discard = false);
    void DeleteLater(dxRender_Visual*& V); // from any thread: goes with the next DeleteQueue
    void DeleteQueue();

    // The models the game's settings name stay for as long as its type does.
    void Prefetch();
    // Lets go of the instances nobody has, and of the unused models: the level's, or all of them.
    void ClearPool(bool complete);
    void OnFrame();
    void OnLevelLoad();
    void OnLevelUnload();
    // The game's content is another one: the models are looked for again.
    void ForgetNames();

    void dump();
    void report();
    size_t memory_usage();

private:
    struct Named
    {
        explicit Named(pcstr given, std::span<const shared_str> motions = {});

        xr_string name; // lower case, without an extension
        xr_string file; // empty when there is none
        shared_str key;
        xr_vector<shared_str> motions; // those the game adds
        bool of_level{};
    };
    class Coming;

    // What a name means here, from any thread. It is found out once for a level: the file system is asked up to three times
    // for it.
    std::shared_ptr<const Named> named(pcstr given, std::span<const shared_str> motions = {});

    static ModelBase* read(const Named& model);
    ModelBase* take(const Named& model);
    void drop_idle();
    void make_room(u32 keep_ms);
    void let_go(dxRender_Visual* V, bool discard);

    using Names = xr_unordered_map<xr_string, std::shared_ptr<const Named>, xr_string_hash, std::equal_to<>>;
    std::mutex m_names_lock;
    Names m_names; // of the models without motions of the game's
    xr_string m_names_level; // the folder of the level they are of

    Assets::Store<ModelBase, ModelTraits> m_bases;
    xr_vector<ModelBase*> m_kept;
    std::mutex m_asked_lock;
    xr_unordered_map<shared_str, Assets::Ticket, std::hash<shared_str>> m_asked;
    u32 m_room_made_ms{};
    // What the models' shaders were made for.
    PictureSettings m_settings;

    xr_vector<dxRender_Visual*> ModelsToDelete;
    // Deferred deletes arrive from the parallel graph-build tasks (a particle group
    // retiring a finished child from any render context); the queue needs its own guard,
    // and so does child effect creation from the same tasks.
    Lock ModelsToDeleteLock;
    Lock ParticleCreateLock;
};
} // namespace xray::render
