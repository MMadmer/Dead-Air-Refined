// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "Common/object_interfaces.h"
#include "xrCommon/xr_hash_map.h"
#include "xrCommon/xr_vector.h"
#include "xrCore/xrstring.h"

// The infos somebody knows, in the order they came: a save, the dialogs they open and a script's walk over them keep it.
class KnownInfos final : public ISerializable
{
public:
    // False: it is known already.
    bool Add(const shared_str& id);
    // False: it was not known.
    bool Remove(const shared_str& id);
    void Clear();

    [[nodiscard]] bool Has(const shared_str& id) const { return id && m_ids.contains(id); }
    // For a name a script gives: one nobody has written down yet is no info of anybody.
    [[nodiscard]] bool Has(pcstr id) const { return Has(shared_str::Known(id)); }

    [[nodiscard]] size_t Size() const { return m_order.size(); }
    [[nodiscard]] const shared_str& operator[](size_t place) const { return m_order[place]; }
    [[nodiscard]] auto begin() const { return m_order.begin(); }
    [[nodiscard]] auto end() const { return m_order.end(); }

    // Another number after every change: whoever depends on the infos looks again only when it differs.
    [[nodiscard]] u32 Revision() const { return m_revision; }

    void save(IWriter& stream) override;
    void load(IReader& stream) override;

private:
    xr_vector<shared_str> m_order;
    xr_flat_hash_set<shared_str> m_ids;
    u32 m_revision{};
};
