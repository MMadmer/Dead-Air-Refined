// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Particles that live on the video card are the same as those the processor keeps: each effect here is played on both, and
// what is drawn of it is compared.
#include "Layers/Vulkan/Render/stdafx.h"

#include "Layers/Vulkan/Core/gvk_memory.h"
#include "Layers/Vulkan/Render/EffectCard.h"
#include "Layers/Vulkan/Render/MeshCloud.h"
#include "Layers/Vulkan/Shader/gvk_shader.h"

#include "effects_stage.h"
#include "render_device.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <vector>

using namespace tests::of_effects;
using xray::render::EffectCard;
using xray::render::HW;

namespace
{
u32 complaints = 0; // of the layer that checks how Vulkan is used, where there is one

std::vector<u32> read_back(gvk::Context* const context, gvk::Buffer* const from, const u32 words)
{
    std::vector<u32> read(words);
    if (!words)
        return read;
    gvk::BufferDesc desc{};
    desc.ByteWidth = words * u32(sizeof(u32));
    desc.Usage = gvk::USAGE_STAGING;
    desc.CPUAccessFlags = gvk::CPU_ACCESS_READ;
    gvk::Buffer* buffer = nullptr;
    CHECK(gvk::Succeeded(HW.pDevice->CreateBuffer(&desc, nullptr, &buffer)));
    if (!buffer)
        return read;
    const gvk::Box all{0, 0, 0, u32(words * sizeof(u32)), 1, 1};
    context->CopySubresourceRegion(buffer, 0, 0, 0, 0, from, 0, &all);
    gvk::MappedSubresource mapped{};
    if (gvk::Succeeded(context->Map(buffer, 0, gvk::MAP_READ, 0, &mapped)))
    {
        std::memcpy(read.data(), mapped.pData, words * sizeof(u32));
        context->Unmap(buffer, 0);
    }
    _RELEASE(buffer);
    return read;
}

// The shaders of the game's files, made by the compiler that lies beside the program.
struct Shaders
{
    std::vector<gvk::ComputeShader*> made;

    ~Shaders()
    {
        for (gvk::ComputeShader*& shader : made)
            _RELEASE(shader);
    }
    static bool read(const std::string& name, std::string& text)
    {
        std::ifstream file(GRIZZLY_TESTS_FOLDER "/../../packaging/dead-air-x64/compatibility/gamedata/shaders/r3/" + name, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(file), {});
        return bool(file);
    }
    gvk::ComputeShader* operator()(const pcstr name)
    {
        std::string source, error;
        const std::string file = std::string(name) + ".cs";
        CHECK(read(file, source), "%s", name);
        gvk::shader::CompileRequest request;
        request.source = source.data();
        request.size = source.size();
        request.name = file.c_str();
        request.entry = "main";
        request.target = "cs_6_6";
        request.include = [](void*, const char* const included, std::string& text) { return read(included, text); };
        gvk::shader::CompileResult result;
        const bool compiled = gvk::shader::Compile(request, result);
        CHECK(compiled, "%s: %s", name, result.messages.c_str());
        gvk::shader::Reflection reflection;
        gvk::ComputeShader* shader = nullptr;
        if (!compiled || !gvk::shader::Reflect(result.spirv.data(), result.spirv.size(), reflection, error))
            return nullptr;
        std::vector<u8> container;
        gvk::shader::WriteContainer(reflection, result.spirv.data(), result.spirv.size(), container);
        CHECK(gvk::Succeeded(HW.pDevice->CreateComputeShader(container.data(), container.size(), nullptr, &shader)), "%s", name);
        return made.emplace_back(shader);
    }
};

// What a camera sees of the floor of the test's world, and a steady stream of air round it.
struct Pictures
{
    static constexpr u32 width = 1280, height = 720;
    gvk::Resource *scene = nullptr, *air = nullptr;
    EffectCard::Surroundings around;

    explicit Pictures(const Fvector& eye, const Fvector& way)
    {
        around.view.build_camera_dir(eye, Fvector(way).normalize(), {0, 1, 0});
        around.project.build_projection(deg2rad(70.f), float(height) / width, 0.1f, 300.f);
        around.width = width;
        around.height = height;
        around.air_place = {eye.x, eye.y, eye.z, 1};

        // The normal of the floor as the camera has it, folded into the octahedron (gbuffer_pack.h).
        Fvector up;
        around.view.transform_dir(up, {0, 1, 0});
        const float size = std::abs(up.x) + std::abs(up.y) + std::abs(up.z);
        float flat[2]{up.x / size, up.y / size};
        if (up.z > 0)
            for (const u32 axis : {0, 1})
                flat[axis] = (1 - std::abs((axis ? up.x : up.y) / size)) * (up[axis] >= 0 ? 1.f : -1.f);
        std::vector<Fvector4> pixels(width * height);
        for (u32 y = 0; y < height; ++y)
            for (u32 x = 0; x < width; ++x)
            {
                const Fvector in_view{((x + 0.5f) / width * 2 - 1) / around.project.i.x, (1 - (y + 0.5f) / height * 2) / around.project.j.y, 1};
                const float falls = around.view.j.dotproduct(in_view);
                pixels[size_t(y) * width + x] = {flat[0], flat[1], falls < -1e-4f ? eye.y / -falls : 0, 0};
            }
        const std::vector<Fvector4> stream(4 * 4 * 4, Fvector4{1, 0, 0, 0});
        const gvk::Texture2DDesc picture{width, height, 1, 1, gvk::FORMAT_R32G32B32A32_FLOAT, {1, 0}, gvk::USAGE_DEFAULT, gvk::BIND_SHADER_RESOURCE, 0, 0};
        const gvk::Texture3DDesc volume{4, 4, 4, 1, gvk::FORMAT_R32G32B32A32_FLOAT, gvk::USAGE_DEFAULT, gvk::BIND_SHADER_RESOURCE, 0, 0};
        const gvk::SubresourceData of_picture{pixels.data(), width * u32(sizeof(Fvector4)), 0};
        const gvk::SubresourceData of_volume{stream.data(), 4 * sizeof(Fvector4), 16 * sizeof(Fvector4)};
        gvk::Texture2D* flat_one = nullptr;
        gvk::Texture3D* deep_one = nullptr;
        CHECK(gvk::Succeeded(HW.pDevice->CreateTexture2D(&picture, &of_picture, &flat_one)) && gvk::Succeeded(HW.pDevice->CreateTexture3D(&volume, &of_volume, &deep_one)));
        scene = flat_one;
        air = deep_one;
        CHECK(gvk::Succeeded(HW.pDevice->CreateShaderResourceView(scene, nullptr, &around.scene)));
        CHECK(gvk::Succeeded(HW.pDevice->CreateShaderResourceView(air, nullptr, &around.air)));
    }
    ~Pictures()
    {
        _RELEASE(around.scene);
        _RELEASE(around.air);
        _RELEASE(scene);
        _RELEASE(air);
    }
};

struct OnBoth
{
    tests::RenderDevice device{[](gvk::DeviceCreateInfo& info) {
        info.validation = true;
        info.log = [](const char* line) {
            printf("    %s\n", line);
            complaints += std::string_view(line).contains("[validation]");
        };
    }};
    Shaders shaders;
    EffectCard card;
    std::shared_ptr<const Body> body; // what the effect is on

