// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
//
// Which chunks stand for the field from where the eye is, and the threads that mesh them. The levels nest round the eye:
// a chunk is split while it reaches into the ring of the level below. A chunk's children take its place when all of them
// are in; the chunks an edit touches change together, in one frame.
#include "vox_core.h"

#include <condition_variable>
#include <iterator>
#include <mutex>
#include <thread>
#include <unordered_map>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

namespace vox
{
namespace
{
constexpr float kDiagonalOf = 1.41421357f;
constexpr float kAhead = 0.25f; // of a chunk's side: how far past its ring a level is asked for

u64 key_of(u32 level, i32 x, i32 z) { return u64(level) << 48 | u64(u32(z)) << 24 | u64(u32(x)); }

struct Job
{
    Ref<Field> field;
    u64 key = 0;
    u32 level = 0;
    i32 x = 0, z = 0;
    u64 serial = 0;
    float order = 0.f; // smaller first
    Mesh mesh;
};

struct Node
{
    u32 level = 0;
    i32 x = 0, z = 0;
    u32 id = ~0u;           // the mesh drawn; ~0 while there is none
    bool empty = false;     // in, with nothing to draw
    u64 serial = 0;         // of the field its mesh shows
    u64 asked = 0;          // of the field asked for last
    u32 used = 0;           // the update that last wanted it
    u64 bytes = 0;
    std::unique_ptr<Mesh> next; // a newer mesh waiting for the rest of its change
    u64 next_serial = 0;
    bool ready() const { return id != ~0u || empty; }
};
} // namespace
} // namespace vox

using namespace vox;

struct vox_stream
{
    vox_stream_desc desc{};
    Ref<Field> field;
    u64 serial = 0;       // of the field
    u32 tick = 0, draw_serial = 0;
    float detail = 1.f;
    std::unordered_map<u64, Node> nodes;
    std::vector<u32> free_ids;
    u32 next_id = 0;
    std::vector<u32> draws, freed, last_draws;
    std::vector<vox_mesh> uploads;
    std::vector<std::unique_ptr<Mesh>> uploaded; // behind `uploads` until the next update
    std::vector<u64> changing;                   // the nodes of the change under way
    u64 changing_serial = 0;
    Ref<Field> pending_field; // the newest field, while an older change is under way
    vox_box pending_box{};
    bool pending_all = false;
    float eye[3]{};
    float over = 0.f;

    // Shared with the threads.
    std::mutex lock;
    std::condition_variable wake, finished;
    std::vector<std::unique_ptr<Job>> queue; // a heap, the first job in front
    std::vector<std::unique_ptr<Job>> done;
    std::vector<Job*> working; // in the threads' hands
    bool stop = false;
    std::vector<std::thread> threads;

    float side(u32 level) const { return float(kChunk << level) * field->desc.voxel; }
    float reach(u32 level) const { return float(kChunk) * 4.f * field->desc.voxel * detail * float(1u << level); }
    u32 top_level() const
    {
        const i32 chunks = std::max(field->nx, field->nz) / kChunk;
        return std::min<u32>(u32(std::bit_width(u32(std::max(chunks - 1, 0)))), VOX_MAX_LEVELS - 1);
    }

    static bool later(const std::unique_ptr<Job>& a, const std::unique_ptr<Job>& b) { return a->order > b->order; }

    void run()
    {
        SetThreadDescription(GetCurrentThread(), L"voxel mesher");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        std::unique_lock guard(lock);
        for (;;)
        {
            wake.wait(guard, [this] { return stop || !queue.empty(); });
            if (stop)
                return;
            std::pop_heap(queue.begin(), queue.end(), later);
            std::unique_ptr<Job> job = std::move(queue.back());
            queue.pop_back();
            working.push_back(job.get());
            guard.unlock();
            build_mesh(*job->field, job->level, job->x, job->z, desc.sky ? MeshSky : 0, job->mesh);
            job->mesh.vertices.shrink_to_fit();
            job->mesh.indices.shrink_to_fit();
            job->field = nullptr;
            guard.lock();
            std::erase(working, job.get());
            done.push_back(std::move(job));
            finished.notify_all();
        }
    }

    float distance(u32 level, i32 x, i32 z) const
    {
        const float s = side(level), ox = field->desc.origin[0], oz = field->desc.origin[2];
        const float dx = std::max({ox + float(x) * s - eye[0], eye[0] - ox - float(x + 1) * s, 0.f});
        const float dz = std::max({oz + float(z) * s - eye[2], eye[2] - oz - float(z + 1) * s, 0.f});
        return std::sqrt(dx * dx + dz * dz + over * over);
    }
    bool exists(u32 level, i32 x, i32 z) const
    {
        return x >= 0 && z >= 0 && ((x * kChunk) << level) < field->nx && ((z * kChunk) << level) < field->nz;
    }

