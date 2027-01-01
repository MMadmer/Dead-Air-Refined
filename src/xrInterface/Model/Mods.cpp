// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "pch.hpp"
#include "xrInterface/Model/Mods.h"

#include "xrInterface/Views/Services/ModSearch.h"
#include "xrCore/Platform/Program.h"
#include "xrCore/Tuning.h"
#include "xrCore/Text/CodePage.h"
#include "xrXms/xms_catalog.h"
#include "xrXms/xms_core.h"
#include "xrXms/xms_netmark.h"
#include "xrEngine/XR_IOConsole.h"
#include "xrLocalization/Languages.h"
#include "xrServices/ModCatalog.h"
#include "xrServices/ModRelease.h"
#include "xrServices/ModUpdateService.h"

#include <unordered_map>

static_assert(ui::ModPage::Links == XMS::LinkKinds);
static_assert(ui::ModReview::Shortest == ModCatalog::ReviewMinimum &&
    ui::ModReview::Longest == ModCatalog::ReviewMaximum &&
    ui::ModReview::LongestName == ModCatalog::ReviewNameMaximum);

namespace
{
using ModUpdateService::ModuleStatus;
using ModUpdateService::State;
using ui::ModAct;
using ui::ModSign;
using ui::ModTone;

xr_string mods_text(pcstr id) { return StringTable().translate(id).c_str(); }

// A text of the string table with its %s replaced by `value`: a mod's own text has no limit of length, which a
// formatting buffer has.
xr_string mods_with(pcstr id, const xr_string& value)
{
    xr_string text = mods_text(id);
    if (const size_t at = text.find("%s"); at != xr_string::npos)
        text.replace(at, 2, value);
    return text;
}

// What went no further, and what the player can do about it.
xr_string mods_advised(pcstr id, ModUpdateService::Failure failure)
{
    return mods_with(id, mods_text(ModUpdateService::Advice(failure)));
}

// The layout of a text breaks a line at a backslash with an n, as a string table carries it, and takes a real line feed
// for nothing at all.
xr_string mods_multiline(const xr_string& text)
{
    xr_string out;
    out.reserve(text.size());
    for (const char c : text)
    {
        if (c == '\n')
            out += "\\n";
        else if (c != '\r')
            out += c;
    }
    return out;
}

bool mods_in_flight(State state)
{
    return state == State::Queued || state == State::Preparing || state == State::Downloading;
}

// The language the game would take a text of; the words of the author himself are in that of the game.
xr_string mods_card_text(const ModRelease::Text& text)
{
    for (const xr_string& folder : Localization::order())
    {
        const auto it = std::ranges::find(text.translated, folder, &std::pair<xr_string, xr_string>::first);
        if (it != text.translated.end() && !it->second.empty())
            return Utf8ToPage(it->second);
        if (folder == Localization::native())
            break;
    }
    return Utf8ToPage(text.plain);
}

xr_vector<xr_string> mods_split_tags(const xr_string& text)
{
    xr_vector<xr_string> tags;
    const auto& vocabulary = ModRelease::TagVocabulary();
    std::string_view rest(text);
    while (!rest.empty())
    {
        const size_t comma = rest.find(',');
        xr_string tag(rest.substr(0, comma));
        rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 1);
        tag.erase(0, tag.find_first_not_of(" \t"));
        tag.erase(tag.find_last_not_of(" \t") + 1);
        xr_strlwr(tag);
        if (std::ranges::find(vocabulary, tag) != vocabulary.end() && std::ranges::find(tags, tag) == tags.end())
            tags.push_back(tag);
    }
    return tags;
}

// Of the game's own mods. Only the game gives it: an author's tags are those of the vocabulary, which has no such word.
constexpr pcstr OfficialTag = "official";

// A catalog that did not come is asked for again by itself, less and less often, ms.
constexpr u32 FirstPatience = 15'000;
constexpr u32 LongestPatience = 60'000;

struct ModsPace
{
    u32 looked_every;

    void Read(const Tuning::Section& in) { in(looked_every, "looked_every"); }
};
const Tuning::Table<ModsPace> g_mods_pace{"engine_mods_state"};

xr_string mods_tag_name(const xr_string& tag) { return mods_text(("st_mods_tag_" + tag).c_str()); }

// What an installed mod says of the games it is for: every game, the ordinary game, its own mode, a mode of the game,
// or several of them by name (`plain` read as the ordinary game).
xr_string mods_module_mode(const XMS::Module& module)
{
    if (module.mode == "*")
        return mods_text("st_mods_mode_any");
    xr_vector<xr_string> names;
    for (const XMS::ProvidedMode& p : module.provides_modes)
        names.push_back(p.title.empty() ? p.id : ui::ModText(p.title));
    for (const xr_string& id : module.modes)
        // a mode it brings is named once, by its title, above
        if (std::ranges::none_of(module.provides_modes, [&id](const XMS::ProvidedMode& p) { return p.id == id; }))
            names.push_back(id == XMS::PlainMode ? mods_text("st_mods_mode_plain") : id);
    if (names.empty())
        return mods_text("st_mods_mode_plain");
    if (names.size() == 1)
        return mods_with(module.provides_modes.empty() ? "st_mods_mode_existing" : "st_mods_mode_new", names[0]);
    xr_string joined;
    for (const xr_string& name : names)
        joined += (joined.empty() ? "" : ", ") + name;
    return mods_with("st_mods_mode_list", joined);
}

