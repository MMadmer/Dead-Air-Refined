#pragma once
#include "Include/xrRender/FactoryPtr.h"
#include "xrCore/_vector3d.h"

class IGameObject;

// The marks an explosion leaves on the level around it.
class CWalmarkManager
{
    FactoryPtr<IWallMarkArray> m_wallmarks;
    IGameObject* m_owner{};
    float m_trace_dist{};
    float m_size{};
    u32 m_max_count{};

public:
    ~CWalmarkManager();
    void Load(IGameObject* owner);
    void PlaceWallmarks(const Fvector& pos);
};
