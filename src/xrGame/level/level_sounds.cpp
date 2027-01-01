#include "StdAfx.h"
#pragma hdrstop

#include "object/Level.h"
#include "level/level_sounds.h"
#include "object/carried_sounds.h"
#include "xrXms/xms_level_things.h"
#include "object/SoundLayers.h"
#include "xrCore/Tuning.h"

namespace
{
// configs\engine\level_music.ltx
struct LevelMusic
{
    u32 asked_again; // ms
    Fvector left, right; // from the ears

    void Read(const Tuning::Section& in)
    {
        in(asked_again, "asked_again");
        in(left, "left");
        in(right, "right");
    }
};
const Tuning::Table<LevelMusic> g_level_music{"engine_level_music"};
} // namespace

//-----------------------------------------------------------------------------
// static level sounds
//-----------------------------------------------------------------------------
void SStaticSound::Load(IReader& F)
{
    R_ASSERT(F.find_chunk(0));
    xr_string wav_name;
    F.r_stringZ(wav_name);
    m_Source.create(wav_name.c_str(), st_Effect, sg_Undefined);
    F.r_fvector3(m_Position);
    m_Volume = F.r_float();
    m_Freq = F.r_float();
    m_ActiveTime.x = F.r_u32();
    m_ActiveTime.y = F.r_u32();
    m_PlayTime.x = F.r_u32();
    m_PlayTime.y = F.r_u32();
    m_PauseTime.x = F.r_u32();
    m_PauseTime.y = F.r_u32();
    m_NextTime = 0;
    m_StopTime = 0;
}

void SStaticSound::Play(u32 flags)
{
    m_Source.play_at_pos(nullptr, m_Position, flags);
    m_Source.set_volume(m_Volume);
    m_Source.set_frequency(m_Freq);
}

void SStaticSound::Update(u32 game_time, u32 global_time)
{
    if ((0 == m_ActiveTime.x && 0 == m_ActiveTime.y) ||
        (int(game_time) >= m_ActiveTime.x && int(game_time) < m_ActiveTime.y))
    {
        if (!m_Source._feedback())
        {
            if ((0 == m_PauseTime.x) && (0 == m_PauseTime.y))
            {
                Play(sm_Looped);
                m_StopTime = 0xFFFFFFFF;
            }
            else
            {
                if (global_time >= m_NextTime)
                {
                    bool bFullPlay = (0 == m_PlayTime.x) && (0 == m_PlayTime.y);
                    Play(bFullPlay ? 0 : sm_Looped);
                    if (bFullPlay)
                    {
                        m_StopTime = 0xFFFFFFFF;
                        m_NextTime = global_time + iFloor(m_Source.get_length_sec() * 1000.0f) +
                            Random.randI(m_PauseTime.x, m_PauseTime.y);
                    }
                    else
                    {
                        m_StopTime = bFullPlay ? 0 : global_time + Random.randI(m_PlayTime.x, m_PlayTime.y);
                        m_NextTime = m_StopTime + Random.randI(m_PauseTime.x, m_PauseTime.y);
                    }
                }
            }
        }
        else
        {
            if (Device.dwTimeGlobal >= m_StopTime)
                m_Source.stop_deferred();
        }
    }
    else
    {
        if (m_Source._feedback())
            m_Source.stop_deferred();
    }
}
//-----------------------------------------------------------------------------
// music tracks
//-----------------------------------------------------------------------------
void SMusicTrack::Load(LPCSTR fn, LPCSTR params)
{
    // create source
    if (!m_SourceStereo.create(fn, st_Music, sg_Undefined))
    {
        string_path left, right;
        strconcat(left, fn, "_l");
        strconcat(right, fn, "_r");
        m_SourceLeft.create(left, st_Music, sg_Undefined);
        m_SourceRight.create(right, st_Music, sg_Undefined);
    }

    // parse params
    [[maybe_unused]] auto cnt = _GetItemCount(params);
    VERIFY(cnt == 5);
    m_ActiveTime.set(0, 0);
    m_PauseTime.set(0, 0);
    m_Volume = 1.f;
    scan(params, m_ActiveTime.x, ',', m_ActiveTime.y, ',', m_Volume, ',', m_PauseTime.x, ',', m_PauseTime.y);

    if (m_PauseTime.x == m_PauseTime.y)
        ++m_PauseTime.y;

    m_ActiveTime.mul(60 * 60 * 1000); // convert hour to ms
    m_PauseTime.mul(1000); // convert sec to ms
}