// MOD_CATALOG 6: plain | any | new <id> | mode <id> | modes <id>, <id>...; the title is the card's.
xr_string mods_card_mode(const ModRelease::Card& card)
{
    const xr_string title = mods_card_text(card.modeTitle);
    if (card.mode.starts_with("new "))
        return mods_with("st_mods_mode_new", title);
    if (card.mode.starts_with("mode "))
        return mods_with("st_mods_mode_existing", title);
    if (card.mode == "any")
        return mods_text("st_mods_mode_any");
    if (!card.mode.starts_with("modes "))
        return mods_text("st_mods_mode_plain");
    // the plain game has no title on the card: it is said in the game's own words, first
    bool plain = false;
    std::string_view rest = std::string_view(card.mode).substr(6);
    while (!rest.empty())
    {
        const size_t comma = rest.find(',');
        std::string_view word = rest.substr(0, comma);
        rest.remove_prefix(comma == std::string_view::npos ? rest.size() : comma + 1);
        word.remove_prefix(std::min(word.find_first_not_of(' '), word.size()));
        word = word.substr(0, word.find_last_not_of(' ') + 1);
        plain |= word == XMS::PlainMode;
    }
    xr_string names = plain ? mods_text("st_mods_mode_plain") : xr_string();
    if (!title.empty())
        names += (names.empty() ? "" : ", ") + title;
    return mods_with("st_mods_mode_list", names);
}

class ModsSource
{
public:
    explicit ModsSource(ui::Mods& model) : m_model(model) { Command(); }

    void Follow();

private:
    struct Item
    {
        xr_string id;
        const XMS::Module* module{}; // on the disk
        const ModCatalog::Entry* entry{}; // the catalog's, kept alive by m_catalog
        xr_string name, author, version, description, mode, tagsText;
        xr_vector<xr_string> tags;
        xr_string links[XMS::LinkKinds];
        bool network{};
        bool official{}; // the signed index names it among the game's own
        xr_string date;
        bool withdrawn{}; // installed from the browser, then taken out of it by its author: no update of it is accepted
        xr_string revoked; // why an installed mod without an entry was revoked
        std::u32string foldName; // ModSearch
        float score{};
    };

    struct Filter
    {
        xr_string query;
        xr_vector<xr_string> tags;
        ui::ModOrder order{ui::ModOrder::Load};
        xr_string chosen;
    };

    // What else may change without a word of the services.
    struct Switches
    {
        bool protection{}, latched{}, versions{}, checking{}, posting{};
        bool operator==(const Switches&) const = default;
    };

    void Command();
    void Gather();
    void AskAgain(bool news);
    void FromModule(Item& item, const XMS::Module& module);
    void FromCard(Item& item, const ModCatalog::Entry& entry) const;
    void Show();
    void ShowPage(const Item& item);
    void ShowReviews(const Item* item);
    void Say(ui::ModPage& page, const Item& item, const ModuleStatus* status, bool leaves, bool enabled) const;
    // What the player decided of it and the next start brings.
    [[nodiscard]] static bool Turns(const Item& item, bool enabled)
    {
        return item.module && item.module->switched_off == enabled;
    }
    xr_string Unfit(const XMS::Module& module) const;
    ModSign SignOf(const Item& item, const ModuleStatus* status, bool leaves, bool enabled) const;
    xr_string Picture(const Item& item) const;
    ui::ModOffer Offer(const Item& item) const;

    [[nodiscard]] Filter& Now() { return m_filters[m_model.browser]; }
    [[nodiscard]] const Item* Find(const xr_string& id) const;
    [[nodiscard]] const ModuleStatus* StatusOf(const Item& item) const;
    [[nodiscard]] Switches Asked() const;
    [[nodiscard]] bool EnabledNext(const xr_string& id);
    [[nodiscard]] bool Leaves(const Item& item); // removed by the next start

    // Whatever is asked next is worked out anew.
    void Dirty()
    {
        m_dirty = true;
        m_model.Expire();
    }
    void DirtyList()
    {
        m_gather = true;
        Dirty();
    }

    ui::Mods& m_model;
    Filter m_filters[2]{{}, {.order = ui::ModOrder::Relevance}}; // of the installed and of the browser
    xr_vector<Item> m_items;
    std::shared_ptr<const ModCatalog::Snapshot> m_catalog;
    std::shared_ptr<const ModCatalog::Reviews> m_reviews;
    ModUpdateService::Snapshot m_snapshot;
    Switches m_switches;
    std::unordered_map<std::string, xr_string> m_pictures; // of the installed, once they were in sight
    std::unordered_map<std::string, bool> m_enabled, m_leaves; // as the disk says, while nothing changed it
    xr_string m_reviewed; // the one whose reviews were asked for
    u32 m_asked{};
    u32 m_again{}, m_patience{FirstPatience}; // when the catalog that did not come is asked for again, the wait after that
    bool m_dirty{true}, m_gather{true};
    bool m_follows_news{true}; // until the player chooses, the page of the installed is that of the first with news
};

const ModsSource::Item* ModsSource::Find(const xr_string& id) const
{
    const auto it = std::ranges::find(m_items, id, &Item::id);
    return it != m_items.end() ? &*it : nullptr;
}

const ModuleStatus* ModsSource::StatusOf(const Item& item) const
{
    if (item.module)
    {
        const size_t index = static_cast<size_t>(item.module - XMS::Modules().data());
        return index < m_snapshot.modules.size() ? &m_snapshot.modules[index] : nullptr;
    }
    const auto it = std::ranges::find(m_snapshot.installs, item.id, &ModuleStatus::id);
    return it != m_snapshot.installs.end() ? &*it : nullptr;
}