    Node& node(u32 level, i32 x, i32 z)
    {
        Node& n = nodes[key_of(level, x, z)];
        n.level = level;
        n.x = x;
        n.z = z;
        return n;
    }

    void ask(Node& n, std::vector<std::unique_ptr<Job>>& out, bool urgent)
    {
        if (n.asked == serial && (n.ready() || n.serial != serial))
            return;
        n.asked = serial;
        auto job = std::make_unique<Job>();
        job->field = field;
        job->key = key_of(n.level, n.x, n.z);
        job->level = n.level;
        job->x = n.x;
        job->z = n.z;
        job->serial = serial;
        // An edit first; then what covers the most, then the nearest.
        job->order = (urgent ? -1e9f : 0.f) - float(n.level) * 1e6f + distance(n.level, n.x, n.z);
        out.push_back(std::move(job));
    }

    void drop_id(Node& n)
    {
        if (n.id == ~0u)
            return;
        freed.push_back(n.id);
        n.id = ~0u;
        n.bytes = 0;
    }

    u64 take(Node& n, std::unique_ptr<Mesh> mesh, u64 mesh_serial)
    {
        drop_id(n);
        n.serial = mesh_serial;
        n.empty = mesh->empty();
        if (n.empty)
            return 0;
        if (free_ids.empty())
            n.id = next_id++;
        else
        {
            n.id = free_ids.back();
            free_ids.pop_back();
        }
        n.bytes = mesh->vertices.size() * sizeof(vox_vertex) + mesh->indices.size() * sizeof(u16);
        uploads.push_back({n.id, n.level, n.x, n.z, mesh->vertices.data(), mesh->indices.data(), u32(mesh->vertices.size()),
            u32(mesh->indices.size()), mesh->box});
        uploaded.push_back(std::move(mesh));
        return n.bytes;
    }

    // Whether the node and all it stands for can be drawn; wants what is missing.
    void visit(u32 level, i32 x, i32 z, std::vector<std::unique_ptr<Job>>& jobs, std::vector<u32>& out, bool visible, bool& complete)
    {
        if (!exists(level, x, z))
            return;
        Node& n = node(level, x, z);
        n.used = tick;
        const float d = distance(level, x, z);
        const bool split = level > 0 && d < reach(level - 1);
        const bool soon = split || (level > 0 && d < reach(level - 1) + side(level - 1) * kAhead);
        if (!n.ready() || n.asked != n.serial)
            ask(n, jobs, false);
        const size_t from = out.size();
        bool children = split;
        if (soon)
        {
            bool all = true;
            for (i32 i = 0; i < 4; ++i)
            {
                const i32 cx = x * 2 + (i & 1), cz = z * 2 + (i >> 1);
                if (!exists(level - 1, cx, cz))
                    continue;
                bool part = true;
                visit(level - 1, cx, cz, jobs, out, visible && split, part);
                all &= part;
            }
            children = split && all;
            if (split && !all && !n.ready())
                children = true; // nothing coarser to show either: what there is
        }
        if (children)
        {
            complete = true;
            return;
        }
        out.resize(from);
        complete = n.ready();
        if (visible && n.id != ~0u)
            out.push_back(n.id);
    }

    void roots(std::vector<std::unique_ptr<Job>>& jobs, std::vector<u32>& out, bool& complete)
    {
        const u32 level = top_level();
        const i32 span = kChunk << level;
        complete = true;
        for (i32 z = 0; z * span < field->nz; ++z)
            for (i32 x = 0; x * span < field->nx; ++x)
            {
                bool part = true;
                visit(level, x, z, jobs, out, true, part);
                complete &= part;
            }
    }

    void post(std::vector<std::unique_ptr<Job>>& jobs)
    {
        if (jobs.empty())
            return;
        {
            std::lock_guard guard(lock);
            for (std::unique_ptr<Job>& j : jobs)
            {
                queue.push_back(std::move(j));
                std::push_heap(queue.begin(), queue.end(), later);
            }
        }
        jobs.size() == 1 ? wake.notify_one() : wake.notify_all();
        jobs.clear();
    }