    OnBoth()
    {
        complaints = 0;
        if (HW.pDevice)
            CHECK(card.Create(std::ref(shaders)));
    }
    ~OnBoth() { card.Destroy(); }

    // Three models of two parts each: every record is an instance of the model it names, in the room of that model.
    void check_meshes(const card::Sight& sight, const std::vector<Record>& found)
    {
        struct Draw
        {
            u32 light[3];
            float fade, seconds;
            u32 models, unused[2];
        };
        constexpr u32 models = 3, behind = 5, words = sizeof(xray::render::MeshInstance) / sizeof(u32);
        const Draw draw{{1, 2, 3}, 1, 0.5f, models, {}};
        gvk::BufferDesc desc{};
        desc.ByteWidth = sizeof(draw);
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = sizeof(draw);
        const gvk::SubresourceData data{&draw, 0, 0};
        gvk::Buffer* buffer = nullptr;
        gvk::ShaderResourceView* draws = nullptr;
        CHECK(gvk::Succeeded(HW.pDevice->CreateBuffer(&desc, &data, &buffer)) && gvk::Succeeded(HW.pDevice->CreateShaderResourceView(buffer, nullptr, &draws)));
        CHECK(sight.drawings.size() == 1);
        const u32 room = sight.drawings[0].room;
        EffectCard::Words made;
        CHECK(made.reserve(device.context, (behind + room * models) * words));
        const EffectCard::MeshDrawing drawing{0, models, 0};
        std::vector<EffectCard::MeshPart> parts;
        for (u32 model = 0; model < models; ++model)
            for (u32 part = 0; part < 2; ++part)
                parts.push_back({0, model, 30 + part, 100 * model, 7});
        CHECK(card.ReserveMeshDraws(device.context, u32(parts.size())));
        for (u32 frame = 0; frame < 3; ++frame) // what an earlier frame counted is not in the next
            CHECK(card.ExpandMeshes(device.context, sight, {&drawing, 1}, parts, draws, made.write, behind));
        const std::vector<u32> args = read_back(device.context, card.MeshArguments(), u32(parts.size()) * 5);
        const std::vector<u32> instances = read_back(device.context, made.buffer, (behind + room * models) * words);
        for (u32 model = 0; model < models; ++model)
        {
            std::vector<Fvector> expected, there;
            for (const Record& record : found)
                if (record.cells[14] == model)
                    expected.push_back(record.place());
            for (u32 part = 0; part < 2; ++part)
            {
                const u32* const own = args.data() + (model * 2 + part) * 5;
                CHECK(own[0] == 30 + part && own[1] == expected.size() && own[2] == 100 * model && own[3] == 7 && !own[4], "%u %u %u %u %u, not %zu instances",
                    own[0], own[1], own[2], own[3], own[4], expected.size());
            }
            const u32 count = std::min<u32>(args[size_t(model) * 10 + 1], room);
            for (u32 i = 0; i < count; ++i)
            {
                xray::render::MeshInstance instance;
                std::memcpy(&instance, instances.data() + size_t(behind + model * room + i) * words, sizeof(instance));
                there.push_back({instance.world[0].w, instance.world[1].w, instance.world[2].w});
                CHECK(instance.light[0] == 1 && instance.light[2] == 3);
            }
            const auto less = [](const Fvector& a, const Fvector& b) { return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z); };
            std::ranges::sort(expected, less);
            std::ranges::sort(there, less);
            CHECK(std::ranges::equal(expected, there, [](const Fvector& a, const Fvector& b) { return a.distance_to(b) < 1e-5f; }));
        }
        _RELEASE(draws);
        _RELEASE(buffer);
    }

