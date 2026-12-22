#pragma once

// refs
class ENGINE_API IGameObject;

//-----------------------------------------------------------------------------------------------------------
class ENGINE_API IGame_ObjectPool
{
    using ObjectVec = xr_vector<IGameObject*>;
    ObjectVec m_PrefetchObjects;

public:
    void prefetch();
    void clear();

    IGameObject* create(pcstr name);
    void destroy(IGameObject* O);

    IGame_ObjectPool();
    virtual ~IGame_ObjectPool();
};
//-----------------------------------------------------------------------------------------------------------