ModsSource::Switches ModsSource::Asked() const
{
    const ModCatalog::PostState post = ModCatalog::GetPostStatus().state;
    return {XMS::Catalog::ProtectedMode() || XMS::Catalog::ProtectionLatched(), XMS::Catalog::ProtectionLatched(),
        ModUpdateService::AnyGameVersion(), ModCatalog::VirusTotalBusy(m_filters[m_model.browser].chosen.c_str()),
        post == ModCatalog::PostState::Identity || post == ModCatalog::PostState::Working ||
            post == ModCatalog::PostState::Sending};
}

bool ModsSource::EnabledNext(const xr_string& id)
{
    const auto [it, fresh] = m_enabled.try_emplace(id.c_str(), true);
    if (fresh)
        it->second = XMS::ModuleEnabledNextStart(id.c_str());
    return it->second;
}

bool ModsSource::Leaves(const Item& item)
{
    if (!item.module)
        return false;
    const auto [it, fresh] = m_leaves.try_emplace(item.id.c_str());
    if (fresh)
        it->second = XMS::StagedAction(item.id.c_str()) == "remove";
    return it->second;
}

xr_string ModsSource::Picture(const Item& item) const
{
    if (item.module)
        if (const auto it = m_pictures.find(item.id.c_str()); it != m_pictures.end() && !it->second.empty())
            return it->second;
    return item.entry ? item.entry->thumbnailTexture : xr_string();
}

// ---- the list ---------------------------------------------------------------------------------------

void ModsSource::FromModule(Item& item, const XMS::Module& module)
{
    item.id = module.id;
    item.module = &module;
    // another author's mod under a listed id is not the catalog's: no card, rating or reviews
    item.entry = XMS::Catalog::IsCatalogModule(module) ? m_catalog->Find(module.id) : nullptr;
    item.name = ui::ModText(module.name);
    item.author = ui::ModText(module.author);
    item.description = mods_multiline(ui::ModText(module.description));
    item.version = module.version;
    item.tags = mods_split_tags(module.tags);
    std::ranges::copy(module.links, item.links);
    // of the files on the disk, whatever a card says
    item.network = XMS::NetMark::ModuleUsesNetwork(module);
    item.mode = mods_module_mode(module);
    item.date = item.entry ? item.entry->listed : xr_string();
    // no card any more, but its id is still bound to its key: a revocation reaches it all the same
    if (XMS::Catalog::Withdrawn(module))
    {
        item.withdrawn = XMS::Catalog::InstalledFromBrowser(module.id.c_str());
        item.revoked = Utf8ToPage(XMS::Catalog::RevocationReason(module));
    }
}

void ModsSource::FromCard(Item& item, const ModCatalog::Entry& entry) const
{
    const ModRelease::Card& card = entry.release.card;
    item.id = entry.id;
    item.entry = &entry;
    item.name = mods_card_text(card.name);
    item.author = mods_card_text(card.author);
    item.description = mods_multiline(mods_card_text(card.description));
    item.version = entry.release.version;
    item.tags = card.tags;
    std::ranges::copy(card.links, item.links);
    // a card of before the links names one page, AP-PRO's or ModDB's
    for (const XMS::LinkKind kind : {XMS::LinkKind::ApPro, XMS::LinkKind::ModDb})
        if (item.links[size_t(kind)].empty() && XMS::ValidLink(kind, card.website.c_str()))
            item.links[size_t(kind)] = card.website;
    if (XMS::ValidGithubRepo(entry.github.c_str()))
        item.links[size_t(XMS::LinkKind::GitHub)] = "https://github.com/" + entry.github;
    item.network = card.network;
    item.official = entry.official;
    item.mode = mods_card_mode(card);
    item.date = entry.listed;
}

