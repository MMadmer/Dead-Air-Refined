// Copyright (c) 2026 Grizzly
// Released under the MIT licence, see License.txt

#pragma once

// What the xms_ui_shape shader draws: a box, a star, a stroke glyph, a solid pictogram, a material or a mark, computed
// per pixel at the screen's own resolution, so nothing blurs at any size; the grain of the materials comes from one small
// tile. Lengths are in the 768-line units of every layout; colours are ARGB.
struct SUIShapeStyle
{
    // The order is the shader's: xms_ui_shape.ps branches on the number.
    enum class Kind : u8
    {
        Box,
        Star,
        Search,
        Check,
        Cross,
        Chevron,
        // solid pictograms
        GasMask,
        Trefoil,
        Grid,
        Pistol,
        Helmet,
        Cutlery,
        Medkit,
        Gem,
        Gear,
        Sort,
        Biohazard,
        Bolt,
        Flame,
        Psi,
        Claw,
        Bullet,
        Impact,
        Burst,
        Heart,
        Drop,
        Runner,
        Weight,
        Clock,
        Wrench,
        Crosshair,
        Hand,
        Gauge,
        Shield,
        Cartridge,
        Moon,
        Upgrade,
        Pin,
        Keyboard,
        Scales,
        // a gamepad's: the directional pad, whole or one arm of it (`fraction` 2 up, 3 right, 4 down, 5 left)
        DPad,
        PadCircle,
        PadSquare,
        PadTriangle,
        PadCross,
        PadStick,
        PadMenu,
        PadView,
        PadTouch,
        // what is written on a gamepad's button (`fraction` is UIPadGlyph's code of one letter or two) and the body
        // of its shoulder buttons (`fraction` 1 the left bumper, 2 the right, 3 the left trigger, 4 the right)
        PadLetters,
        PadShoulder,
        Globe,
        Again,
        Warning,
        Bin,
        Stand,
        Crouch,
        Paw,
        Exit,
        Stash,
        Swords,
        Grenade,
        Lamp,
        Goggles,
        Pack,
        Sound,
        Radio,
        Rifle,
        Knife,
        Binocular,
        Lock,
        Door,
        Steer,
        Bed,
        Talk,
        Drag,
        Disk,
        Flask,
        Void,
        // the signs of the medicines that work
        Head,
        Arm,
        Plus,
        HealedDrop,
        DoseOut,
        Kill, // a knife through a skull
        // paints of the colour picker: the hue round a disc and the saturation out from its centre at the value
        // `fraction`; fill blending into line (from the left, or from the top when `fraction` is 1 or 3; blended
        // as light adds up, in linear space, when it is 2 or 3); every hue along the box (down it when `fraction`
        // is 1)
        HueWheel,
        Gradient,
        HueBar,
        // a hit's arc on the ring inscribed in the box: round the angle `fraction` (radians, 0 up, clockwise), as
        // wide as `gap` (radians), `border` thick, fading towards the centre; a `radius` cuts it into ticks so far
        // apart, the longest in the middle, over a shade of `line`
        HitArc,
        // a sector of the ring inscribed in the box: round the angle `fraction`, `gap` radians wide, `border` thick,
        // `radius` kept between neighbours; from `line` at its inner edge to `fill` at its outer
        Sector,

        // What the windows are made of. The fill is the paint, `line` and `border` the edge, `grain` how worn it is,
        // `depth` how far the shade of the edges reaches inside (0: the material's own) and `soot` how dark it is.
        Glass, // the scratched pane everything lies on
        Well, // a sunken pane: a field, a list
        Plate, // a small dark sheet: a quiet button, an empty slot
        Slab, // the rubbed metal of a button
        Pressed, // the same under a finger
        Rail, // the steel between panes, along its longer side; threaded collars `ends` long
        Net, // the perforated sheet behind a name
        Raster, // the glass of a device
        Scan, // the lines over a portrait: drawn over the picture, the fill is theirs

