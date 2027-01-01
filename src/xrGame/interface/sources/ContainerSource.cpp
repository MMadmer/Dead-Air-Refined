// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "StdAfx.h"
#include "interface/sources/ContainerSource.h"
#include "interface/sources/ItemsSource.h"
#include "interface/sources/SourceData.h"
#include "interface/sources/Sources.h"

#include "interface/sources/InventoryToolsSource.h"
#include "item/Inventory.h"
#include "item/inventory_item.h"
#include "item/item_container.h"
#include "object/GameObject.h"
#include "object/Level.h"
#include "object/script_game_object.h"
#include "player/Actor.h"
#include "xrCore/Tuning.h"
#include "xrEngine/device.h"
#include "xrEngine/xr_object_list.h"
#include "xrInterface/Model/Container.h"
#include "xrInterface/Model/Inventory.h"
#include "xrScriptEngine/script_function.hpp"

#include <algorithm>
#include <utility>

namespace containers
{
namespace
{
constexpr pcstr refused = "";

struct ContainerWindow
{
    u32 written_every;
    void Read(const Tuning::Section& in) { in(written_every, "written_every"); }
};
const Tuning::Table<ContainerWindow> g_container_window{"engine_container_window"};

// A thing on its way into a container; it waits while another one leaves the place.
struct Putting
{
    u16 item{}, container{};
    u16 hung{ui::ItemView::NoObject}; // what the exchange takes off the belt for a while
    bool waits{};
    u32 since{}; // Device.dwTimeContinual
};
xr_vector<Putting> g_putting;

// What the hands show when the window closes.
enum class Use : u8
{
    None,
    Filled,
    Emptied
};

struct Session
{
    u16 id{ui::ItemView::NoObject};
    Use use{Use::None};
    bool stale{true};
    u32 written{}; // Device.dwTimeContinual
};
Session s;

CInventoryItem* thing_of(const u16 id)
{
    if (id == ui::ItemView::NoObject || !g_pGameLevel)
        return nullptr;
    IGameObject* const object = Level().Objects.net_Find(id);
    return object && !object->getDestroy() ? smart_cast<CInventoryItem*>(object) : nullptr;
}

// The container the window is open for, while the player has it.
CInventoryItem* opened()
{
    CInventoryItem* const container = thing_of(s.id);
    CActor* const actor = Actor();
    return container && actor && item_container::carrier_of(*container) == &actor->inventory() ? container : nullptr;
}

// The container, or the one it lies in, when that hangs on the belt.
CInventoryItem* hanging(CInventoryItem& container)
{
    CInventoryItem* outermost = &container;
    while (CInventoryItem* const outer = item_container::container_of(*outermost))
        outermost = outer;
    const CInventory* const inventory = outermost->m_pInventory;
    return inventory && inventory->InBelt(outermost) ? outermost : nullptr;
}

bool is_busy(const CInventoryItem& container)
{
    return std::ranges::contains(g_putting, container.object_id(), &Putting::container);
}

void expire()
{
    s.stale = true;
    ui::container().Expire();
    ui::inventory().Expire();
}

pcstr open(const u16 id)
{
    s = {.id = id};
    expire();
    return opened() ? nullptr : refused;
}

pcstr closed()
{
    CInventoryItem* const container = opened();
    const Use use = std::exchange(s, {}).use;
    if (use == Use::Filled && container)
        show_filled(*container);
    else if (use == Use::Emptied)
        show_emptied();
    expire();
    return nullptr;
}

pcstr put_in(const u16 id)
{
    CInventoryItem* const container = opened();
    CInventoryItem* const item = thing_of(id);
    if (!container || !item || !put(*container, *item))
        return refused;
    s.use = Use::Filled;
    sources::tell_deed(ui::Deed::ToBag);
    return nullptr;
}

pcstr take_from(const u16 id)
{
    const CInventoryItem* const container = opened();
    CInventoryItem* const item = thing_of(id);
    if (!container || !item || is_busy(*container) || item_container::container_of(*item) != container ||
        !item_container::take_out(*item))
        return refused;
    if (s.use == Use::None || item_container::contents(*container).size() == 1)
        s.use = Use::Emptied;
    sources::tell_deed(ui::Deed::ToBag);
    expire();
    return nullptr;
}

void write()
{
    settle();
    if (!s.stale && Device.dwTimeContinual - s.written < g_container_window->written_every)
        return;
    s.stale = false;
    s.written = Device.dwTimeContinual;

    ui::Container& model = ui::container();
    CInventoryItem* const container = opened();
    const item_container::Rules* const rules = container ? item_container::rules(container->m_section_id) : nullptr;
    if (!rules)
    {
        model.look.Set({});
        model.inside.Clear();
        model.fits.Clear();
        return;
    }

    xr_vector<ui::ItemView> inside, fits;
    for (CInventoryItem* const item : item_container::contents(*container))
        inside.push_back(item_view(*item));
    for (CInventoryItem* const item : Actor()->inventory().m_ruck.items())
    {
        if (!item->CanShow() || !item_container::fits(*rules, item->m_section_id))
            continue;
        ui::ItemView& view = fits.emplace_back(item_view(*item));
        view.refused = !takes(*container, *item);
    }
    for (xr_vector<ui::ItemView>* const things : {&inside, &fits})
    {
        sources::limit_stacks(*things);
        inventory_tools::sort_items(*things);
    }
    model.look.Set(item_view(*container));
    model.most.Set(rules->count);
    model.inside.Set(std::move(inside));
    model.fits.Set(std::move(fits));
}
} // namespace

bool takes(const CInventoryItem& container, const CInventoryItem& item)
{
    if (item_container::can_hold(container, item))
        return true;
    const item_container::Rules* const rules = item_container::rules(container.m_section_id);
    const TIItemContainer& inside = item_container::contents(container);
    return rules && rules->count == 1 && inside.size() == 1 && inside.front() != &item &&
        item_container::fits(*rules, item.m_section_id) && (fis_zero(rules->weight) || item.Weight() <= rules->weight);
}

bool put(CInventoryItem& container, CInventoryItem& item)
{
    if (is_busy(container) || !takes(container, item))
        return false;
    const bool waits = !item_container::can_hold(container, item);
    const CInventoryItem* const hung = waits ? hanging(container) : nullptr;
    if (!(waits ? item_container::take_out(*item_container::contents(container).front()) :
                  item_container::put_inside(container, item)))
        return false;
    g_putting.push_back({item.object_id(), container.object_id(), hung ? hung->object_id() : ui::ItemView::NoObject,
        waits, Device.dwTimeContinual});
    expire();
    return true;
}

void settle()
{
    if (g_putting.empty())
        return;
    xr_vector<Putting> left;
    for (Putting putting : g_putting)
    {
        CInventoryItem* const container = thing_of(putting.container);
        CInventoryItem* const item = thing_of(putting.item);
        if (!container || !item || Device.dwTimeContinual - putting.since > sources::g_item_windows->hand_patience)
            continue;
        if (item_container::container_of(*item) == container)
        {
            // Emptied for a moment, it has left the belt.
            if (CInventoryItem* const hung = thing_of(putting.hung); hung && hung->m_pInventory)
                hung->m_pInventory->Belt(hung);
            continue;
        }
        if (putting.waits && item_container::can_hold(*container, *item))
            putting.waits = !item_container::put_inside(*container, *item);
        left.push_back(putting);
    }
    g_putting = std::move(left);
    expire();
}

void show_filled(CInventoryItem& container)
{
    static CScriptFunction<void> filled("dead_air_x64_af_container.filled");
    if (filled.find())
        filled(container.object().lua_game_object());
}

void show_emptied()
{
    static CScriptFunction<void> emptied("dead_air_x64_af_container.emptied");
    if (emptied.find())
        emptied();
}
} // namespace containers

void sources::attach_container()
{
    ui::Container& model = ui::container();
    model.SetSource(containers::write);
    model.open.Set(containers::open);
    model.closed.Set(containers::closed);
    model.put.Set(containers::put_in);
    model.take.Set(containers::take_from);
}

void sources::detach_container()
{
    ui::Container& model = ui::container();
    model.SetSource({});
    model.open.Set({});
    model.closed.Set({});
    model.put.Set({});
    model.take.Set({});
    model.look.Set({});
    model.inside.Clear();
    model.fits.Clear();
    containers::g_putting.clear();
    containers::s = {};
}
