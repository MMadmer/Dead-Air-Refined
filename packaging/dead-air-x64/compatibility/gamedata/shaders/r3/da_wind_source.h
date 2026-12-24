#pragma hlsl 2021
#ifndef DA_WIND_SOURCE_H
#define DA_WIND_SOURCE_H

// The air a local source of wind moves about a place: one text for the plants' field on the GPU (da_wind_local.cs) and
// for everything the engine asks the wind about (src/xrEngine/env/WindSources.cpp includes it by a relative path).
// The rules of da_wind_core.h hold: scalars, the DA_* wrappers, no #include; da_wind_core.h comes before it.
#ifdef __cplusplus
#define DA_EXP(x) std::exp(x)
#define DA_SQRT(x) std::sqrt(x)
#define DA_MIN(x, y) ((x) < (y) ? (x) : (y))
#define DA_MAX(x, y) ((x) > (y) ? (x) : (y))
#else
#define DA_EXP(x) exp(x)
#define DA_SQRT(x) sqrt(x)
#define DA_MIN(x, y) min(x, y)
#define DA_MAX(x, y) max(x, y)
#endif

// The shapes, as env::WindSource::Shape counts them.
#define DA_WS_BLAST 0.0f
#define DA_WS_PUSH 1.0f
#define DA_WS_PULL 2.0f
#define DA_WS_VORTEX 3.0f
#define DA_WS_DOWNWASH 4.0f
#define DA_WS_JET 5.0f

// The front of a blast runs at this speed, m/s: the real one is too fast to be seen.
#define DA_WS_BLAST_SPEED 22.0f
// A push of 1 is this much air, m/s: a grenade that flattens the grass sends a can rolling.
#define DA_WS_SPEED 6.0f

// A source of the frame (env::WindSourceRow).
struct da_wind_src
{
    float px, py, pz;
    float reach;      // nothing is felt past it: the blast's rim, the jet's length
    float ax, ay, az; // the vortex turns about it, the jet blows along it
    float size;       // the blast front's width; the push's width; of a vortex its half height; of a downwash the rotor's
                      // height over the ground; of a jet its width per metre of the way
    float amplitude;  // 1 lays the grass down
    float shape;
    float from;       // the blast front a frame back; of a downwash the rotor's radius
    float to;         // the blast front now; of a downwash the phase of the waves that run out from it
};

struct da_wind_push
{
    float x, y, z;
};

// The share of a blast's strength left at a distance: 1 / R from a quarter of its reach, nothing at the reach.
DA_FUNC float da_ws_falloff(float reach, float dist)
{
    return DA_MIN(1.1f, (0.25f * reach) / DA_MAX(dist, 0.5f)) * DA_SAT((reach - dist) / (0.30f * reach));
}

// The air of a blast at a distance: the front, and behind it a push that turns back and dies.
DA_FUNC float da_ws_blast_air(float dist, float front, float width)
{
    if (dist < front)
    {
        const float tau = (front - dist) * (1.0f / DA_WS_BLAST_SPEED);
        return DA_EXP(-tau * 3.5f) * DA_COS(tau * 9.0f);
    }
    const float t = (dist - front) / width;
    return DA_EXP(-t * t);
}

// The push of a source at a point, in units of its strength. Of a blast only the way it goes and how much of it reaches
// the point: when it does is its front's (da_ws_blast_air for the air, da_wind_local.cs for the plants).
DA_FUNC da_wind_push da_wind_source_push(da_wind_src S, float x, float y, float z)
{
    da_wind_push F;
    F.x = 0.0f;
    F.y = 0.0f;
    F.z = 0.0f;
    const float dx = x - S.px;
    const float dy = y - S.py;
    const float dz = z - S.pz;
    const float dist = DA_SQRT(dx * dx + dy * dy + dz * dz);

    if (S.shape < 2.5f)
    {
        if (dist >= S.reach || dist < 0.001f)
            return F;
        float k;
        if (S.shape < 0.5f)
            k = da_ws_falloff(S.reach, dist);
        else if (S.shape < 1.5f)
        {
            const float t = dist / S.size;
            k = DA_EXP(-t * t);
        }
        else
        {
            // Drawn in the harder the nearer, and still in the very middle.
            const float u = dist / S.reach;
            k = -DA_MIN(1.0f, 1.44f * DA_SAT(6.0f * u) * (1.0f - u) * (1.0f - u));
        }
        k *= S.amplitude / dist;
        F.x = dx * k;
        F.y = dy * k;
        F.z = dz * k;
        return F;
    }

    if (S.shape < 3.5f)
    {
        // Round the axis as air turns in a whirl: a solid core, 1 / r outside it; drawn in, and up in the core.
        const float along = dx * S.ax + dy * S.ay + dz * S.az;
        const float rx = dx - S.ax * along;
        const float ry = dy - S.ay * along;
        const float rz = dz - S.az * along;
        const float r = DA_SQRT(rx * rx + ry * ry + rz * rz);
        const float h = along < 0.0f ? -along : along;
        if (r >= S.reach || r < 0.001f || h >= S.size)
            return F;
        const float u = r / (0.3f * S.reach);
        const float fade = S.amplitude * DA_SAT((S.reach - r) / (0.4f * S.reach)) * DA_SAT((S.size - h) / (0.3f * S.size));
        const float turn = fade * 2.0f * u / (1.0f + u * u) / r;
        const float draw = -0.25f * turn;
        const float lift = 0.35f * fade / (1.0f + u * u);
        F.x = (S.ay * rz - S.az * ry) * turn + rx * draw + S.ax * lift;
        F.y = (S.az * rx - S.ax * rz) * turn + ry * draw + S.ay * lift;
        F.z = (S.ax * ry - S.ay * rx) * turn + rz * draw + S.az * lift;
        return F;
    }

    if (S.shape < 4.5f)
    {
        // A rotor's wash: a column down to the ground and a sheet that runs out over it, the strongest under the blades'
        // tips, in waves that run out with it.
        const float r = DA_SQRT(dx * dx + dz * dz);
        if (r >= S.reach || dy > 0.0f)
            return F;
        const float rotor = S.from;
        const float over = DA_MAX(S.size + dy, 0.0f); // the ground
        const float u = r / rotor;
        const float edge = DA_SAT((S.reach - r) / (0.35f * S.reach));
        const float t = over / (0.35f * rotor);
        const float sheet = S.amplitude * edge * (u < 1.0f ? u : 1.0f / u) * DA_EXP(-t * t) *
            (1.0f + 0.35f * DA_SIN(r * 1.9f - S.to));
        const float k = sheet / DA_MAX(r, 0.001f);
        F.x = dx * k;
        F.y = -S.amplitude * DA_SAT((1.15f - u) * 4.0f) * DA_SAT(over / (0.5f * rotor));
        F.z = dz * k;
        return F;
    }

    // A jet: along its axis, wider and weaker with the way.
    const float way = dx * S.ax + dy * S.ay + dz * S.az;
    if (way <= 0.0f || way >= S.reach)
        return F;
    const float cx = dx - S.ax * way;
    const float cy = dy - S.ay * way;
    const float cz = dz - S.az * way;
    const float w = 0.15f + S.size * way;
    const float k = S.amplitude * DA_EXP(-(cx * cx + cy * cy + cz * cz) / (w * w)) * (1.0f - way / S.reach);
    F.x = S.ax * k;
    F.y = S.ay * k;
    F.z = S.az * k;
    return F;
}

#endif // DA_WIND_SOURCE_H