void ModsSource::Gather()
{
    m_gather = false;
    m_items.clear();
    if (m_model.browser)
    {
        for (const ModCatalog::Entry& entry : m_catalog->entries)
        {
            // what cannot be installed from the browser is not offered by it
            if (!entry.hasCard || !entry.revoked.empty())
                continue;
            Item& item = m_items.emplace_back();
            FromCard(item, entry);
            if (const XMS::Module* module = XMS::FindModule(entry.id.c_str());
                module && XMS::Catalog::IsCatalogModule(*module))
                item.module = module;
        }
    }
    else
    {
        for (const XMS::Module& module : XMS::Modules())
            FromModule(m_items.emplace_back(), module);
        // what the browser is installing is the player's too, before it is on the disk
        for (const ModuleStatus& install : m_snapshot.installs)
            if (const ModCatalog::Entry* entry = m_catalog->Find(install.id);
                entry && !XMS::FindModule(install.id.c_str()))
                FromCard(m_items.emplace_back(), *entry);
    }

    // of what is on the disk, its files are the proof
    for (Item& item : m_items)
        if (const ModuleStatus* status = StatusOf(item); item.official || (status && status->official))
            item.tags.insert(item.tags.begin(), OfficialTag);

    const Filter& filter = Now();
    xr_vector<ui::ModTag> tags;
    const auto offer = [&](const xr_string& tag)
    {
        tags.push_back({tag, mods_tag_name(tag), std::ranges::find(filter.tags, tag) != filter.tags.end(),
            std::ranges::any_of(m_items, [&tag](const Item& item) {
                return std::ranges::find(item.tags, tag) != item.tags.end();
            })});
    };
    offer(OfficialTag);
    std::ranges::for_each(ModRelease::TagVocabulary(), offer);
    m_model.tags.Set(std::move(tags));

    // the folded text outlives the words that point into it
    const std::u32string folded = ModSearch::Fold(filter.query);
    xr_vector<std::u32string> query;
    for (const std::u32string_view word : ModSearch::Words(folded))
        query.emplace_back(word);
    std::erase_if(m_items, [&](Item& item)
    {
        if (!std::ranges::all_of(filter.tags,
                [&item](const xr_string& tag) { return std::ranges::find(item.tags, tag) != item.tags.end(); }))
            return true;
        for (const xr_string& tag : item.tags)
            item.tagsText += (item.tagsText.empty() ? "" : ", ") + mods_tag_name(tag);
        item.foldName = ModSearch::Fold(item.name);
        if (query.empty())
            return false;
        item.score = ModSearch::Score(query,
            {item.foldName, ModSearch::Fold(item.author), ModSearch::Fold(item.tagsText),
                ModSearch::Fold(item.description)});
        return item.score <= 0.f;
    });
    m_model.filtered = !query.empty() || !filter.tags.empty();

    if (filter.order == ui::ModOrder::Load)
        return;
    const auto rating = [](const Item& item) { return item.entry ? item.entry->rating : ModCatalog::Rating{}; };
    std::ranges::stable_sort(m_items, [&](const Item& a, const Item& b)
    {
        if (filter.order == ui::ModOrder::Relevance && a.score != b.score)
            return a.score > b.score;
        if (filter.order == ui::ModOrder::Relevance || filter.order == ui::ModOrder::Rating)
        {
            const ModCatalog::Rating of_a = rating(a), of_b = rating(b);
            if (of_a.average100 != of_b.average100)
                return of_a.average100 > of_b.average100;
            if (of_a.count != of_b.count)
                return of_a.count > of_b.count;
        }
        if (filter.order == ui::ModOrder::Newest && a.date != b.date)
            return a.date > b.date;
        return a.foldName < b.foldName;
    });
}

// Why a mod that is not switched off by the player does not work, when it is about another mod.
xr_string ModsSource::Unfit(const XMS::Module& module) const
{
    if (!module.disabled || module.switched_off)
        return {};
    const auto name = [](const xr_string& id)
    {
        const XMS::Module* other = XMS::FindModule(id.c_str());
        return other ? ui::ModText(other->name) : id;
    };
    for (const xr_string& id : module.requires_ids)
        if (const XMS::Module* other = XMS::FindModule(id.c_str()); !other || other->disabled)
            return mods_with("st_services_mod_requires", name(id));
    for (const xr_string& id : module.conflict_ids)
        if (const XMS::Module* other = XMS::FindModule(id.c_str()); other && !other->disabled)
            return mods_with("st_services_mod_conflicts", name(id));
    return {};
}

ModSign ModsSource::SignOf(const Item& item, const ModuleStatus* status, bool leaves, bool enabled) const
{
    const State state = status ? status->state : State::NoSource;
    if (leaves)
        return ModSign::Removal;
    if (state == State::Available)
        return ModSign::Update;
    if (mods_in_flight(state))
        return ModSign::Loading;
    if (state == State::Staged)
        return ModSign::Restart;
    if (state == State::Failed)
        return ModSign::Failed;
    // an update refused because the author withdrew the mod is no fault: the page says why
    if (state == State::Refused && !item.withdrawn)
        return ModSign::Refused;
    if (Turns(item, enabled))
        return ModSign::Restart;
    if (item.module && !Unfit(*item.module).empty())
        return ModSign::Unfit;
    if (item.module && item.module->disabled && item.module->switched_off)
        return ModSign::Off;
    if (item.entry ? !item.entry->revoked.empty() || item.entry->vt.verdict == ModCatalog::Verdict::Block :
                     !item.revoked.empty())
        return ModSign::Blocked;
    if (m_model.browser && item.module)
        return ModSign::Installed;
    if (item.module && item.module->disabled)
        return ModSign::Off;
    return item.official || (status && status->official) ? ModSign::Official : ModSign::None;
}

void ModsSource::Show()
{
    m_dirty = false;
    m_model.protection = m_switches.protection;
    m_model.protection_locked = m_switches.latched && XMS::Catalog::CatalogModuleEnabled();
    m_model.any_version = m_switches.versions;
    m_model.query = Now().query;
    m_model.order = Now().order;
    m_model.restart = m_snapshot.restartPrompt;
    m_model.updates = static_cast<u32>(std::ranges::count(m_snapshot.modules, State::Available, &ModuleStatus::state));
    switch (m_catalog->status)
    {
    case ModCatalog::Status::Ready: m_model.catalog = ui::CatalogState::Ready; break;
    case ModCatalog::Status::Offline:
        m_model.catalog = m_catalog->entries.empty() ? ui::CatalogState::Missing : ui::CatalogState::Stored;
        break;
    case ModCatalog::Status::Failed: m_model.catalog = ui::CatalogState::Missing; break;
    // the copy of the last time is shown while the catalog is on its way
    default: m_model.catalog = m_catalog->entries.empty() ? ui::CatalogState::Loading : ui::CatalogState::Ready; break;
    }
    m_model.trouble = m_catalog->trouble == ModCatalog::Trouble::None ? xr_string() :
                                                                        mods_text(ModCatalog::Advice(m_catalog->trouble));

    xr_vector<ui::ModView> rows;
    rows.reserve(m_items.size());
    const Item* news = nullptr;
    for (const Item& item : m_items)
    {
        const ModuleStatus* status = StatusOf(item);
        const bool leaves = Leaves(item);
        const bool enabled = !item.module || EnabledNext(item.id);
        ui::ModView& row = rows.emplace_back();
        row.id = item.id;
        row.name = item.name;
        row.author = item.author;
        row.picture = Picture(item);
        row.tags = item.tagsText;
        row.sign = SignOf(item, status, leaves, enabled);
        row.installed = item.module != nullptr;
        row.works = !item.module || !item.module->disabled;
        row.enabled = enabled;
        row.switches = item.module && !leaves;
        row.loading = row.sign == ModSign::Loading;
        row.percent = row.loading ? ui::DownloadView(status->downloadedBytes, status->totalBytes).percent : 0;
        row.rating = item.entry && item.entry->rating.count ? item.entry->rating.average100 : 0;
        if (!news && (row.sign == ModSign::Update || row.sign == ModSign::Loading))
            news = &item;
    }
    m_model.mods.Set(std::move(rows));

    if (m_follows_news && news && !m_model.browser)
    {
        m_follows_news = false;
        Now().chosen = news->id;
    }
    const Item* chosen = Find(Now().chosen);
    if (!chosen && !m_items.empty())
        chosen = &m_items.front();
    if (chosen)
    {
        Now().chosen = chosen->id;
        ShowPage(*chosen);
    }
    else
        m_model.page = ui::ModPage();
    ShowReviews(chosen);
}

