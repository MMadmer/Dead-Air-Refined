// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "stdafx.h"
#include "Layers.h"

#include "xms_assets.h"
#include "xms_core.h"
#include "xms_ltx.h"
#include "xms_xml.h"

#include "xrCore/FileLayers.h"

namespace XMS
{
namespace
{
class Layers final : public FileLayers
{
public:
    void Mount() override { InitializeAndMount(); }
    pcstr PlaceOf(pcstr known) const override { return ResolvePhysical(known); }
    u16 LayerOf(pcstr path) const override { return LayerOfPath(path); }
    void Rescanned(pcstr path) override { OnRescanPath(path); }

    bool Tracks() const override { return Active(); }
    bool Merges() const override { return LtxMergeEnabled(); }
    void Enter(pcstr file) override { PushLtxFile(file); }
    void Leave() override { PopLtxFile(); }
    u16 LayerNow() const override { return CurrentLtxLayer(); }
    void SectionMade(const CInifile& ini, const shared_str& section, u16 layer) override { NoteSectionCreated(ini, section, layer); }
    void ItemSaidAgain(const shared_str& section, u16 layer) const override
    {
        const Module* const owner = ModuleOfLayer(layer);
        pcstr file = CurrentLtxFile();
        if (owner && !xr_strnicmp(file, owner->root.c_str(), owner->root.size()))
            file += owner->root.size();
        Msg("! XMS: [%s] section [%s] is defined by an item and by %s: the file's keys win", owner ? owner->id.c_str() : "?",
            section.c_str(), file);
    }
    void KeyDisputed(pcstr key, pcstr loser, pcstr winner) override { AddConflict(ConflictKind::LtxKey, key, loser, winner); }
    xr_string PatchedName(pcstr file) const override
    {
        xr_string name;
        return WantLtxFiles() && ConfigRelative(file, name) ? name : xr_string();
    }
    bool Patch(CInifile& ini, const xr_vector<xr_string>& files) const override { return HasFilePatches() && ApplyFilePatches(ini, files); }

    void Patch(XMLDocument& document, pcstr file) const override { ApplyXmlPatches(document, file); }
    std::span<const MotionChange> MotionsOf(pcstr model) const override
    {
        const Assets::Model* const described = Assets::FindModel(model);
        return described ? std::span<const MotionChange>(described->animations) : std::span<const MotionChange>();
    }
};
} // namespace

void Install()
{
    static Layers layers;
    set_file_layers(layers);
}
} // namespace XMS