    // A quad of the card begins and ends where the same one of the processor does, as wide and as far along the texture.
    void check_ribbons(const Show& plain, const Show& made)
    {
        const card::Sight& sight = made.sight();
        const auto ribbons = plain.drawn(Shown::Ribbon);
        const auto points = plain.records(Shown::Ribbon);
        CHECK(!ribbons.empty() && made.drawn(Shown::Ribbon).size() == ribbons.size() && sight.drawings.size() == ribbons.size());
        if (sight.drawings.size() != ribbons.size() || made.drawn(Shown::Ribbon).size() != ribbons.size())
            return;
        std::vector<u32> draw_words;
        std::vector<EffectCard::RibbonDrawing> drawings;
        constexpr u32 behind = 7, words = 36;
        u32 quads = 0, args_count = 0;
        for (u32 i = 0; i < ribbons.size(); ++i)
        {
            const u32 one = std::bit_cast<u32>(1.f);
            draw_words.insert(draw_words.end(), {one, one, one, 0, 1, 0, one, one});
            const EffectCard::RibbonDrawing& it = drawings.emplace_back(i, i, quads, RibbonShape(made.drawn(Shown::Ribbon)[i].renderer->settings));
            quads += EffectCard::QuadsOf(sight.drawings[i], it.shape);
            args_count += EffectCard::RibbonDrawsOf(EffectCard::QuadsOf(sight.drawings[i], it.shape));
        }
        gvk::BufferDesc desc{};
        desc.ByteWidth = u32(draw_words.size() * sizeof(u32));
        desc.Usage = gvk::USAGE_DEFAULT;
        desc.BindFlags = gvk::BIND_SHADER_RESOURCE;
        desc.MiscFlags = gvk::RESOURCE_MISC_BUFFER_STRUCTURED;
        desc.StructureByteStride = 32;
        const gvk::SubresourceData data{draw_words.data(), 0, 0};
        gvk::Buffer* buffer = nullptr;
        gvk::ShaderResourceView* draws = nullptr;
        CHECK(gvk::Succeeded(HW.pDevice->CreateBuffer(&desc, &data, &buffer)) && gvk::Succeeded(HW.pDevice->CreateShaderResourceView(buffer, nullptr, &draws)));
        EffectCard::Words vertices;
        CHECK(vertices.reserve(device.context, (behind + quads) * words) && card.ReserveRibbonDraws(device.context, args_count));
        const EffectCard::Eye eye{made.eye(), made.size_at_one(), made.forward(), 0};
        for (u32 frame = 0; frame < 2; ++frame)
            CHECK(card.ExpandRibbons(device.context, sight, drawings, u32(ribbons.size()), eye, draws, vertices.write, behind));
        const std::vector<u32> args = read_back(device.context, card.RibbonArguments(), args_count * 5);
        const std::vector<float> made_of = [&] {
            const std::vector<u32> bits = read_back(device.context, vertices.buffer, (behind + quads) * words);
            std::vector<float> numbers(bits.size());
            std::memcpy(numbers.data(), bits.data(), bits.size() * sizeof(u32));
            return numbers;
        }();
        u32 arg = 0;
        for (u32 i = 0; i < ribbons.size(); ++i)
        {
            const Drawn& of = ribbons[i];
            const u32 room = EffectCard::QuadsOf(sight.drawings[i], drawings[i].shape);
            u32 count = 0;
            for (u32 before = 0; before < room; before += EffectCard::quads_in_piece, ++arg)
            {
                CHECK(args[arg * 5 + 1] == 1 && args[arg * 5 + 3] == (behind + drawings[i].first + before) * 4);
                count += args[arg * 5] / 6;
            }
            printf("    ribbons %u: %u quads on the processor, %u on the card, room for %u\n", i, of.count, count, room);
            if (!drawings[i].shape.steps)
            {
                CHECK(std::abs(float(count) - float(of.count)) <= float(of.count) * 0.02f + 1);
                continue;
            }
            CHECK(count == of.count);
            u32 wrong = 0;
            for (u32 k = 0; k < std::min(count, of.count); ++k)
            {
                const RibbonQuad quad = plain.quads()[of.first + k];
                const float* const own = made_of.data() + size_t(behind + drawings[i].first + k) * words;
                for (const u32 side : {0, 1})
                {
                    if (side ? quad.step + 1 != quad.steps : quad.step != 0)
                        continue;
                    const Record& point = points[quad.point + side];
                    for (const u32 corner : {0, 1})
                    {
                        const float* const vertex = own + (side * 2 + corner) * 9;
                        const float far = Fvector{vertex[0], vertex[1], vertex[2]}.distance_to(point.place()), along = point.number(10);
                        wrong += std::abs(far - point.number(3) * 0.5f) > 2e-3f || std::abs(vertex[4] - along) > 4e-3f * std::max(1.f, std::abs(along));
                    }
                }
            }
            CHECK(!wrong, "%u corners of %u quads are elsewhere", wrong, count);
        }
        _RELEASE(draws);
        _RELEASE(buffer);
    }

    // Of each cell at its own place.
    void compare_cells(const Show& plain, const Show& made, const Shown shown, const float tolerance)
    {
        const card::Sight& sight = made.sight();
        const std::vector<u32> records = read_back(device.context, card.Records().buffer, sight.records * cells_in_record);
        const auto drawn = plain.drawn(shown), on_card = made.drawn(shown);
        CHECK(drawn.size() == on_card.size() && !drawn.empty(), "%zu and %zu", drawn.size(), on_card.size());
        const std::span<const Cell> cells = cells_of(shown);
        for (size_t i = 0; i < drawn.size(); ++i)
        {
            const card::Drawing& drawing = sight.drawings[on_card[i].drawing];
            const u32* const expected = plain.records(shown)[drawn[i].first].cells.data();
            const u32* const found = records.data() + size_t(drawing.records) * cells_in_record;
            CHECK(size_t(drawing.room) * cells.size() == drawn[i].count * cells_in_record, "%u and %u", drawing.room, drawn[i].count);
            u32 wrong = 0;
            float greatest = 0;
            for (u32 word = 0; word < drawing.room * cells.size(); ++word)
            {
                const bool is_whole = cells[word % cells.size()].what == Cell::Whole;
                for (const u32 shift : {0, 16})
                {
                    const auto number = [&](const u32 bits) { return is_whole ? std::bit_cast<float>(bits) : half_of(bits >> shift & 0xffff); };
                    const float a = number(expected[word]), b = number(found[word]);
                    greatest = std::max(greatest, std::abs(a));
                    if (std::abs(a - b) > tolerance * std::max(1.f, std::abs(a)) && !wrong++)
                        printf("    word %u of cell %zu: %g and %g\n", word % u32(cells.size()), word / cells.size(), a, b);
                }
            }
            printf("    %u cells, the greatest number %g\n", drawing.room, greatest);
            CHECK(!wrong && greatest > 0, "%u numbers of %u cells are not the same", wrong, drawing.room);
        }
        CHECK(!complaints, "%u complaints about the use of Vulkan", complaints);
    }

