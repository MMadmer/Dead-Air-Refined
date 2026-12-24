#pragma once

#include <ode/common.h>
#include <ode/contact.h>

struct SGameMtl;

// What ground that slows down - water, a bush, mud - does to a body that touches it.
class CPHContactBodyEffector
{
    dBodyID m_body;
    dContact m_contact;
    float m_recip_flotation;
    SGameMtl* m_material;

public:
    CPHContactBodyEffector(dBodyID body, const dContact& contact, SGameMtl* material);
    void Merge(SGameMtl* material);
    void Apply();
};

// The effectors of one pass of collision. A body keeps the ticket of its own: the place in the list and the number of the
// pass. A ticket of an earlier pass is void, so what a pass left on its bodies need not be taken back from them.
class CPHContactBodyEffectors
{
    xr_vector<CPHContactBodyEffector> m_list;
    u32 m_pass{};

    CPHContactBodyEffector* Find(dBodyID body);

public:
    void Add(dBodyID body, const dContact& contact, SGameMtl* material);
    void Apply(dBodyID body);
    void EndPass();
    void Release();
};