    // The nodes a change of the field reaches: asked for again, the old meshes drawn until all the new ones are in.
    void begin_change(Ref<Field> next, const vox_box* box)
    {
        const bool same_grid = field && field->nx == next->nx && field->nz == next->nz &&
            !std::memcmp(&field->desc, &next->desc, sizeof(vox_desc));
        field = std::move(next);
        ++serial;
        if (!same_grid)
        {
            for (auto& [k, n] : nodes)
                drop_id(n);
            nodes.clear();
            changing.clear();
            std::lock_guard guard(lock);
            queue.clear();
            return;
        }
        std::vector<std::unique_ptr<Job>> jobs;
        changing.clear();
        changing_serial = serial;
        const float voxel = field->desc.voxel;
        for (auto& [k, n] : nodes)
        {
            // The cells a chunk reads before and after its own, the next level's included, and the sky near them: what a
            // change does to the sky farther off is too faint to mesh again for.
            const float s = side(n.level), margin = voxel * float(std::max(4 << n.level, 12));
            const float x0 = field->desc.origin[0] + float(n.x) * s - margin, z0 = field->desc.origin[2] + float(n.z) * s - margin;
            const bool touched = !box || (box->lo[0] <= x0 + s + 2.f * margin && box->hi[0] >= x0 && box->lo[2] <= z0 + s + 2.f * margin && box->hi[2] >= z0);
            if (!touched)
            {
                // The same matter under a newer field.
                if (n.asked + 1 == serial || n.asked == n.serial)
                {
                    const bool here = n.serial == n.asked;
                    n.asked = serial;
                    if (here)
                        n.serial = serial;
                }
                continue;
            }
            n.next.reset();
            if (n.ready())
            {
                changing.push_back(k);
                n.asked = 0;
                ask(n, jobs, true);
            }
            else
                n.asked = 0;
        }
        // A job of the field before whose chunk the change did not touch is as good as new: its serial is raised with it.
        {
            std::lock_guard guard(lock);
            for (std::unique_ptr<Job>& j : queue)
                retag(*j);
            for (Job* j : working)
                retag(*j);
            for (std::unique_ptr<Job>& j : done)
                retag(*j);
        }
        post(jobs);
    }
    void retag(Job& j)
    {
        const auto it = nodes.find(j.key);
        if (it != nodes.end() && it->second.asked == serial && j.serial + 1 == serial &&
            std::find(changing.begin(), changing.end(), j.key) == changing.end())
            j.serial = serial;
    }
};

vox_stream* vox_stream_create(const vox_stream_desc* desc)
{
    auto s = std::make_unique<vox_stream>();
    if (desc)
        s->desc = *desc;
    s->detail = std::max(s->desc.detail, 1.f);
    const u32 n = s->desc.threads ? s->desc.threads : std::clamp(std::thread::hardware_concurrency() / 3, 1u, 6u);
    for (u32 i = 0; i < n; ++i)
        s->threads.emplace_back([p = s.get()] { p->run(); });
    return s.release();
}

void vox_stream_destroy(vox_stream* s)
{
    if (!s)
        return;
    {
        std::lock_guard guard(s->lock);
        s->stop = true;
        s->queue.clear();
    }
    s->wake.notify_all();
    for (std::thread& t : s->threads)
        t.join();
    delete s;
}

void vox_stream_detail(vox_stream* s, float detail) { s->detail = std::max(detail, 1.f); }

void vox_stream_set(vox_stream* s, const vox_field* field, const vox_box* box)
{
    if (!field || field == s->field.get())
        return;
    Ref<Field> next = Ref<Field>::share(field);
    if (s->changing.empty() || !s->field)
    {
        s->begin_change(std::move(next), box);
        return;
    }
    // A change is under way: the newest field follows it, with all that changed since.
    if (!s->pending_field)
    {
        s->pending_all = !box;
        if (box)
            s->pending_box = *box;
    }
    else if (!box)
        s->pending_all = true;
    else
        for (int i = 0; i < 3; ++i)
        {
            s->pending_box.lo[i] = std::min(s->pending_box.lo[i], box->lo[i]);
            s->pending_box.hi[i] = std::max(s->pending_box.hi[i], box->hi[i]);
        }
    s->pending_field = std::move(next);
}

