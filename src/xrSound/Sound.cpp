#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Environment.h"
#include "SoundRules.h"

#include "xrCore/Text/CodePage.h"
#include "xrCore/XMS/xms_assets.h"

u32 snd_device_id = 0;
u32 psSoundRange = 0;

ISoundScene* DefaultSoundScene{};

namespace
{
constexpr pcstr SYSTEM_DEVICE = "system_default";
constexpr pcstr MIX_CONFIG = "dead_air_x64_sound_mix.ltx";
constexpr pcstr RULES_CONFIG = "dead_air_x64_sound_rules.ltx";

// The device's name (UTF-8) as the menu can show it. One in a script the code page lacks, such as
// "扬声器 (Realtek(R) Audio)", keeps its Latin part.
xr_string menu_name(std::string_view utf8)
{
    constexpr std::string_view prefix = "OpenAL Soft on ";
    if (utf8.starts_with(prefix))
        utf8.remove_prefix(prefix.size());

    xr_string name;
    for (size_t at = 0; at < utf8.size();)
    {
        const char32_t character = NextUtf8(utf8, at);
        if (character == NotUtf8)
        {
            ++at;
            continue;
        }
        // What a dropped script leaves behind: runs of spaces, and brackets around the rest.
        char c;
        if (character >= ' ' && ByteOf(character, CodePage::Cyrillic, c) &&
            (c != ' ' || (!name.empty() && name.back() != ' ')))
            name += c;
    }
    while (!name.empty() && name.back() == ' ')
        name.pop_back();
    if (name.size() > 2 && name.front() == '(')
    {
        int depth = 0;
        size_t closes = 0;
        for (; closes < name.size(); ++closes)
        {
            depth += name[closes] == '(' ? 1 : name[closes] == ')' ? -1 : 0;
            if (!depth)
                break;
        }
        if (closes + 1 == name.size())
            name = name.substr(1, name.size() - 2);
    }
    return name.empty() ? "Audio device" : name;
}
} // namespace

CSoundManager::CSoundManager() : mix(xr_make_unique<SoundMixTable>()), rules(xr_make_unique<SoundRules>()) {}
CSoundManager::~CSoundManager() = default;

void CSoundManager::ReadTables()
{
    const auto config = [](pcstr name) {
        string_path path;
        const bool there = FS.exist(path, "$game_config$", name);
        if (!there)
            Msg("! SOUND: there is no table %s", name);
        // One that is not there is empty.
        return xr_make_unique<CInifile>(path, true, there);
    };
    const auto mixing = config(MIX_CONFIG);
    for (const XMS::Assets::SoundMix& of_module : XMS::Assets::SoundMixes())
        SoundMixTable::lay_over(*mixing, of_module);
    ReadTables(*mixing, *config(RULES_CONFIG));
}

// (The sound engine holds on to the tables themselves, not to what is in them.)
void CSoundManager::ReadTables(const CInifile& mixing, const CInifile& kinds)
{
    *mix = SoundMixTable(mixing);
    *rules = SoundRules(kinds, *mix);
}

void CSoundManager::AddDevice(const xr_string& menuName, const xr_string& name)
{
    // The token is what the menu shows and user.ltx keeps, so it has to be unique too.
    xr_string token = menuName;
    const auto taken = [this](const xr_string& text) {
        return std::ranges::any_of(soundDevices, [&](const xr_token& t) { return t.name && text == t.name; });
    };
    for (u32 n = 2; taken(token); ++n)
        token = menuName + " (" + std::to_string(n).c_str() + ")";

    if (!soundDevices.empty())
        soundDevices.pop_back();
    soundDevices.emplace_back(xr_strdup(token.c_str()), int(soundDeviceNames.size()));
    soundDevices.emplace_back(nullptr, -1);
    soundDeviceNames.push_back(name);
}

void CSoundManager::CreateDevicesList()
{
    SoundRender = xr_new<CSoundRender_Core>(*this);

    AddDevice(SYSTEM_DEVICE, "");
    if (!strstr(Core.Params, "-nosound"))
    {
        outputs = xr_make_unique<xray::devices::SoundOutputs>();
        outputs->start();
        for (const xr_string& name : outputs->list().names)
            AddDevice(menu_name(name), name);
        Msg("* SOUND: the system has %zu outputs", soundDeviceNames.size() - 1);
    }

    GEnv.Sound = SoundRender;
    soundDevicesListed.store(true, std::memory_order_release);
    soundDevicesListed.notify_all();
}

