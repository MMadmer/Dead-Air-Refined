// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt
#pragma once
#include "IPHStaticGeomShell.h"

class CPHCharacter;
class IClimableObject;

// The box of a ladder. Characters climb what they come near to; what a ladder lets nobody through holds them from its
// front as well. It is no body: it meets nothing else.
class CPHLadder final : public IPHStaticGeomShell
{
public:
    // The box is in the frame of the place, and stands.
    CPHLadder(IClimableObject& climable, const Fmatrix& place, const Fobb& box);
    ~CPHLadder() override;

    IClimableObject& Climable() const { return m_climable; }
    u16 Material() const;
    // Whether the boxes of the two meet.
    bool Near(const Fbox& bounds) const { return !!m_bounds.intersect(bounds); }
    // Whether the character is at the front face, how deep in it and where the face looks.
    bool Holds(CPHCharacter& character, Fvector& normal, float& depth) const;

private:
    IClimableObject& m_climable;
    Fvector m_middle;
    Fbox m_bounds;
};
