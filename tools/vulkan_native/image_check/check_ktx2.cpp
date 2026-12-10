// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// The KTX2 reader against the DDS reader: a KTX2 file that tools/graphics/ktx2.py wrapped from a DDS file is
// described as the DDS file is (the formats compared without their colour space) and gives the same bytes for every
// subresource under the skip options; damaged and mutated copies are refused or described inside the file.

#include "check.h"

#include <cstring>
#include <string>

namespace check
{
namespace
{
namespace img = gvk::image;

std::string describe(const img::DdsImage& a)
{
    char line[160];
    std::snprintf(line, sizeof line, "%s %ux%ux%u array %u mips %u/%u cube %d", img::format_name(a.info.format),
        a.kept_width, a.kept_height, a.kept_depth, a.info.array_size, a.kept_mips, a.info.mip_count, int(a.info.cube));
    return line;
}

bool same_layout(const img::DdsImage& a, const img::DdsImage& b)
{
    return img::make_linear(a.info.format) == img::make_linear(b.info.format) && a.info.dimension == b.info.dimension &&
        a.info.width == b.info.width && a.info.height == b.info.height && a.info.depth == b.info.depth &&
        a.info.array_size == b.info.array_size && a.info.mip_count == b.info.mip_count && a.info.cube == b.info.cube &&
        a.first_mip == b.first_mip && a.kept_mips == b.kept_mips && a.kept_width == b.kept_width &&
        a.kept_height == b.kept_height && a.kept_depth == b.kept_depth && a.subresources.size() == b.subresources.size();
}

// Every subresource of a description lies inside the data it describes.
bool inside(const img::DdsImage& image, size_t size)
{
    for (const img::Subresource& sub : image.subresources)
    {
        const uint64_t bytes = sub.slice_pitch * sub.depth;
        if (sub.offset > size || bytes > size - sub.offset)
            return false;
    }
    return true;
}

void compare_pair(const std::string& name, const std::vector<uint8_t>& dds, const std::vector<uint8_t>& ktx,
    Report& report)
{
    struct Options
    {
        const char* label;
        uint32_t skip;
        bool srgb_as_linear;
    };
    for (const Options& o : { Options{ "plain", 0, false }, Options{ "skip 1", 1, false }, Options{ "skip 3", 3, true } })
    {
        img::DdsReadOptions options;
        options.skip_mips = o.skip;
        options.srgb_as_linear = o.srgb_as_linear;
        img::DdsImage a, b;
        const img::Result ra = img::describe_dds(dds.data(), dds.size(), options, a);
        const img::Result rb = img::describe_texture(ktx.data(), ktx.size(), options, b);
        const std::string where = name + " (" + o.label + ")";
        if (!ra || !rb || !a.in_place)
        {
            report.compared("ktx2 description", false,
                where + ": dds " + (ra ? "ok" : ra.reason) + ", ktx2 " + (rb ? "ok" : rb.reason));
            continue;
        }
        const bool layout = same_layout(a, b) && b.in_place;
        report.compared("ktx2 description", layout, where + ": dds " + describe(a) + ", ktx2 " + describe(b));
        if (!layout)
            continue;
        if (o.srgb_as_linear)
            report.compared("ktx2 srgb option", !img::is_srgb(b.info.format), where + ": " + img::format_name(b.info.format));
        bool bytes = inside(b, ktx.size());
        for (size_t i = 0; bytes && i < a.subresources.size(); ++i)
        {
            const img::Subresource& sa = a.subresources[i];
            const img::Subresource& sb = b.subresources[i];
            const uint64_t length = sa.slice_pitch * sa.depth;
            bytes = sa.array_layer == sb.array_layer && sa.mip == sb.mip && sa.width == sb.width &&
                sa.height == sb.height && sa.depth == sb.depth && sa.row_pitch == sb.row_pitch &&
                sa.slice_pitch == sb.slice_pitch &&
                !std::memcmp(dds.data() + sa.offset, ktx.data() + sb.offset, size_t(length));
        }
        report.compared("ktx2 pixels", bytes, where);
    }
}

// Refusals of damaged headers and the survival of mutated files: never an offset outside the data.
void damage(const std::string& name, const std::vector<uint8_t>& ktx, Report& report)
{
    const auto refused = [&](const char* what, std::vector<uint8_t> data) {
        img::DdsImage out;
        const img::Result r = img::describe_ktx2(data.data(), data.size(), img::DdsReadOptions{}, out);
        report.compared("ktx2 refusals", !r, name + ": " + what + " was accepted");
    };
    const auto field = [&](size_t offset, uint32_t value) {
        std::vector<uint8_t> data = ktx;
        std::memcpy(data.data() + offset, &value, sizeof value);
        return data;
    };
    refused("a header cut short", std::vector<uint8_t>(ktx.begin(), ktx.begin() + 60));
    refused("the last byte cut", std::vector<uint8_t>(ktx.begin(), ktx.end() - 1));
    refused("no Vulkan format", field(12, 0));
    refused("an unknown Vulkan format", field(12, 1000));
    refused("a zero width", field(20, 0));
    refused("three faces", field(36, 3));
    refused("forty levels", field(40, 40));
    refused("Zstandard", field(44, 2));
    refused("a level one byte longer", [&] {
        std::vector<uint8_t> data = ktx;
        uint64_t length;
        std::memcpy(&length, data.data() + 88, sizeof length);
        ++length;
        std::memcpy(data.data() + 88, &length, sizeof length);
        return data;
    }());

    Random random(std::hash<std::string>{}(name));
    size_t survived = 0;
    for (int i = 0; i < 400; ++i)
    {
        std::vector<uint8_t> data = ktx;
        const size_t span = std::min<size_t>(data.size(), 160);
        for (int k = 0; k < 3; ++k)
            data[random.next() % span] = static_cast<uint8_t>(random.next());
        img::DdsImage out;
        if (img::describe_ktx2(data.data(), data.size(), img::DdsReadOptions{}, out))
        {
            ++survived;
            report.compared("ktx2 mutations", inside(out, data.size()), name + ": a mutation described outside the file");
        }
        else
            report.compared("ktx2 mutations", true);
    }
    if (report.verbose)
        report.note(name + ": " + std::to_string(survived) + " of 400 mutated headers still described (inside the file)");
}
}  // namespace

void compare_ktx2(const std::string& name, const std::vector<uint8_t>& dds, const std::vector<uint8_t>& ktx,
    Report& report)
{
    compare_pair(name, dds, ktx, report);
    damage(name, ktx, report);
}
}  // namespace check
