// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#include "xrCore/Platform/VideoFile.h"

namespace Platform
{
struct VideoPicture::State
{
};

VideoPicture::VideoPicture() = default;
VideoPicture::~VideoPicture() = default;
bool VideoPicture::open(const FileBytes&) { return false; }
u32 VideoPicture::width() const { return 0; }
u32 VideoPicture::height() const { return 0; }
double VideoPicture::length() const { return 0.; }
VideoStep VideoPicture::next() { return VideoStep::Failed; }
double VideoPicture::time() const { return 0.; }
bool VideoPicture::copy(u32*) const { return false; }
bool VideoPicture::rewind() { return false; }

struct VideoSound::State
{
};

VideoSound::VideoSound() = default;
VideoSound::~VideoSound() = default;
bool VideoSound::open(const FileBytes&) { return false; }
u32 VideoSound::rate() const { return 0; }
u32 VideoSound::channels() const { return 0; }
u32 VideoSound::speakers() const { return 0; }
VideoStep VideoSound::next() { return VideoStep::Failed; }
std::span<const float> VideoSound::samples() const { return {}; }
double VideoSound::time() const { return 0.; }
bool VideoSound::rewind() { return false; }
} // namespace Platform
