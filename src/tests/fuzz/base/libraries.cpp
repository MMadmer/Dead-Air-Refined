// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The entries of the game's libraries, which a mod replaces whole, gamemtl.xr and senvironment.xr, and a sound.
#include "../fuzz.h"

#include "xrMaterialSystem/GameMtlLib.h"
#include "xrSound/Sound.h"
#include "xrSound/SoundFile.h"
#include "xrSound/SoundRender_Environment.h"

FUZZ(material)
{
    fuzz::Stream file(bytes);
    SGameMtl material;
    material.Load(file);
}
SEEDS(material)
{
    CMemoryWriter file;
    file.open_chunk(GAMEMTL_CHUNK_MAIN);
    file.w_u32(0);
    file.w_stringZ("materials\\a_material");
    file.close_chunk();
    file.open_chunk(GAMEMTL_CHUNK_DESC);
    file.w_stringZ("a description");
    file.close_chunk();
    file.open_chunk(GAMEMTL_CHUNK_FLAGS);
    file.w_u32(0);
    file.close_chunk();
    for (const auto& [chunk, numbers] : {std::pair{GAMEMTL_CHUNK_PHYSICS, 5}, {GAMEMTL_CHUNK_FACTORS, 4}, {GAMEMTL_CHUNK_FLOTATION, 1},
             {GAMEMTL_CHUNK_INJURIOUS, 1}, {GAMEMTL_CHUNK_DENSITY, 1}, {GAMEMTL_CHUNK_FACTORS_MP, 1}})
    {
        file.open_chunk(chunk);
        for (int number = 0; number < numbers; ++number)
            file.w_float(.5f);
        file.close_chunk();
    }
    seeds.add(file);
}

FUZZ(sound_environment)
{
    fuzz::Stream file(bytes);
    CSoundRender_Environment environment;
    if (environment.load(&file))
        environment.clamp();
}
SEEDS(sound_environment)
{
    CSoundRender_Environment environment;
    environment.set_default();
    environment.name = "a_cellar";
    CMemoryWriter file;
    environment.save(&file);
    seeds.add(file);
}

// A sound is read to its end, as a stream of it is.
FUZZ(sound_file)
{
    const std::string path = fuzz::game_folder() + "gamedata\\sounds\\foreign.ogg";
    fuzz::write(path, bytes);
    FS.rescan_path((fuzz::game_folder() + "gamedata\\sounds\\").c_str(), true);
    SoundFile sound;
    if (!sound.open(path.c_str()))
        return;
    std::ignore = sound.comment();
    float samples[512 * SoundFile::MAX_CHANNELS];
    for (u32 part = 0; part < 1000 && sound.read(samples, 512); ++part)
        ;
    sound.seek(sound.frames() / 2);
    sound.read(samples, 512);
}
SEEDS(sound_file) { seeds.add_file("data/sound/burst.ogg"); }