    // The effect's text names its target TARGET. What is drawn after so many ticks is the same, and as many. Such a share may
    // differ: a picture finds a surface a tick sooner or later than the world does.
    void compare(const std::string_view text, const u32 ticks, const Viewer& viewer = {}, const float tolerance = 2e-3f, const Shown shown = Shown::Sprites,
        const Pictures* const pictures = nullptr, const float may_differ = 0)
    {
        if (!HW.pDevice)
        {
            printf("    no video card: nothing is compared\n");
            return;
        }
        const auto on = [&](const std::string_view target) {
            std::string made(uses);
            for (size_t at = 0; at < text.size();)
            {
                const size_t next = text.find("TARGET", at);
                made += text.substr(at, next == text.npos ? text.npos : next - at);
                if (next == text.npos)
                    break;
                made += target;
                at = next + 6;
            }
            return made;
        };
        // What the card still has to tell of the last comparison is nothing to this one.
        card::Keeper last;
        card.Hear(device.context, last);
        Stage_of processor(on("processor")), other(on("card"));
        card.Surround(pictures ? pictures->around : EffectCard::Surroundings{});
        const Start start{.place = {.position = {1, 2, 3}}, .seed = 77, .body = body};
        const Handle here = processor.player.play("tested", start), there = other.player.play("tested", start);
        for (u32 tick = 0; tick < ticks; ++tick)
        {
            const Moment moment{.dt = 1.f / 60.f, .viewer = viewer};
            processor.player.tick(moment);
            other.player.tick(moment);
            card.Hear(device.context, other.player.keeper());
            CHECK(card.Run(device.context, other.player.keeper()));
        }
        Show plain, made;
        plain.make(processor.player, viewer);
        made.make(other.player, viewer);
        CHECK(card.Look(device.context, made.sight()));

        if (shown == Shown::Ribbon)
        {
            check_ribbons(plain, made);
            CHECK(!complaints, "%u complaints about the use of Vulkan", complaints);
            return;
        }
        if (effects::is_of_cells(shown))
            return compare_cells(plain, made, shown, tolerance);
        const auto drawn = plain.drawn(shown);
        std::vector<Record> expected;
        for (const Drawn& one : drawn)
            expected.insert(expected.end(), plain.records(shown).begin() + one.first, plain.records(shown).begin() + one.first + one.count);
        std::vector<Record> found;
        const card::Sight& sight = made.sight();
        const std::vector<u32> seen = read_back(device.context, card.Seen().buffer, u32(sight.drawings.size()));
        const std::vector<u32> records = read_back(device.context, card.Records().buffer, sight.records * cells_in_record);
        const std::vector<u32> keys = read_back(device.context, card.Keys().buffer, sight.keys * 2);
        const auto take = [&](const u32 at) { std::memcpy(&found.emplace_back(), records.data() + size_t(at) * cells_in_record, sizeof(Record)); };
        for (u32 i = 0; i < sight.drawings.size(); ++i)
        {
            const card::Drawing& drawing = sight.drawings[i];
            if (!drawing.sorted)
            {
                for (u32 k = 0; k < seen[i]; ++k)
                    take(drawing.records + k);
                continue;
            }
            // By the drawing and the depth, the farthest first, those who are not seen behind all others.
            const u32* const own = keys.data() + size_t(drawing.keys) * 2;
            const u32 nobody = (1u << card::depth_bits) - 1;
            for (u32 k = 0; k < drawing.room; ++k)
            {
                CHECK(own[k * 2] >> card::depth_bits == i && (!k || own[k * 2 - 2] <= own[k * 2]), "%u of %u", k, drawing.room);
                CHECK(((own[k * 2] & nobody) != nobody) == (k < seen[i]));
                if (k < seen[i])
                    take(own[k * 2 + 1]);
            }
        }
        if (shown == Shown::Mesh)
            check_meshes(sight, found);
        printf("    %zu and %zu are seen of %u\n", expected.size(), found.size(), processor.player.particles_of(here));
        CHECK(expected.size() == found.size(), "%zu on the processor, %zu on the card", expected.size(), found.size());
        CHECK(other.player.particles_of(there) >= processor.player.particles_of(here));
        if (expected.size() != found.size())
            return;
        // One near the other for each of them, whatever their order is.
        const auto first_axis = [](const Record& record) { return cell(record, 0); };
        const auto place = [](const Record& record) { return std::array{cell(record, 0), cell(record, 1), cell(record, 2)}; };
        std::ranges::sort(expected, {}, place);
        std::ranges::sort(found, {}, place);
        u32 wrong = 0;
        for (size_t i = 0; i < expected.size(); ++i)
        {
            bool is_same = false;
            const float at = first_axis(expected[i]);
            for (size_t k = size_t(std::ranges::lower_bound(found, at - tolerance, {}, first_axis) - found.begin());
                 k < found.size() && first_axis(found[k]) <= at + tolerance && !is_same; ++k)
            {
                is_same = true;
                for (u32 which = 0; which < 3; ++which)
                    is_same &= std::abs(cell(expected[i], which) - cell(found[k], which)) <= tolerance;
                for (u32 which = 4; which < cells_in_record; ++which)
                    for (const u32 shift : {0, 16})
                    {
                        const float a = half_of(expected[i].cells[which] >> shift & 0xffff), b = half_of(found[k].cells[which] >> shift & 0xffff);
                        is_same &= !(std::abs(a - b) > tolerance * std::max(1.f, std::abs(a)));
                    }
            }
            if (!is_same && !wrong++)
                for (const Record* const one : {&expected[i], &found[i]})
                {
                    printf("    %g %g %g:", cell(*one, 0), cell(*one, 1), cell(*one, 2));
                    for (u32 which = 4; which < cells_in_record; ++which)
                        printf(" %g %g", half_of(one->cells[which] & 0xffff), half_of(one->cells[which] >> 16));
                    printf("\n");
                }
        }
        CHECK(float(wrong) <= may_differ * float(expected.size()), "%u of %zu are not the same", wrong, expected.size());
        CHECK(!complaints, "%u complaints about the use of Vulkan", complaints);
    }
};
} // namespace

