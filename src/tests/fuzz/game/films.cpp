// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The pictures of modules that move: GIF of a loading screen or a page, AVI of a texture.
#include "../fuzz.h"

#include "xrEngine/GifFile.h"
#include "xrEngine/Platform/AviFrames.h"

FUZZ(gif)
{
    GifFile gif;
    if (!gif.Open(bytes))
        return;
    // Whoever plays it holds the whole screen of the file; the search needs none of gigabytes.
    const size_t pixels = size_t(gif.Width()) * gif.Height();
    if (pixels > 1u << 20)
        return;
    std::vector<u32> screen(pixels);
    for (const GifFile::Frame& frame : gif.Frames())
        if (size_t(frame.width) * frame.height <= 1u << 20)
            gif.Draw(frame, screen);
}
SEEDS(gif) { seeds.add_file("data/video/frames.gif"); }

// The film as it is opened; its frames are the business of the codecs of the system.
FUZZ(avi)
{
    Platform::AviFrames frames;
    static_cast<void>(frames.open({bytes, nullptr}));
}
SEEDS(avi) { seeds.add_file("data/video/film.avi"); }
