#include "stdafx.h"

#include "SoundRender_TargetA.h"
#include "SoundRender_Emitter.h"
#include "SoundRender_Source.h"

CSoundRender_TargetA::CSoundRender_TargetA()
{
}

bool CSoundRender_TargetA::_initialize()
{
    A_CHK(alGenBuffers(sdef_target_count_submit, pBuffers));
    alGenSources(1, &pSource);
    const ALenum error = alGetError();
    if (AL_NO_ERROR == error)
    {
        A_CHK(alSourcei(pSource, AL_LOOPING, AL_FALSE));
        A_CHK(alSourcef(pSource, AL_MIN_GAIN, 0.f));
        A_CHK(alSourcef(pSource, AL_MAX_GAIN, 1.f));
        A_CHK(alSourcef(pSource, AL_GAIN, cache_gain));
        A_CHK(alSourcef(pSource, AL_PITCH, cache_pitch));
        if (auto* effects = SoundRender->effects())
            effects->attach_source(pSource);
        cache_occlusion = 0;
        return true;
    }
    Msg("! sound: OpenAL: Can't create source. Error: %s.", static_cast<pcstr>(alGetString(error)));
    return false;
}

void CSoundRender_TargetA::_destroy()
{
    // clean up target
    if (alIsSource(pSource))
        alDeleteSources(1, &pSource);
    A_CHK(alDeleteBuffers(sdef_target_count_submit, pBuffers));
}

void CSoundRender_TargetA::_restart()
{
    _destroy();
    _initialize();
}

void CSoundRender_TargetA::start(CSoundRender_Emitter* E)
{
    inherited::start(E);

    const auto& info = m_pEmitter->source()->data_info();
    const bool mono = info.channels == 1;

    if (info.format == SoundFormat::Float32)
        dataFormat = mono ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32;
    else
        dataFormat = mono ? AL_FORMAT_MONO16 : AL_FORMAT_STEREO16;

    sampleRate = info.samplesPerSec;
}

void CSoundRender_TargetA::render()
{
    inherited::render();

    submit_all_buffers();

    A_CHK(alSourceQueueBuffers(pSource, sdef_target_count_submit, pBuffers));
    A_CHK(alSourcePlay(pSource));
}

void CSoundRender_TargetA::stop()
{
    if (rendering)
    {
        A_CHK(alSourceStop(pSource));
        A_CHK(alSourcei(pSource, AL_BUFFER, 0));
        A_CHK(alSourcei(pSource, AL_SOURCE_RELATIVE, TRUE));
    }
    inherited::stop();
}

void CSoundRender_TargetA::rewind()
{
    inherited::rewind();

    A_CHK(alSourceStop(pSource));
    A_CHK(alSourcei(pSource, AL_BUFFER, 0));

    submit_all_buffers();

    A_CHK(alSourceQueueBuffers(pSource, sdef_target_count_submit, pBuffers));
    A_CHK(alSourcePlay(pSource));
}

void CSoundRender_TargetA::update()
{
    inherited::update();

    ALint processed, state;
    ALenum error;

    /* Get relevant source info */
    alGetSourcei(pSource, AL_SOURCE_STATE, &state);
    alGetSourcei(pSource, AL_BUFFERS_PROCESSED, &processed);
    if ((error = alGetError()) != AL_NO_ERROR)
    {
        Msg("! %s:: source state check failed (0x%d)", __FUNCTION__, error);
        return;
    }

    while (processed > 0)
    {
        ALuint BufferID;
        A_CHK(alSourceUnqueueBuffers(pSource, 1, &BufferID));

        submit_buffer(BufferID);

        A_CHK(alSourceQueueBuffers(pSource, 1, &BufferID));
        processed--;
        if ((error = alGetError()) != AL_NO_ERROR)
        {
            Msg("! %s:: buffering data failed (0x%d)", __FUNCTION__, error);
            return;
        }
    }

    /* Make sure the source hasn't underrun */
    if (state != AL_PLAYING && state != AL_PAUSED)
    {
        ALint queued;

        /* If no buffers are queued, playback is finished */
        alGetSourcei(pSource, AL_BUFFERS_QUEUED, &queued);
        if (queued == 0)
            return;

        alSourcePlay(pSource);
        if ((error = alGetError()) != AL_NO_ERROR)
        {
            Msg("! %s:: restarting playback failed (0x%d)", __FUNCTION__, error);
            return;
        }
    }
}

void CSoundRender_TargetA::fill_parameters()
{
    R_ASSERT1_CURE(m_pEmitter, { return; });
    inherited::fill_parameters();

    // 3D params
    const auto& src = m_pEmitter->p_source;
    const auto& pos = src.position;

    A_CHK(alSourcef (pSource, AL_REFERENCE_DISTANCE, src.min_distance));
    A_CHK(alSourcef (pSource, AL_MAX_DISTANCE,       src.max_distance));
    A_CHK(alSource3f(pSource, AL_POSITION,           pos.x, pos.y, -pos.z));
    A_CHK(alSourcei (pSource, AL_SOURCE_RELATIVE,    m_pEmitter->b2D));
    A_CHK(alSourcef (pSource, AL_ROLLOFF_FACTOR,     psSoundRolloff));

    float _gain = m_pEmitter->smooth_volume;
    clamp(_gain, EPS_S, 1.f);
    // Relative, or a quiet sound fades in audible steps.
    if (_abs(_gain - cache_gain) > 0.01f * _max(_gain, cache_gain))
    {
        cache_gain = _gain;
        A_CHK(alSourcef(pSource, AL_GAIN, _gain));
    }

    // Muffling through the walls: the occluded share of the stock gain occlusion also takes the highs.
    if (auto* effects = SoundRender->effects())
    {
        float muffle = 0.f;
        if (!m_pEmitter->b2D && psSoundFlags.test(ss_EFX))
            muffle = clampr((1.f - m_pEmitter->occluder_volume) / (1.f - psSoundOcclusionScale), 0.f, 1.f);
        const int occlusion = -iFloor(muffle * psSoundOcclusionHF);
        if (std::abs(occlusion - cache_occlusion) >= 25 || (!occlusion && cache_occlusion))
        {
            cache_occlusion = occlusion;
            effects->set_source_occlusion(pSource, occlusion);
            static int logged = 0;
            if (psSoundGeomReverb > 1 && occlusion && logged < 12)
            {
                ++logged;
                Msg("* [snd_occ] %s occlusion=%d", m_pEmitter->source()->file_name(), occlusion);
            }
        }
    }

    float _pitch = src.freq;
    if (!m_pEmitter->bIgnoringTimeFactor)
        _pitch *= psSoundTimeFactor; //--#SM+#-- Correct sound "speed" by time factor
    clamp(_pitch, EPS_L, 100.f); //--#SM+#-- Increase sound frequency (speed) limit

    if (!fsimilar(_pitch, cache_pitch))
    {
        cache_pitch = _pitch;
        A_CHK(alSourcef(pSource, AL_PITCH, _pitch));
    }
}

void CSoundRender_TargetA::submit_buffer(ALuint BufferID) const
{
    R_ASSERT1_CURE(m_pEmitter, { return; });
    const auto [data, dataSize] = m_pEmitter->obtain_block();
    A_CHK(alBufferData(BufferID, dataFormat, data, static_cast<ALsizei>(dataSize), sampleRate));
}

void CSoundRender_TargetA::submit_all_buffers() const
{
    for (const auto buffer : pBuffers)
        submit_buffer(buffer);
}