TEST(effects_card, a_fountain)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter drops {
        target = "TARGET"
        most = 3000
        emitter.update { spawn_rate(per_second = 2000) spawn_burst(count = 100, at = 0.1) }
        particle.spawn {
            particle.lifetime = random(0.2, 0.7)
            particle.position += random_in_ball() * 0.3
            particle.velocity = random_direction() * 3 + (0, 5, 0)
            particle.color = (1, 0.5, 0.2, 1)
        }
        particle.update {
            gravity()
            drag(amount = 0.5)
            particle.color.a = curve cubic (particle.normalized_age) { 0: 0, 0.2: 1, 1: 0 }
            particle.size = lerp(0.2, 1, particle.normalized_age)
        }
        sprites { sort = none }
    }
}
)", 60);
}

TEST(effects_card, meshes)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter shells {
        target = "TARGET"
        most = 400
        emitter.update { spawn_rate(per_second = 60) }
        particle.spawn {
            particle.lifetime = random(1.5, 2.5)
            particle.velocity = random_in_cone((0, 1, 0), 30) * random(3, 5)
            particle.orientation = turn_about(random_direction(), random(0, 6.28))
            particle.scale = (1, 1, 1) * random(0.7, 1.4)
            particle.mesh = int(random(0, 3))
        }
        particle.update { gravity() }
        mesh { models = "a, b, c" }
    }
}
)", 60, {}, 2e-3f, Shown::Mesh);
}

TEST(effects_card, surfaces)
{
    // Its places do not hang on the particle's number alone, as those of a skin do not.
    struct Ball final : Body
    {
        void feel(const Question& question) const override
        {
            for (u32 lane = 0; lane < question.lanes; ++lane)
            {
                const float turn = std::floor(question.arguments[0][lane] * 1024) * 0.1f;
                const float answers[]{std::cos(turn), std::sin(turn), 5, std::cos(turn), std::sin(turn), 0, 3, turn, 0};
                for (u32 i = 0; i < std::size(answers); ++i)
                    if (question.answers[i])
                        question.answers[i][lane] = answers[i];
            }
        }
    };
    OnBoth both;
    both.body = std::make_shared<Ball>();
    both.compare(R"(
effect tested {
    emitter on_the_square {
        target = "TARGET"
        most = 500
        emitter.update { spawn_burst(count = 300) }
        particle.spawn { particle.lifetime = 100 place_on_model(model = "square", out = 0.25) particle.velocity = particle.normal }
        sprites { sort = none }
    }
    emitter on_the_ball {
        target = "TARGET"
        most = 1000
        emitter.update { spawn_burst(count = 700) }
        particle.spawn { particle.lifetime = 100 place_on_body(out = 0.1) }
        particle.update { hold_to_body(out = 0.1) }
        sprites { sort = none }
    }
}
)", 20, {}, 2e-3f, Shown::Sprites, nullptr, 3e-3f);
}

TEST(effects_card, ribbons)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter trails {
        target = "TARGET"
        most = 3000
        emitter.update { spawn_rate(per_second = 2400) }
        particle.spawn {
            particle.lifetime = 100
            particle.ribbon = spawn.id % 37
            particle.ribbon_order = float(spawn.id) - 1000
            particle.ribbon_width = 0.1 + unit(particle.ribbon) * 0.2
            let turned = float(spawn.id / 37) * 0.3
            particle.position = (cos(turned), sin(turned), float(spawn.id / 37) * 0.1) + unit(particle.ribbon) * 3
        }
        ribbon { steps = 3 }
        ribbon { steps = 2 shape = tube turns = 5 mapped = metre tiles = 0.5 }
        ribbon { shape = cross turns = 2 }
    }
    emitter one {
        target = "TARGET"
        most = 200
        emitter.update { spawn_burst(count = 130) }
        particle.spawn { particle.lifetime = 100 particle.position = (float(spawn.index) * 0.1, sin(float(spawn.index)), 0) }
        ribbon { steps = 1 mapped = given }
    }
}
)", 60, Viewer{.position = {1, 2, -20}, .size_at_one = 0.8f}, 2e-3f, Shown::Ribbon);
}

// What is told in a tick is answered in it, by several at once.
TEST(effects_card, events)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter shells {
        target = "TARGET"
        most = 200
        emitter.update { spawn_rate(per_second = 60) life_cycle(loops = once, duration = 2) }
        particle.spawn { particle.lifetime = random(0.3, 0.6) particle.velocity = random_direction() * 4 }
        sprites { }
    }
    emitter sparks {
        target = "TARGET"
        most = 4000
        on death of shells (count = 7) {
            particle.lifetime = 0.7
            particle.position = event.position
            particle.size = 0.5 + spawn.index * 0.1
        }
        sprites { sort = none }
    }
}
)", 90);
}