// ---- the page ---------------------------------------------------------------------------------------

// The line about the state of a mod.
void ModsSource::Say(ui::ModPage& page, const Item& item, const ModuleStatus* status, bool leaves, bool enabled) const
{
    const State state = status ? status->state : State::NoSource;
    const auto say = [&page](xr_string text, ModTone tone = ModTone::Quiet)
    {
        page.status = std::move(text);
        page.tone = tone;
    };
    switch (state)
    {
    case State::NoSource:
        say(mods_text(item.module ? "st_mods_status_no_source" : "st_mods_status_not_installed"));
        break;
    case State::Unchecked:
    case State::Checking: say(mods_text("st_mods_status_checking")); break;
    case State::Current: say(mods_text("st_mods_status_current"), ModTone::Good); break;
    case State::NoRelease: say(mods_text("st_mods_status_no_release")); break;
    case State::Available:
    {
        const xr_string size = ui::SizeText(status->totalBytes);
        // taken although it asks for a newer game: the player's word, and the risk said
        if (!status->requiresGame.empty())
            say(StringTable().Format("st_mods_status_available_other", status->version.c_str(), size.c_str(),
                    status->requiresGame.c_str()), ModTone::Warn);
        else
            say(StringTable().Format(status->reissue ? "st_mods_status_reissue" : "st_mods_status_available",
                    status->version.c_str(), size.c_str()), ModTone::News);
        break;
    }
    case State::Blocked:
        say(status->requiresGame.empty() ? mods_text("st_mods_status_blocked_schema") :
                                           StringTable().Format("st_mods_status_blocked", status->version.c_str(),
                                               status->requiresGame.c_str()), ModTone::Bad);
        break;
    case State::Refused: say(mods_advised("st_mods_status_refused", status->failure), ModTone::Bad); break;
    case State::CheckFailed: say(mods_text("st_mods_status_check_failed"), ModTone::Bad); break;
    case State::Queued: say(mods_text("st_mods_status_queued"), ModTone::News); break;
    case State::Preparing:
    case State::Downloading:
        say(StringTable().Format(state == State::Preparing ? "st_mods_status_preparing" : "st_mods_status_downloading",
                ui::SizeText(status->downloadedBytes).c_str(), ui::SizeText(status->totalBytes).c_str()),
            ModTone::News);
        break;
    case State::Staged:
        say(StringTable().Format(item.module ? "st_mods_status_staged" : "st_mods_status_install_staged",
                status->version.c_str()),
            ModTone::News);
        break;
    case State::Failed: say(mods_advised("st_mods_status_failed", status->failure), ModTone::Bad); break;
    }
    // installed by hand and not byte for byte a release of the browser: "up to date" would claim too much
    if (item.module && status && status->handModified && state == State::Current)
        say(mods_text("st_mods_status_local_modified"), ModTone::Warn);
    // what an update would say matters no more; one already on its way still does
    if (item.withdrawn && !mods_in_flight(state) && state != State::Staged)
        say(mods_text("st_mods_status_author_withdrawn"), ModTone::Warn);
    if (leaves)
        say(mods_text("st_mods_status_removal"), ModTone::Bad);
    else if (item.module)
    {
        if (Turns(item, enabled))
            say(mods_text(enabled ? "st_mods_status_enable_next" : "st_mods_status_disable_next"), ModTone::News);
        else if (xr_string unfit = Unfit(*item.module); !unfit.empty())
            say(std::move(unfit), ModTone::Warn);
        else if (item.module->disabled)
            page.status = mods_text("st_mods_status_disabled") + ". " + page.status;
    }
    // a revocation outranks everything the line could say, a withdrawn mod's too
    if (const xr_string& revoked = item.entry ? item.entry->revoked : item.revoked; !revoked.empty())
        say(StringTable().Format("st_mods_status_withdrawn", revoked.c_str()), ModTone::Bad);
}