const xr_vector<xr_token>& CSoundManager::GetDevicesList() const
{
    soundDevicesListed.wait(false, std::memory_order_acquire);
    return soundDevices;
}

bool CSoundManager::ChooseDevice(pcstr menuName)
{
    for (const xr_token& device : GetDevicesList())
        if (device.name && !xr_stricmp(device.name, menuName))
        {
            snd_device_id = u32(device.id);
            awaitedDevice.clear();
            return true;
        }
    if (SoundRender->bPresent)
        return false;
    awaitedDevice = menuName;
    return true;
}

pcstr CSoundManager::DeviceName(u32 id) const
{
    return id < soundDeviceNames.size() ? soundDeviceNames[id].c_str() : "";
}

void CSoundManager::UpdateDevices()
{
    if (!outputs || outputsVersion == outputs->version())
        return;
    outputsVersion = outputs->version();
    for (const xr_string& name : outputs->list().names)
    {
        if (std::ranges::find(soundDeviceNames, name) != soundDeviceNames.end())
            continue;
        AddDevice(menu_name(name), name);
        if (!awaitedDevice.empty() && awaitedDevice == soundDevices[soundDeviceNames.size() - 1].name)
            ChooseDevice(xr_string(awaitedDevice).c_str());
    }
}

void CSoundManager::TellDevices(xr_vector<xray::devices::Listed>& devices) const
{
    if (outputs)
        outputs->tell(devices);
}

void CSoundManager::Create()
{
    if (soundDeviceNames.size() < 2)
    {
        Log("~ SOUND: there is no device to play on, or the sound is off");
        return;
    }
    if (!awaitedDevice.empty())
        Log("! SOUND: the chosen device is not there, the system's plays until it comes");
    env_load();
    string_path catalog;
    FS.update_path(catalog, "$app_data_root$", "cache" DELIMITER "sounds.bin");
    SoundRender->open(DeviceName(snd_device_id), catalog);
}

void CSoundManager::CreateOffline(const SoundOffline& output)
{
    SoundJob::on_the_spot = true;
    GEnv.Sound = SoundRender = xr_new<CSoundRender_Core>(*this);
    SoundRender->open_offline(output.rate, output.speakers);
}

void CSoundManager::CreateAloud()
{
    CreateDevicesList();
    SoundRender->open(DeviceName(0), nullptr);
}

void CSoundManager::StepOffline(const Fvector& position, const Fvector& ahead, const Fvector& up, float seconds)
{
    SoundRender->step(position, ahead, up, double(seconds));
}

void CSoundManager::MixOffline(float* samples, u32 frames) { SoundRender->mix(samples, frames); }

void CSoundManager::Destroy()
{
    GEnv.Sound = nullptr;
    xr_delete(SoundRender);
    outputs.reset();
    env_unload();

    for (const xr_token& token : soundDevices)
    {
        pstr name = const_cast<pstr>(token.name);
        xr_free(name);
    }
    soundDevices.clear();
    soundDeviceNames.clear();
    SoundJob::on_the_spot = false;
}

bool CSoundManager::IsSoundEnabled() const
{
    return SoundRender && SoundRender->bPresent;
}

u64 CSoundManager::GetDecodedBytes() const { return IsSoundEnabled() ? SoundRender->counters().cache.bytes : 0; }

void CSoundManager::env_load()
{
    string_path fn;
    if (FS.exist(fn, "$game_data$", SNDENV_FILENAME))
    {
        soundEnvironment = xr_new<SoundEnvironment_LIB>();
        soundEnvironment->Load(fn);
    }
}

void CSoundManager::env_unload()
{
    if (soundEnvironment)
        soundEnvironment->Unload();
    xr_delete(soundEnvironment);
}

SoundEnvironment_LIB* CSoundManager::get_env_library() const
{
    return soundEnvironment;
}