// More than a page, and more than there was room for at first.
TEST(effects_card, a_crowd_grows_and_shrinks)
{
    OnBoth both;
    constexpr std::string_view crowd = R"(
effect tested {
    emitter many {
        target = "TARGET"
        most = 40000
        space = local
        emitter.update { spawn_rate(per_second = system.age * 40000) life_cycle(loops = once, duration = 1) }
        particle.spawn { particle.lifetime = random(0.2, 0.5) particle.position = random_in_ball() * 5 }
        particle.update { curl_noise(strength = 2, size = 3) }
        sprites { visible = particle.position.x > 0 }
    }
}
)";
    both.compare(crowd, 55);
    both.compare(crowd, 80);
}

TEST(effects_card, passes_after_the_update)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter some {
        target = "TARGET"
        most = 500
        emitter.update { spawn_burst(count = 300) }
        particle.spawn { particle.lifetime = 100 particle.position = random_in_ball() * 5 particle.velocity = random_direction() }
        stage squeeze (repeat = 3) { particle.position = particle.position * 0.99 }
        stage cull { if particle.position.y > 3.5 { kill() } }
        sprites { align = velocity stretch = 0.1 facing = direction }
    }
}
)", 20);
}

// Those that are near are found by the cells they are in, of the emitter itself and of another one.
TEST(effects_card, neighbours)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter stones {
        target = "TARGET"
        most = 200
        emitter.update { spawn_burst(count = 150) }
        particle.spawn { particle.lifetime = 100 particle.position = random_in_ball() * 4 particle.velocity = random_direction() * 0.3 particle.weight = random(1, 2) }
        sprites { sort = none }
    }
    emitter some {
        target = "TARGET"
        most = 4000
        emitter.update { spawn_burst(count = 3000) }
        particle.spawn { particle.lifetime = 100 particle.position = random_in_ball() * 4 particle.met = 0.0 particle.weighed = 0.0 particle.all = 0.0 particle.push = (0, 0, 0) }
        particle.update { particle.met = 0.0 particle.weighed = 0.0 particle.all = 0.0 }
        stage count (pairs = 0.5) { particle.met += 1 }
        stage aside (pairs = 0.3, repeat = 2) { particle.push += (particle.position - other.position) * 0.02 }
        stage go { particle.position += particle.push particle.push = (0, 0, 0) }
        stage hit (pairs = 0.8, of = stones) { particle.weighed += other.weight }
        stage sum (pairs = 0, of = stones) { particle.all += 1 }
        sprites { sort = none size = (particle.met * 0.01, particle.weighed * 0.1) color = (particle.all * 0.001, 0, 0, 1) }
    }
}
)", 6, {}, 4e-3f, Shown::Sprites, nullptr, 2e-3f);
}

// The cells of a grid: their neighbours, what lies between them, what is poured into them, passes in two colours, all
// edges, solid and flat ones, turned with the effect or not.
constexpr std::string_view cells_text = R"(
effect tested {
    grid air {
        target = "TARGET"
        SPACE
        cells = CELLS
        extent = EXTENT
        edge = EDGE
        cell.spawn {
            cell.heat = sin(cell.position.x * 2) + cos(cell.position.z * 1.5) + cell.index.y * 0.1
            cell.flow = (cos(cell.position.z), 0.2, sin(cell.position.x)) * 2
            cell.mass = 0
            cell.press = 0
        }
        stage take {
            cell.mass = cell.mass * 0.9 + cell.poured.mass
            cell.flow += cell.poured.flow
        }
        stage carry {
            let from = cell.position - cell.flow * engine.dt * 4
            cell.heat = sample(heat, from, held = sample(heat, from) * 1.3 - 0.1)
            cell.flow = sample(flow, from)
        }
        stage press (repeat = 7) {
            let around = beside(press, 1) + beside(press, -1) + beside(press, 0, 0, 1) + beside(press, 0, 0, -1) UP
            cell.press = (around - cell.heat * 0.1) / COUNT
        }
        stage relax (repeat = 4, in_place = true) {
            let mine = (cell.index.x + cell.index.y + cell.index.z + stage.turn) % 2 < 0.5
            cell.mass = mine ? lerp(cell.mass, (beside(mass, 1) + beside(mass, -1)) / 2, 0.3) : cell.mass
        }
        cell.update { cell.heat += cell_at(press, cell.index.x + 1, cell.index.y, cell.index.z - 2) * 0.01 }
        sprites { sort = none size = 0.1 color = (cell.heat, cell.press, cell.mass, 1) material = (cell.flow, 0) }
    }
    emitter dust {
        target = "TARGET"
        most = 500
        emitter.update { spawn_rate(per_second = 6000) }
        particle.spawn {
            particle.lifetime = 100
            particle.position = engine.position + random_in_ball() * 1.5
            particle.velocity = (0, 0, 0)
            particle.warm = 0.0
        }
        particle.update {
            pour(air.mass, 0.5, particle.position)
            pour(air.flow, (0.02, 0.01, 0), particle.position)
        }
        stage follow {
            particle.warm = sample(air.heat, particle.position)
            particle.position += sample(air.flow, particle.position) * engine.dt * 0.1
        }
        sprites { sort = none size = 0.1 color = (particle.warm * 0.1, 0, 0, 1) }
    }
}
)";