        // Marks of paint.
        Stencil, // the frame sprayed round what is under the cursor
        Torn, // a strip with torn edges at the `sides`
        Crosses, // a small cross where the cells of a grid meet: `fraction` columns, `every` rows
        // The scale of every quantity: ticks a `segment` apart with a `gap` between, those from `from` to `fraction` of the
        // length in the fill, the others in `line`; each `every`-th is taller.
        Ticks,

        // Parts of the wheel inscribed in the box. The whole of it: the fill is its glass, `line` the steel of its two rings
        // `border` wide and of the spokes `gap` wide between its `fraction` places; the hub is `radius` wide, a net.
        Wheel,
        SectorFrame, // the sprayed frame inside a Sector of the same measures
        // Ticks `segment` apart and `border` long at the rim, round the angle `fraction`, `gap` radians wide; none nearer
        // to the middle than `from` radians.
        RimTicks,
        // Time that runs out: a ring of ticks `segment` apart and `border` long, going out clockwise from the top; `fraction` of
        // it is left, in the fill, the rest in `line`.
        Dial,
        Count
    };

    // A bar of light at an edge: what is chosen or open.
    enum class Mark : u8
    {
        None,
        Low,
        Left,
        Top,
    };

    enum Side : u8
    {
        sideLeft = 1 << 0,
        sideRight = 1 << 1,
        sideTop = 1 << 2,
        sideBottom = 1 << 3,
    };

    enum class Badge : u8
    {
        None,
        Done,
        Failed,
    };

    Kind kind{Kind::Box};
    u32 fill{};          // ARGB
    u32 line{};          // ARGB: the border; the empty part of a star; a pictogram's glow
    float border{};      // the border's width; a glyph's stroke; a pictogram's glow
    float radius{};      // a box's corner radius; the width of the steel frame round a pane, made of `line`
    float soft{};        // how far the edge fades: 0 is crisp, more makes a shadow
    float fraction{1.f}; // the filled part of a star, from the left
    // A box cut into segments along its width: one every `segment`, `gap` of it left empty.
    float segment{};
    float gap{};
    float grain{1.f};
    float depth{};
    float soot{-1.f}; // below zero: the material's own
    float ends{};
    float from{};
    float every{};
    float turn{}; // a glyph or a pictogram: quarters of a turn, clockwise
    u8 sides{sideLeft | sideRight};
    // a gas mask's badge on its cheek and the badge's scale (a pop-in overshoots 1)
    Badge badge{Badge::None};
    float badgeScale{1.f};

    // Drawn over the shape: a bar of light at an edge and the sprayed frame of the cursor, `frameOut` outside it.
    Mark mark{Mark::None};
    float markSize{-1.f}; // under 0: the usual one
    u32 markColor{};
    u32 frame{};
    float frameOut{};

    bool operator==(const SUIShapeStyle&) const = default;

    bool Visible() const
    {
        return Body() || (mark != Mark::None && (markColor >> 24)) || (frame >> 24);
    }
    // The shape itself, without its marks.
    bool Body() const
    {
        return (fill >> 24) ||
            ((line >> 24) && (border > 0.f || kind == Kind::Star || kind == Kind::Gradient || kind == Kind::Ticks));
    }
    bool Pictogram() const { return kind >= Kind::GasMask && kind < Kind::HueWheel; }
    bool Paint() const { return kind >= Kind::HueWheel && kind < Kind::Glass; }
    bool Material() const { return kind >= Kind::Glass && kind <= Kind::Scan; }
};

// A window's look drawn by the shader in place of its texture. A button has a look per state; a
// window without states only ever shows `normal`.
struct SUIShapeSkin
{
    enum Look : u8
    {
        Normal,
        Highlight, // under the cursor or the keyboard focus
        Pushed,
        Checked, // a switch that is on: a tab, a filter
        Disabled,
        Count,
    };

    // UIShape::ReadSkinNode's attribute bits; TextSet marks a look that colours the caption
    static constexpr u32 TextSet = 1u << 31;

    SUIShapeStyle looks[Count];
    u32 text[Count]{};
    // the attributes each look sets itself: a state keeps those whatever its normal says
    u32 set[Count]{};

    bool HasText(Look look) const { return set[look] & TextSet; }
};
