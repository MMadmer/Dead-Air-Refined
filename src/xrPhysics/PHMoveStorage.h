#pragma once

#include "PHGeometryOwner.h"

class CPHPositionsPairs
{
    GEOM_I geom;

public:
    CPHPositionsPairs(GEOM_I i) { geom = i; }
    // Where the shape was at the end of the last step and where it is now.
    void Positions(Fvector& p0, Fvector& p1);

    CPHPositionsPairs& operator++()
    {
        ++geom;
        return *this;
    }

    dGeomID dGeom() { return (*geom)->geometry_transform(); }

    CPHPositionsPairs& operator++(int)
    {
        ++geom;
        return *this;
    }

    CPHPositionsPairs& operator=(const CPHPositionsPairs& right)
    {
        geom = right.geom;
        return *this;
    }
    bool operator==(const CPHPositionsPairs& right) const { return geom == right.geom; }
    bool operator!=(const CPHPositionsPairs& right) const { return geom != right.geom; }
};

class CPHMoveStorage
{
    GEOM_STORAGE m_trace_geometries;

public:
    using iterator = CPHPositionsPairs;
    iterator begin() { return CPHPositionsPairs(m_trace_geometries.begin()); }
    iterator end() { return CPHPositionsPairs(m_trace_geometries.end()); }
    bool empty() const { return m_trace_geometries.empty(); }
    void add(CODEGeom* g) { m_trace_geometries.push_back(g); }
    void clear() { m_trace_geometries.clear(); }
};
