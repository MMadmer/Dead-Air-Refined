#include "stdafx.h"
#include "IGame_Level.h"
#include "IGame_Persistent.h"
#include "IGame_ObjectPool.h"
#include "xr_object.h"
#include "xrAssets/Lane.h"

namespace
{
IGameObject* create_prefab_instance(pcstr name)
{
    CHECK_OR_EXIT(name && name[0], "Cannot create a game object without a prefab section name.");
    CHECK_OR_EXIT(pSettings, "Cannot create a game object before the settings are loaded.");

    const pcstr settingsName = pSettings->fname()[0] ? pSettings->fname() : "<memory>";
    CHECK_OR_EXIT(pSettings->section_exist(name),
        make_string("Cannot create game object: prefab section '%s' is missing from '%s'.", name, settingsName));
    CHECK_OR_EXIT(pSettings->line_exist(name, "class"),
        make_string(
            "Cannot create game object: prefab section '%s' has no 'class' entry in '%s'.", name, settingsName));

    const auto cls = pSettings->r_clsid(name, "class");
    auto* object = smart_cast<IGameObject*>(xrGame::CreateObject(cls));
    CHECK_OR_EXIT(object,
        make_string("Cannot create game object for prefab section '%s' of the class '%s'.", name,
            pSettings->r_string(name, "class")));
    return object;
}
}

IGame_ObjectPool::IGame_ObjectPool() {}
IGame_ObjectPool::~IGame_ObjectPool() { R_ASSERT(m_PrefetchObjects.empty()); }
void IGame_ObjectPool::prefetch()
{
    R_ASSERT(m_PrefetchObjects.empty());

    string256 section;
    // prefetch objects
    strconcat(sizeof(section), section, "prefetch_objects_", g_pGamePersistent->m_game_params.m_game_type);
    CInifile::Sect const& sect = pSettings->r_section(section);
    for (const auto& item : sect.Data)
    {
        if (pSettings->line_exist(item.first, "visual"))
            GEnv.Render->model_Announce(pSettings->r_string(item.first, "visual"), {Assets::Priority::Prefetch});
    }
    for (const auto& item : sect.Data)
    {
        auto* pObject = create_prefab_instance(item.first.c_str());
        pObject->Load(item.first.c_str());
        VERIFY2(pObject->cNameSect().c_str(), item.first.c_str());
        m_PrefetchObjects.push_back(pObject);
    }
}

void IGame_ObjectPool::clear()
{
    // Clear POOL
    for (auto& it : m_PrefetchObjects)
        xr_delete(it);
    m_PrefetchObjects.clear();
}

IGameObject* IGame_ObjectPool::create(pcstr name)
{
    auto* O = create_prefab_instance(name);
    O->cNameSect_set(name);
    O->Load(name);
    O->PostLoad(name); //--#SM+#--
    return O;
}

void IGame_ObjectPool::destroy(IGameObject* O) { xr_delete(O); }