void ModsSource::ShowPage(const Item& item)
{
    const ModuleStatus* status = StatusOf(item);
    const State state = status ? status->state : State::NoSource;
    const bool leaves = Leaves(item);
    const bool flies = mods_in_flight(state);

    ui::ModPage page;
    page.id = item.id;
    page.name = item.name;
    page.author = item.author;
    page.version = item.version;
    page.mode = item.mode;
    page.tags = item.tagsText;
    page.description = item.description;
    page.picture = Picture(item);
    page.installed = item.module != nullptr;
    page.enabled = !item.module || EnabledNext(item.id);
    page.switches = item.module && !leaves;
    page.removes = item.module && !leaves && !flies;
    page.sign = SignOf(item, status, leaves, page.enabled);
    page.network = item.network;
    std::ranges::copy(item.links, page.links);
    if (item.module && !leaves &&
        (state == State::Available || state == State::Staged || flies || state == State::Failed))
        page.news = status->version;

    Say(page, item, status, leaves, page.enabled);
    page.loading = flies;
    if (flies)
        page.load = {status->downloadedBytes, status->totalBytes};

    if (item.entry)
    {
        const ModCatalog::VirusTotal& vt = item.entry->vt;
        page.listed = true;
        page.rating = item.entry->rating.average100;
        page.votes = item.entry->rating.count;
        page.checking = m_switches.checking;
        const auto judge = [&page](xr_string text, ModTone tone = ModTone::Quiet)
        {
            page.verdict = std::move(text);
            page.shield = tone;
        };
        if (page.checking)
            judge(mods_text("st_mods_vt_checking"));
        else if (vt.verdict == ModCatalog::Verdict::Clean)
            judge(StringTable().Format(vt.live ? "st_mods_vt_clean_live" : "st_mods_vt_clean", vt.date.c_str()),
                ModTone::Good);
        else if (vt.verdict == ModCatalog::Verdict::Warn)
            judge(StringTable().Format("st_mods_vt_warn", vt.flaggedBy.c_str()), ModTone::Warn);
        else if (vt.verdict == ModCatalog::Verdict::Block)
            judge(StringTable().Format("st_mods_vt_block", vt.flaggedBy.c_str()), ModTone::Bad);
        else
            judge(mods_text(vt.unknown ? "st_mods_vt_unseen" : "st_mods_vt_unknown"));
        page.reviewable = item.module && m_catalog->reviewsWritable && !m_switches.posting;
    }

    const auto act = [&page](ModAct what, bool ready = true)
    {
        page.act = what;
        page.ready = ready;
    };
    if (leaves)
        act(ModAct::Keep);
    else if (flies)
        act(ModAct::Stop);
    else if (item.module)
        act(state == State::Failed ? ModAct::Retry : ModAct::Update,
            state == State::Available || state == State::Failed);
    else if (state != State::Staged)
    {
        const bool blocked =
            item.entry && (item.entry->vt.verdict == ModCatalog::Verdict::Block || !item.entry->revoked.empty());
        const bool again = state == State::Failed || state == State::Refused;
        // an installation stopped by the version of the game is asked again once the player takes other versions
        const bool version_only = state == State::Blocked && !status->requiresGame.empty() && m_switches.versions;
        act(again ? ModAct::Retry : ModAct::Install, !blocked && (!status || again || version_only));
    }
    m_model.page = page;
}

void ModsSource::ShowReviews(const Item* item)
{
    m_reviews.reset();
    xr_vector<ui::ReviewView> rows;
    pcstr note = "";
    if (!item || !item->entry)
        m_reviewed.clear();
    else
    {
        if (m_reviewed != item->id)
        {
            m_reviewed = item->id;
            ModCatalog::WantReviews(item->id.c_str());
        }
        m_reviews = ModCatalog::GetReviews(item->id.c_str());
        const ModCatalog::Status status = m_reviews ? m_reviews->status : ModCatalog::Status::Idle;
        if (status == ModCatalog::Status::Idle || status == ModCatalog::Status::Loading)
            note = "st_mods_reviews_loading";
        else if (status != ModCatalog::Status::Ready)
            note = "st_mods_reviews_failed";
        else if (m_reviews->list.empty())
            note = "st_mods_reviews_none";
        else
            for (const ModCatalog::Review& review : m_reviews->list)
            {
                const xr_string name = review.name.empty() ?
                    StringTable().Format("st_mods_review_anonymous", review.keyId.substr(0, 6).c_str()) :
                    Utf8ToPage(review.name);
                rows.push_back({rows.size(), review.stars,
                    StringTable().Format("st_mods_review_head", name.c_str(), review.version.c_str(),
                        review.date.c_str()),
                    mods_multiline(Utf8ToPage(review.text))});
            }
    }
    m_model.reviews.Set(std::move(rows));
    m_model.reviews_note = *note ? mods_text(note) : xr_string();
}

ui::ModOffer ModsSource::Offer(const Item& item) const
{
    const ModuleStatus* status = item.module ? StatusOf(item) : nullptr;
    ui::ModOffer offer{item.id, item.name, Picture(item), status ? status->version : item.version,
        status ? status->totalBytes : item.entry ? item.entry->release.PackageBytes() : 0,
        // the release an update brings is the card's: what it says of the network is what comes
        item.entry ? item.entry->release.card.network : item.network};
    if (item.entry && item.entry->vt.verdict == ModCatalog::Verdict::Warn)
        offer.doubt = StringTable().Format("st_mods_vt_warn", item.entry->vt.flaggedBy.c_str());
    return offer;
}

// ---- the source and the commands --------------------------------------------------------------------

