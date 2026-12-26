// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once

#include "DrawRecord.h"

namespace xray::render
{
class CBackend;
struct R_constant;

// Instances of a mesh in a buffer (MeshCloud.h), by its address.
struct MeshInstances
{
    u64 address = 0;
    u32 stride = 0;
};

// The triangle lists of a backend whose draws are held back (HeldDraws), or whose vertex shader reads their records.
class R_draws
{
    static constexpr u32 kMaxDraws = 128; // of a call

    CBackend& cmd_list;
    R_constant* c_places{}; // where the DrawPlaces of a call are
    R_constant* c_records{}; // where the DrawRecords of a call are
    bool m_held{};
    u32 m_count{};
    u32 m_vertices{};
    u32 m_triangles{};
    gvk::DrawRange m_ranges[kMaxDraws];
    xr_vector<Fvector4> m_rows; // the records of the draws that wait
    const MeshInstances* m_instances{};

public:
    explicit R_draws(CBackend& cmd_list_in) : cmd_list(cmd_list_in) {}

    void unmap()
    {
        VERIFY(!m_count);
        c_places = c_records = nullptr;
    }
    void set_c_places(R_constant* C) { c_places = C; }
    void set_c_records(R_constant* C) { c_records = C; }

    // Whether a triangle list goes through add().
    bool takes() const { return m_held || records(); }
    void add(const gvk::DrawRange& range, u32 vertices, u32 triangles);
    // The draws that wait go out with what is set now: whoever changes what a draw reads calls it first.
    void flush()
    {
        if (m_count)
            send();
    }
    // Whether the vertex shader takes what a draw says of itself from a record.
    bool reads_records() const { return records(); }
    // The calls of a scope draw instances: in place of records their vertex shader reads what is the view's, then the instance's own.
    class Instances : private Noncopyable
    {
        R_draws& m_draws;

    public:
        Instances(R_draws& draws, const MeshInstances& instances) : m_draws(draws)
        {
            draws.flush();
            draws.m_instances = &instances;
        }
        ~Instances() { m_draws.m_instances = nullptr; }
    };
    // Before a call of any other kind: every draw of it reads one record.
    void one_record()
    {
        flush();
        if (m_instances)
        {
            bind_instances();
            return;
        }
        if (records())
        {
            write(0);
            bind(1, 0);
        }
    }

private:
    friend class HeldDraws;

    bool records() const { return c_places || c_records; }
    u32 record_rows() const { return u32((c_records ? sizeof(DrawRecord) : sizeof(DrawPlace)) / sizeof(Fvector4)); }
    void write(u32 draw);
    bool bind(u32 count, u32 step);
    void bind_instances();
    void send();
};

// Holds the draws of a scope back: those that follow each other with nothing set between them go out as one call, in
// their order.
class HeldDraws
{
    R_draws& m_draws;

public:
    explicit HeldDraws(R_draws& draws) : m_draws(draws) { m_draws.m_held = true; }
    ~HeldDraws()
    {
        m_draws.flush();
        m_draws.m_held = false;
    }
    HeldDraws(const HeldDraws&) = delete;
    HeldDraws& operator=(const HeldDraws&) = delete;
};
} // namespace xray::render