BOOL SMusicTrack::in(u32 game_time)
{
    // game_time -ms
    if (m_ActiveTime.x == 0 && m_ActiveTime.y)
        return TRUE;

    bool b_cross_midnight = (m_ActiveTime.y < m_ActiveTime.x);
    BOOL res = FALSE;

    if (!b_cross_midnight)
    {
        res = ((int(game_time) >= m_ActiveTime.x) && (int(game_time) < m_ActiveTime.y));
    }
    else
    {
        res = ((int(game_time) >= m_ActiveTime.x) || (int(game_time) <= m_ActiveTime.y));
    }
    return res;
}

bool SMusicTrack::admitted() const
{
    if (!psSoundStreamerMode)
        return true;
    const auto plays = [](const ref_sound& sound) {
        const CSound_source* source = sound._handle();
        return source && (!snd_copyrighted(source->file_name()) || !snd_replacement(source->file_name()).empty());
    };
    return plays(m_SourceStereo) || (plays(m_SourceLeft) && plays(m_SourceRight));
}

void SMusicTrack::Play()
{
    m_SourceStereo.play_at_pos(nullptr, Fvector().set(0.0f, 0.0f, 0.0f), sm_2D | sm_IgnoreTimeFactor);
    m_SourceLeft.play_at_pos(nullptr, g_level_music->left, sm_2D | sm_IgnoreTimeFactor);
    m_SourceRight.play_at_pos(nullptr, g_level_music->right, sm_2D | sm_IgnoreTimeFactor);

    SetVolume(1.0f);
}

bool SMusicTrack::IsPlaying() const
{
    const bool stereo = !!m_SourceStereo._feedback();
    const bool mono = !!m_SourceLeft._feedback() && !!m_SourceRight._feedback();
    return stereo || mono;
}

void SMusicTrack::SetVolume(float volume)
{
    const float finalVolume = volume * m_Volume;

    m_SourceStereo.set_volume(finalVolume);
    m_SourceLeft.set_volume(finalVolume);
    m_SourceRight.set_volume(finalVolume);
}
void SMusicTrack::Stop()
{
    m_SourceStereo.stop_deferred();
    m_SourceLeft.stop_deferred();
    m_SourceRight.stop_deferred();
}

//-----------------------------------------------------------------------------
// level sound manager
//-----------------------------------------------------------------------------
CLevelSoundManager::CLevelSoundManager() : m_NextTrackTime(0), m_CurrentTrack(-1), m_CurrentVolume(1.f) {}