// While the browser is looked at, a catalog that did not come is asked for again, and nothing on the screen changes until it
// is here. `news`: the services have just said how the last attempt ended.
void ModsSource::AskAgain(const bool news)
{
    using ModCatalog::Status;
    const ModCatalog::Snapshot& catalog = *m_catalog;
    const u32 now = Device.dwTimeContinual;
    if (catalog.status == Status::Ready)
        m_patience = FirstPatience;
    if (catalog.status != Status::Offline && catalog.status != Status::Failed)
        return;
    if (news)
    {
        m_again = now + m_patience;
        m_patience = std::min(m_patience * 2, LongestPatience);
    }
    // a game too old for the catalog stays too old
    else if (m_model.browser && catalog.trouble != ModCatalog::Trouble::Outdated && static_cast<s32>(now - m_again) >= 0)
    {
        m_again = now + LongestPatience;
        ModCatalog::Refresh(true);
    }
}

void ModsSource::Follow()
{
    // the services work by themselves
    const u32 now = Device.dwTimeContinual;
    if (!m_dirty && now - m_asked < g_mods_pace->looked_every)
        return;
    m_asked = now;

    ModUpdateService::Snapshot snapshot = ModUpdateService::GetSnapshot();
    std::shared_ptr<const ModCatalog::Snapshot> catalog = ModCatalog::Current();
    const Switches switches = Asked();
    const bool other_catalog = !m_catalog || catalog->generation != m_catalog->generation;
    const bool other_installs =
        !std::ranges::equal(snapshot.installs, m_snapshot.installs, {}, &ModuleStatus::id, &ModuleStatus::id);
    const bool other_officials =
        !std::ranges::equal(snapshot.modules, m_snapshot.modules, {}, &ModuleStatus::official, &ModuleStatus::official);
    const bool other_reviews = !m_reviewed.empty() && ModCatalog::GetReviews(m_reviewed.c_str()) != m_reviews;
    if (!m_dirty && !other_catalog && !other_reviews && switches == m_switches &&
        snapshot.modules == m_snapshot.modules && snapshot.installs == m_snapshot.installs &&
        snapshot.restartPrompt == m_snapshot.restartPrompt)
    {
        AskAgain(false);
        return;
    }
    m_gather |= other_catalog || other_installs || other_officials;
    if (m_dirty ||
        !std::ranges::equal(snapshot.modules, m_snapshot.modules, {}, &ModuleStatus::state, &ModuleStatus::state))
        m_leaves.clear();
    m_catalog = std::move(catalog);
    m_snapshot = std::move(snapshot);
    m_switches = switches;
    if (m_gather)
        Gather();
    Show();
    AskAgain(other_catalog);
}