TEST(effects_card, grids)
{
    OnBoth both;
    struct Kind
    {
        const char *space, *cells, *extent, *edge, *up, *count;
    };
    for (const Kind& kind : {Kind{"space = local", "(16, 12, 20)", "(4, 3, 5)", "clamp", "+ beside(press, 0, 1) + beside(press, 0, -1)", "6"},
             Kind{"space = world", "(16, 12, 20)", "(4, 3, 5)", "nothing", "+ beside(press, 0, 1) + beside(press, 0, -1)", "6"},
             Kind{"space = world", "(32, 24)", "(4, 3)", "wrap", "", "4"}})
    {
        std::string text(cells_text);
        const auto replace = [&](const std::string_view what, const char* with) { text.replace(text.find(what), what.size(), with); };
        replace("SPACE", kind.space);
        replace("CELLS", kind.cells);
        replace("EXTENT", kind.extent);
        replace("EDGE", kind.edge);
        replace("UP", kind.up);
        replace("COUNT", kind.count);
        both.compare(text, 5, {}, 4e-3f, Shown::Sprites, nullptr, 2e-3f);
    }
}

// Two numbers of a cell share a word: whatever a pass writes of them, the other one stays.
TEST(effects_card, halves_of_cells)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    grid cells {
        target = "TARGET"
        cells = (16, 12, 8)
        extent = (4, 3, 2)
        halves = "a, b, c, d, e"
        at = (0.3, -1, 0)
        cell.spawn {
            cell.a = cell.index.x * 0.1
            cell.b = cell.index.y * 0.1
            cell.c = (cell.index.z * 0.1, 1, 2)
            cell.d = 0.5
            cell.e = cell.in_level
        }
        cell.update { cell.e += 0.25 }
        stage spread {
            cell.b = sample(b, cell.position + (0.1, 0.05, 0.02), held = 0.42)
            let of_a = beside(a, 1, 0, 0) + beside(a, -1, 0, 0)
            cell.a = of_a * 0.25 + sample(a, cell.position + (0.03, 0.02, 0.1)) * 0.5
        }
        stage first { cell.a = cell.a * 0.9 + 0.1 + cell.poured.a }
        stage second { cell.b = cell.b * 0.9 + 0.2 + cell.poured.b }
        stage lots (repeat = 3) { cell.c = (beside(c, 0, 0, 1).x, beside(c, 0, 0, 1).y * 0.9, cell.d) }
        stage last { cell.d = cell.d * 0.5 + cell.e }
        sprites { sort = none material = (cell.a, cell.b, cell.c.x, cell.c.y) color = (cell.c.z, cell.d, cell.e, 1) }
    }
    emitter pours {
        target = "TARGET"
        emitter.update { spawn_rate(per_second = 200) }
        particle.spawn {
            particle.lifetime = 0.2
            place_in_ball(radius = 0.8)
            pour(cells.a, 0.5, particle.position)
            pour(cells.b, 0.25, particle.position)
        }
        sprites { sort = none }
    }
}
)", 9, {}, 6e-3f);
}

// Each keeps the numbers of others: a rope holds together, and what follows somebody finds him.
TEST(effects_card, fluids)
{
    OnBoth both;
    printf("    gas\n");
    // Where the way of the gas ends on a face of a cell, the last digit says which cells its numbers are held between.
    both.compare(R"(
use "library/fluids.effect"
effect tested {
    grid gas_far like gas_far { target = "TARGET" cells = (8, 16, 8) extent = (2, 4, 2) }
    grid gas like gas {
        target = "TARGET"
        cells = (16, 32, 16)
        extent = (2, 4, 2)
        cell.spawn { solid_ball(center = (0.2, 0, 0), radius = 0.3) }
        stage feed {
            gas_ball(center = (0, -1.5, 0), radius = 0.4, smoke = 1, fuel = 1, heat = 0.5, push = (0.5, 1, 0))
            gas_stir(strength = 0.5)
        }
        sprites { sort = none material = (cell.smoke, cell.heat, cell.flow.x, cell.flow.y) }
    }
    emitter sparks {
        target = "TARGET"
        emitter.update { spawn_rate(per_second = 200) }
        particle.spawn { particle.lifetime = 1 place_in_ball(radius = 0.3) particle.position += (0, -1.5, 0) }
        particle.update { carried_by_gas() pour_gas(smoke = 0.5) }
        sprites { sort = none }
    }
}
)", 40, {}, 1e-2f, Shown::Sprites, nullptr, 5e-3f);
    printf("    shallow water\n");
    both.compare(R"(
use "library/fluids.effect"
effect tested {
    grid water like water {
        target = "TARGET"
        cells = (64, 32)
        extent = (16, 8)
        cell.spawn {
            cell.bottom = cell.index.x > 40 ? 0.3 : 0
            cell.depth = cell.index.x < 16 ? 1 : 0
        }
        sprites { sort = none material = (cell.depth, cell.bottom, cell.flow.x, cell.foam) }
    }
}
)", 60, {}, 1e-2f);
    printf("    a liquid\n");
    both.compare(R"(
use "library/fluids.effect"
effect tested {
    grid liquid like liquid { target = "TARGET" cells = (16, 16, 16) extent = (2, 2, 2) }
    emitter drops like drops {
        target = "TARGET"
        most = 4096
        emitter.update { spawn_burst(count = 4096) }
        particle.spawn { particle.position = engine.position + random((-1, -0.5, -1), (0, 0.5, 1)) }
        sprites { sort = none material = (particle.velocity, 0) }
    }
}
)", 20, {}, 2e-2f, Shown::Sprites, nullptr, 0.01f);
    printf("    ripples\n");
    both.compare(R"(
use "library/fluids.effect"
effect tested {
    grid ripples like ripples {
        target = "TARGET"
        cells = (64, 64)
        extent = (4, 4)
        sprites { sort = none material = (cell.height * 100, cell.speed, 0, 0) }
    }
    emitter feet {
        target = "TARGET"
        emitter.update { spawn_rate(per_second = 30) }
        particle.spawn {
            particle.lifetime = 0.1
            place_in_box(size = (3, 0, 3))
            pour(ripples.height, 0.02, particle.position)
        }
    }
}
)", 60, {}, 5e-3f);
}