void vox_stream_update(vox_stream* s, const float eye[3], uint64_t upload_bytes, int wait, vox_frame* out)
{
    *out = {};
    // What the last frame named as freed may be handed out again.
    s->free_ids.insert(s->free_ids.end(), s->freed.begin(), s->freed.end());
    s->freed.clear();
    s->uploads.clear();
    s->uploaded.clear();
    if (!s->field)
        return;
    ++s->tick;
    std::copy_n(eye, 3, s->eye);
    s->over = std::max(eye[1] - (s->field->desc.origin[1] + float(s->field->hi) * s->field->desc.voxel / float(kUnit)), 0.f);

    u64 taken = 0;
    std::vector<std::unique_ptr<Job>> jobs, back;
    const auto collect = [&] {
        std::vector<std::unique_ptr<Job>> in;
        {
            std::lock_guard guard(s->lock);
            in.swap(s->done);
        }
        for (std::unique_ptr<Job>& j : in)
        {
            const auto it = s->nodes.find(j->key);
            if (it == s->nodes.end() || it->second.asked != j->serial)
                continue; // of a field or a place left behind
            Node& n = it->second;
            if (n.ready())
            {
                n.next = std::make_unique<Mesh>(std::move(j->mesh));
                n.next_serial = j->serial;
            }
            else if (wait || taken < upload_bytes)
                taken += s->take(n, std::make_unique<Mesh>(std::move(j->mesh)), j->serial);
            else
                back.push_back(std::move(j));
        }
        // The change under way: all of it at once.
        if (!s->changing.empty())
        {
            bool all = true;
            for (const u64 k : s->changing)
            {
                const auto it = s->nodes.find(k);
                all &= it == s->nodes.end() || it->second.next || it->second.serial == it->second.asked;
            }
            if (all)
            {
                for (const u64 k : s->changing)
                    if (const auto it = s->nodes.find(k); it != s->nodes.end() && it->second.next)
                        taken += s->take(it->second, std::move(it->second.next), it->second.next_serial);
                s->changing.clear();
                if (s->pending_field)
                {
                    const vox_box box = s->pending_box;
                    s->begin_change(std::exchange(s->pending_field, nullptr), s->pending_all ? nullptr : &box);
                }
            }
        }
    };
    const auto give_back = [&] {
        if (back.empty())
            return;
        std::lock_guard guard(s->lock);
        std::move(back.begin(), back.end(), std::back_inserter(s->done));
        back.clear();
    };

    collect();
    bool complete = true;
    for (;;)
    {
        s->draws.clear();
        s->roots(jobs, s->draws, complete);
        s->post(jobs);
        give_back();
        if (!wait)
            break;
        // Every chunk of the view, and the change under way.
        bool busy;
        {
            std::unique_lock guard(s->lock);
            busy = !s->queue.empty() || !s->working.empty() || !s->done.empty();
            if (busy)
                s->finished.wait(guard, [s] { return !s->done.empty(); });
        }
        if (!busy)
            break;
        collect();
    }

    // The chunks nobody wanted for a while go: a third over what the view holds stays for the way back.
    if (s->nodes.size() > s->draws.size() * 2 + 64 && s->tick % 16 == 0)
    {
        std::vector<std::pair<u32, u64>> old;
        for (const auto& [k, n] : s->nodes)
            if (n.used != s->tick && std::find(s->changing.begin(), s->changing.end(), k) == s->changing.end())
                old.push_back({n.used, k});
        const size_t keep = s->draws.size() / 3 + 32;
        if (old.size() > keep)
        {
            std::sort(old.begin(), old.end());
            for (size_t i = 0; i < old.size() - keep; ++i)
            {
                const auto it = s->nodes.find(old[i].second);
                s->drop_id(it->second);
                s->nodes.erase(it);
            }
        }
    }
    if (s->draws != s->last_draws)
    {
        s->last_draws = s->draws;
        ++s->draw_serial;
    }
    out->uploads = s->uploads.data();
    out->upload_count = u32(s->uploads.size());
    out->freed = s->freed.data();
    out->freed_count = u32(s->freed.size());
    out->draws = s->draws.data();
    out->draw_count = u32(s->draws.size());
    {
        std::lock_guard guard(s->lock);
        out->pending = u32(s->queue.size() + s->done.size() + s->working.size());
    }
    out->serial = s->draw_serial;
}

void vox_stream_morph(const vox_stream* s, float start[VOX_MAX_LEVELS], float end[VOX_MAX_LEVELS], float* eye_over)
{
    *eye_over = s->over;
    if (!s->field)
        return;
    const u32 top = s->top_level();
    for (u32 l = 0; l < VOX_MAX_LEVELS; ++l)
    {
        if (l >= top)
        {
            start[l] = 1e9f;
            end[l] = 2e9f;
            continue;
        }
        end[l] = s->reach(l);
        // A level begins to leave its own places past the last chunk that borders on the level below.
        const float least = l ? s->reach(l - 1) + s->side(l) * kDiagonalOf : 0.f;
        start[l] = std::max(least, end[l] * 0.72f);
    }
}