void CLevelSoundManager::Load()
{
    // static level sounds
    VERIFY(m_StaticSounds.empty());
    string_path fn;
    if (FS.exist(fn, "$level$", "level.snd_static"))
    {
        IReader* F = FS.r_open(fn);
        u32 chunk = 0;
        for (IReader* OBJ = F->open_chunk_iterator(chunk); OBJ; OBJ = F->open_chunk_iterator(chunk, OBJ))
        {
            m_StaticSounds.push_back(SStaticSound());
            m_StaticSounds.back().Load(*OBJ);
        }
        FS.r_close(F);
    }
    // what the modules add to the level: sounds beside the level's own
    {
        XMS::LevelThings things;
        XMS::ReadLevelThings(things);
        for (const XMS::LevelSound& s : things.sounds)
        {
            // a sound the game has not is left out: creating it would stop the game
            if (!GEnv.Sound->exists(s.name.c_str()))
            {
                Msg("! [level things] the sound '%s' is no sound of the game: left out", s.name.c_str());
                continue;
            }
            m_StaticSounds.push_back(SStaticSound());
            SStaticSound& made = m_StaticSounds.back();
            made.m_Source.create(s.name.c_str(), st_Effect, sg_Undefined);
            made.m_Position = s.position;
            made.m_Volume = s.volume;
            made.m_Freq = s.frequency;
            made.m_ActiveTime = s.active;
            made.m_PlayTime = s.play;
            made.m_PauseTime = s.pause;
            made.m_NextTime = 0;
            made.m_StopTime = 0;
        }
    }

    // music
    m_CurrentTrack = -1;
    m_LastTrack = u32(-1);

    CInifile& gameLtx = *pGameIni;

    if (gameLtx.section_exist(Level().name()))
    {
        if (gameLtx.line_exist(Level().name(), "music_tracks"))
        {
            LPCSTR music_sect = gameLtx.r_string(Level().name(), "music_tracks");
            if (music_sect && music_sect[0])
            {
                CInifile::Sect& S = gameLtx.r_section(music_sect);
                auto it = S.Data.cbegin(), end = S.Data.cend();
                m_MusicTracks.reserve(S.Data.size());
                for (; it != end; ++it)
                {
                    m_MusicTracks.push_back(SMusicTrack());
                    m_MusicTracks.back().Load(it->first.c_str(), it->second.c_str());
                }
            }
        }
    }
}

CLevelSoundManager::~CLevelSoundManager() { CSoundLayers::forget(); }

void CLevelSoundManager::Update()
{
    if (Device.Paused())
        return;
    if (Device.dwPrecacheFrame != 0)
        return;
    m_obstacles.Update();
    carried_sounds::update();
    // static sounds
    u32 game_time = Level().GetGameDayTimeMS();
    u32 engine_time = Device.dwTimeGlobal;

    for (u32 k = 0; k < m_StaticSounds.size(); ++k)
    {
        SStaticSound& s = m_StaticSounds[k];
        s.Update(game_time, engine_time);
    }

    // music track
    if (!m_MusicTracks.empty())
    {
        if (m_CurrentTrack < 0 && engine_time > m_NextTrackTime)
        {
            xr_vector<u32> indices;
            for (u32 k = 0; k < m_MusicTracks.size(); ++k)
            {
                SMusicTrack& T = m_MusicTracks[k];
                if (T.IsPlaying())
                    T.Stop();

                if (T.in(game_time) && T.admitted())
                    indices.push_back(k);
            }
            // Any but the one that has just been heard.
            if (indices.size() > 1)
                std::erase(indices, m_LastTrack);
            if (!indices.empty())
            {
                m_LastTrack = Random.pick(indices);
                m_CurrentTrack = int(m_LastTrack);
                SMusicTrack& T = m_MusicTracks[m_CurrentTrack];
                T.Play();
                T.SetVolume(m_CurrentVolume);
            }
            else
            {
                m_NextTrackTime = engine_time + g_level_music->asked_again;
            }
        }

        if (m_CurrentTrack >= 0)
        {
            SMusicTrack& T = m_MusicTracks[m_CurrentTrack];
            if (!T.IsPlaying())
            {
                m_CurrentTrack = -1;
                m_NextTrackTime = engine_time;

                if (!((0 == T.m_PauseTime.x) && (0 == T.m_PauseTime.y)))
                    m_NextTrackTime += Random.randI(T.m_PauseTime.x, T.m_PauseTime.y);
            }
        }
    }
}

void CLevelSoundManager::SetVolume(float volume)
{
    const float clampedVolume = std::clamp(volume, 0.f, 1.f);
    if (fsimilar(m_CurrentVolume, clampedVolume))
        return;

    m_CurrentVolume = clampedVolume;
    if (m_CurrentTrack >= 0 && static_cast<size_t>(m_CurrentTrack) < m_MusicTracks.size())
        m_MusicTracks[m_CurrentTrack].SetVolume(m_CurrentVolume);
}