TEST(effects_card, cells_are_shown)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    grid smoke {
        target = "TARGET"
        space = local
        cells = (16, 8, 12)
        extent = (2, 1, 1.5)
        cell.spawn { cell.dense = saturate(1 - length(cell.position)) }
        cell.update { cell.dense += 0.01 }
        volume { density = cell.dense * 3 glow = (cell.dense * 5, 0.25, 0) color = (0.5, 0.25, 0.125, 1) visible = cell.index.x > 2 }
    }
}
)", 5, {}, 2e-3f, Shown::Volume);
    both.compare(R"(
effect tested {
    grid cloth {
        target = "TARGET"
        cells = (24, 16)
        extent = (3, 2)
        cell.spawn { cell.up = sin(cell.position.x * 3) * 0.2 }
        cell.update { cell.up += 0.01 }
        sheet { offset = (0, cell.up, 0) color = (0.5, 0.25, 0.125, 1) visible = cell.index.x > 2 || cell.index.z > 3 }
    }
}
)", 5, {}, 2e-3f, Shown::Sheet);
}

// How long a tick of a gas of 64 x 64 x 64 cells takes on either side.
TEST(effects_card, the_speed_of_gas)
{
    OnBoth both;
    if (!HW.pDevice)
        return;
    for (const std::string_view target : {"processor", "card"})
    {
        Stage_of stage(std::format(R"(
use "library/fluids.effect"
effect tested {{
    grid gas_far like gas_far {{ target = {0} cells = (32, 32, 32) extent = (4, 4, 4) }}
    grid gas like gas {{
        target = {0}
        cells = (64, 64, 64)
        extent = (4, 4, 4)
        stage feed {{ gas_ball(center = (0, -1.5, 0), radius = 0.4, smoke = 1, heat = 0.5) }}
        sprites {{ sort = none material = (cell.smoke, cell.heat, 0, 0) }}
    }}
}}
)",
            target));
        const Handle playing = stage.player.play("tested", {});
        const auto run = [&](const u32 ticks) {
            for (u32 tick = 0; tick < ticks; ++tick)
            {
                stage.player.tick({.dt = 1.f / 60.f});
                if (target == "processor")
                    continue;
                both.card.Hear(both.device.context, stage.player.keeper());
                CHECK(both.card.Run(both.device.context, stage.player.keeper()));
            }
            if (target == "processor")
                return;
            Show made;
            made.make(stage.player, {});
            CHECK(both.card.Look(both.device.context, made.sight()));
            read_back(both.device.context, both.card.Seen().buffer, 1);
        };
        run(20);
        CHECK(stage.player.particles_of(playing) == 64 * 64 * 64 + 32 * 32 * 32, "%u", stage.player.particles_of(playing));
        const auto begin = std::chrono::steady_clock::now();
        run(target == "card" ? 200 : 40);
        const double spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
        printf("    64 x 64 x 64 on the %s: %.3f ms a tick\n", std::string(target).c_str(), spent / (target == "card" ? 200 : 40));
    }
}

TEST(effects_card, links)
{
    OnBoth both;
    both.compare(R"(
effect tested {
    emitter leaders {
        target = "TARGET"
        most = 100
        emitter.update { spawn_burst(count = 80) }
        particle.spawn { particle.lifetime = 100 particle.position = random_in_ball() * 4 particle.velocity = random_direction() * 2 }
        sprites { sort = none }
    }
    emitter rope {
        target = "TARGET"
        most = 1000
        emitter.update { spawn_burst(count = 700) }
        particle.spawn {
            particle.lifetime = 100
            particle.before = spawn.index % 20 > 0 ? spawn.id - 1 : -1
            particle.after = spawn.index % 20 < 19 ? spawn.id + 1 : -1
            particle.leader = spawn.index % 100
            particle.position = random_in_ball() * 0.1 + (float(spawn.index % 20) * 0.1, float(spawn.index / 20) * 0.1, 0)
        }
        particle.update { gravity() }
        stage hold (link = (before, after), repeat = 4) {
            let way = other.position - particle.position
            let far = max(length(way), 0.0001)
            particle.position += way * ((far - 0.1) / far * 0.4)
        }
        stage follow (link = leader, of = leaders) { particle.position += (other.position - particle.position) * 0.05 }
        sprites { sort = none }
    }
}
)", 20, {}, 4e-3f, Shown::Sprites, nullptr, 1e-2f);
}

// The floor as the last frame has shown it stands in for the floor of the world, and the air of the volume for its air.
TEST(effects_card, the_world_is_asked)
{
    OnBoth both;
    if (!HW.pDevice)
        return;
    const Pictures pictures({1, 4, -5}, {0, -0.6f, 1});
    both.compare(R"(
effect tested {
    emitter drops {
        target = "TARGET"
        most = 500
        emitter.update { spawn_burst(count = 300) }
        particle.spawn {
            particle.lifetime = 100
            particle.position += random_in_ball() * 0.5
            particle.velocity = random_direction() * 0.5
        }
        particle.update {
            gravity()
            collide(bounce = 0.5, friction = 0.2, passes = 1)
        }
        sprites { sort = none }
    }
}
)", 55, {}, 6e-2f, Shown::Sprites, &pictures, 0.1f);
    both.compare(R"(
effect tested {
    emitter dust {
        target = "TARGET"
        most = 500
        emitter.update { spawn_burst(count = 300) }
        particle.spawn { particle.lifetime = 100 particle.position += random_in_ball() }
        particle.update { in_air(share = 3, weather = 0) }
        sprites { sort = none }
    }
}
)", 30, {}, 2e-3f, Shown::Sprites, &pictures);
}