void ModsSource::Command()
{
    m_model.open.Set([this]() -> pcstr
    {
        ModUpdateService::StartCheck();
        m_follows_news = true;
        m_enabled.clear();
        DirtyList();
        return nullptr;
    });
    m_model.browse.Set([this](bool browser) -> pcstr
    {
        m_model.browser = browser;
        // the catalog loads when the browser is first looked at, and again while it did not come; the cached copy shows meanwhile
        if (const ModCatalog::Status status = ModCatalog::Current()->status; browser && status != ModCatalog::Status::Ready)
            ModCatalog::Refresh(status == ModCatalog::Status::Offline);
        DirtyList();
        return nullptr;
    });
    m_model.refresh.Set([this]() -> pcstr
    {
        ModCatalog::Refresh();
        Dirty();
        return nullptr;
    });
    m_model.search.Set([this](const xr_string& words) -> pcstr
    {
        if (Now().query == words)
            return nullptr;
        Now().query = words;
        DirtyList();
        return nullptr;
    });
    m_model.sort.Set([this](ui::ModOrder order) -> pcstr
    {
        Now().order = order;
        DirtyList();
        return nullptr;
    });
    m_model.tag.Set([this](const xr_string& tag) -> pcstr
    {
        if (!std::erase(Now().tags, tag))
            Now().tags.push_back(tag);
        DirtyList();
        return nullptr;
    });
    m_model.untag.Set([this]() -> pcstr
    {
        Now().tags.clear();
        DirtyList();
        return nullptr;
    });
    m_model.choose.Set([this](const xr_string& id) -> pcstr
    {
        m_follows_news = false;
        if (Now().chosen == id)
            return nullptr;
        Now().chosen = id;
        Dirty();
        return nullptr;
    });
    m_model.look.Set([this](const xr_string& id) -> pcstr
    {
        const Item* item = Find(id);
        if (!item || !Picture(*item).empty())
            return nullptr;
        if (item->module)
            if (const auto [it, fresh] = m_pictures.try_emplace(id.c_str()); fresh)
            {
                it->second = ModCatalog::InstalledThumbnail(*item->module);
                if (!it->second.empty())
                {
                    Dirty();
                    return nullptr;
                }
            }
        if (item->entry)
            ModCatalog::WantThumbnail(id.c_str());
        return nullptr;
    });

    m_model.install.Set([this](const xr_string& id) -> pcstr
    {
        const ModUpdateService::Failure refusal = ModUpdateService::StartInstall(id.c_str());
        Dirty();
        return refusal == ModUpdateService::Failure::None ? nullptr : ModUpdateService::Advice(refusal);
    });
    m_model.update.Set([this](const xr_string& id) -> pcstr
    {
        ModUpdateService::StartUpdate(id.c_str());
        Dirty();
        return nullptr;
    });
    m_model.update_all.Set([this]() -> pcstr
    {
        ModUpdateService::StartUpdateAll();
        Dirty();
        return nullptr;
    });
    m_model.stop.Set([this](const xr_string& id) -> pcstr
    {
        ModUpdateService::StopDownload(id.c_str());
        Dirty();
        return nullptr;
    });
    m_model.keep.Set([this](const xr_string& id) -> pcstr
    {
        ModUpdateService::CancelRemoval(id.c_str());
        Dirty();
        return nullptr;
    });
    m_model.remove.Set([this](const xr_string& id) -> pcstr
    {
        xr_string error;
        if (!ModUpdateService::StageRemoval(id.c_str(), error))
            Msg("! [mods] %s cannot be removed: %s", id.c_str(), error.c_str());
        Dirty();
        return nullptr;
    });
    m_model.enable.Set([this](const xr_string& id, bool on) -> pcstr
    {
        xr_string error;
        if (!XMS::SetModuleEnabled(id.c_str(), on, error))
            Msg("! [mods] %s could not be switched: %s", id.c_str(), error.c_str());
        m_enabled.clear();
        Dirty();
        return nullptr;
    });

    m_model.protect.Set([this](bool on) -> pcstr
    {
        xr_string error;
        if (!XMS::Catalog::SetProtectionLatched(on, error))
            Msg("! [mods] protected mode not switched: %s", error.c_str());
        Dirty();
        return nullptr;
    });
    m_model.take_any_version.Set([this](bool on) -> pcstr
    {
        ModUpdateService::SetAnyGameVersion(on);
        Console->Execute("cfg_save");
        Dirty();
        return nullptr;
    });
    // A link opens as a page of its own service or not at all.
    m_model.follow_link.Set([this](const xr_string& id, size_t kind) -> pcstr
    {
        const Item* item = Find(id);
        if (item && kind < XMS::LinkKinds && XMS::ValidLink(XMS::LinkKind(kind), item->links[kind].c_str()))
            Platform::open_address(item->links[kind].c_str());
        return nullptr;
    });
    m_model.check.Set([this](const xr_string& id) -> pcstr
    {
        ModCatalog::CheckVirusTotal(id.c_str());
        Dirty();
        return nullptr;
    });
    m_model.report.Set([](const xr_string& id) -> pcstr
    {
        ModCatalog::OpenVirusTotalReport(id.c_str());
        return nullptr;
    });
    m_model.set_key.Set([](const xr_string& key) -> pcstr
    {
        const ModCatalog::KeyKept kept = ModCatalog::SetVirusTotalKey(key.c_str());
        return kept == ModCatalog::KeyKept::Yes  ? nullptr :
            kept == ModCatalog::KeyKept::Malformed ? "st_mods_vt_key_malformed" :
                                                     "st_mods_vt_key_not_stored";
    });
    m_model.has_key.Set([] { return ModCatalog::HasVirusTotalKey(); });
    m_model.start_again.Set([]() -> pcstr
    {
        if (ModUpdateService::RestartGame())
            Console->Execute("quit");
        else
            Msg("! [mods] could not restart the game - the updates are applied by the next start");
        return nullptr;
    });
    m_model.start_later.Set([this]() -> pcstr
    {
        ModUpdateService::AcknowledgeRestartPrompt();
        Dirty();
        return nullptr;
    });
    m_model.offer.Set([this](const xr_string& id)
    {
        const Item* item = Find(id);
        return item ? Offer(*item) : ui::ModOffer();
    });
    m_model.offers.Set([this]
    {
        xr_vector<ui::ModOffer> offers;
        if (!m_catalog)
            return offers;
        for (const XMS::Module& module : XMS::Modules())
        {
            Item item;
            FromModule(item, module);
            if (const ModuleStatus* status = StatusOf(item); status && status->state == State::Available)
                offers.push_back(Offer(item));
        }
        return offers;
    });
}
} // namespace

xr_string ui::ModText(const xr_string& text)
{
    // A manifest is UTF-8 unless somebody wrote it by hand in the game's own page, and then it is what the letters
    // want.
    xr_string shown;
    return StringTable().TranslateIfId(text, shown) ? shown : Utf8ToPage(text);
}

ui::Mods& ui::mods()
{
    static Mods model;
    static ModsSource source(model);
    static const bool ready = (model.SetSource([] { source.Follow(); }), true);
    (void)ready;
    return model;
}

// ---- a review ---------------------------------------------------------------------------------------

namespace
{
void follow_review()
{
    ui::ModReview& model = ui::mod_review();
    if (!model.busy)
        return;
    const ModCatalog::PostStatus status = ModCatalog::GetPostStatus();
    if (status.state == ModCatalog::PostState::Sent)
    {
        model.busy = false;
        model.sent = true;
    }
    else if (status.state == ModCatalog::PostState::Failed)
    {
        model.busy = false;
        model.failure = mods_text(ModCatalog::Advice(status.failure));
    }
}
} // namespace

ui::ModReview& ui::mod_review()
{
    static ModReview model;
    static const bool ready = []
    {
        model.SetSource(&follow_review);
        model.begin.Set([]() -> pcstr
        {
            model.sent = false;
            model.failure = {};
            return nullptr;
        });
        model.send.Set([](const xr_string& id, u32 stars, const xr_string& text, const xr_string& name) -> pcstr
        {
            model.failure = {};
            const ModCatalog::PostFailure refusal =
                ModCatalog::PostReview(id.c_str(), stars, PageToUtf8(text), PageToUtf8(name));
            model.busy = refusal == ModCatalog::PostFailure::None;
            if (!model.busy)
                model.failure = mods_text(ModCatalog::Advice(refusal));
            model.Expire();
            return nullptr;
        });
        return true;
    }();
    (void)ready;
    return model;
}
