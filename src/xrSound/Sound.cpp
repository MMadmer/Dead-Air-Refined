#include "stdafx.h"

#include "SoundRender_Core.h"
#include "SoundRender_Environment.h"
#include "SoundRules.h"

u32 snd_device_id = 0;
u32 psSoundRange = 0;

ISoundScene* DefaultSoundScene{};

namespace
{
constexpr pcstr SYSTEM_DEVICE = "system_default";
constexpr pcstr MIX_CONFIG = "dead_air_x64_sound_mix.ltx";
constexpr pcstr RULES_CONFIG = "dead_air_x64_sound_rules.ltx";

// A character in the code page of the game's texts (Windows-1251), 0 when it has none.
char menu_char(u32 code)
{
    constexpr std::pair<u16, u8> others[] = {
        { 0x401, 0xa8 }, { 0x451, 0xb8 }, { 0x404, 0xaa }, { 0x454, 0xba }, { 0x406, 0xb2 }, { 0x456, 0xb3 },
        { 0x407, 0xaf }, { 0x457, 0xbf }, { 0x490, 0xa5 }, { 0x491, 0xb4 }, { 0x40e, 0xa1 }, { 0x45e, 0xa2 },
        { 0x2013, 0x96 }, { 0x2014, 0x97 }, { 0x2019, 0x92 }, { 0x2116, 0xb9 }, { 0x2122, 0x99 },
        { 0xa9, 0xa9 }, { 0xab, 0xab }, { 0xae, 0xae }, { 0xb0, 0xb0 }, { 0xbb, 0xbb },
    };
    if (code >= 0x20 && code < 0x7f)
        return char(code);
    if (code >= 0x410 && code < 0x450)
        return char(code - 0x410 + 0xc0);
    const auto it = std::ranges::find(others, code, &std::pair<u16, u8>::first);
    return it == std::end(others) ? 0 : char(it->second);
}

// The device's name (UTF-8) as the menu can show it. One in a script the code page lacks, such as
// "扬声器 (Realtek(R) Audio)", keeps its Latin part.
xr_string menu_name(std::string_view utf8)
{
    constexpr std::string_view prefix = "OpenAL Soft on ";
    if (utf8.starts_with(prefix))
        utf8.remove_prefix(prefix.size());

    xr_string name;
    for (size_t i = 0; i < utf8.size();)
    {
        const u8 lead = u8(utf8[i++]);
        const u32 more = lead < 0x80 ? 0 : lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
        u32 code = more ? lead & (0x3f >> more) : lead;
        for (u32 k = 0; k < more && i < utf8.size(); ++k)
            code = code << 6 | (u8(utf8[i++]) & 0x3f);
        const char c = menu_char(code);
        // What a dropped script leaves behind: runs of spaces, and brackets around the rest.
        if (c && (c != ' ' || (!name.empty() && name.back() != ' ')))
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
    ReadTables(*config(MIX_CONFIG), *config(RULES_CONFIG));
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

    xr_vector<xr_string> names;
    if (!strstr(Core.Params, "-nosound"))
        names = SoundDevice::names();
    AddDevice(SYSTEM_DEVICE, "");
    for (const xr_string& name : names)
    {
        Msg("* SOUND: there is %s", name.c_str());
        AddDevice(menu_name(name), name);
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

void CSoundManager::UpdateDevices(const xr_vector<xr_string>& names)
{
    for (const xr_string& name : names)
    {
        if (std::ranges::find(soundDeviceNames, name) != soundDeviceNames.end())
            continue;
        AddDevice(menu_name(name), name);
        if (!awaitedDevice.empty() && awaitedDevice == soundDevices[soundDeviceNames.size() - 1].name)
            ChooseDevice(xr_string(awaitedDevice).c_str());
    }
}

void CSoundManager::Create()
{
    if (soundDeviceNames.size() < 2)
    {
        Log("~ SOUND: there is no device to play on, or the sound is off");
        return;
    }
    if (!awaitedDevice.empty())
        Msg("! SOUND: there is no '%s', the system's device plays until it comes", awaitedDevice.c_str());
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

void CSoundManager::refresh_env_library()
{
    env_unload();
    env_load();
    SoundRender->env_apply();
}
