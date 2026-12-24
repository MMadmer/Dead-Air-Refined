#pragma once

struct alignas(u32) MotionID
{
public:
    u16 idx{ u16(-1) };
    u16 slot{ u16(-1) };

    ICF MotionID() = default;

    // Both in one number.
    [[nodiscard]]
    ICF u32 val() const noexcept { return u32(slot) << 16 | idx; }

    ICF MotionID(MotionID&& other) noexcept : idx(other.idx), slot(other.slot)
    {
        other.invalidate();
    }

    ICF MotionID(const MotionID& other) noexcept = default;

    ICF MotionID(u16 motion_slot, u16 motion_idx) noexcept
        : idx(motion_idx), slot(motion_slot) {}

    ICF MotionID& operator=(MotionID&& other) noexcept
    {
        set(other.slot, other.idx);
        other.invalidate();
        return *this;
    }

    ICF MotionID& operator=(const MotionID& other) noexcept = default;

    [[nodiscard]]
    ICF bool operator==(const MotionID& tgt) const noexcept { return tgt.val() == val(); }

    [[nodiscard]]
    ICF bool operator!=(const MotionID& tgt) const noexcept { return tgt.val() != val(); }

    [[nodiscard]]
    ICF bool operator<(const MotionID& tgt) const noexcept { return val() < tgt.val(); }

    [[nodiscard]]
    ICF bool operator!() const noexcept { return !valid(); }

    ICF void set(u16 motion_slot, u16 motion_idx)
    {
        slot = motion_slot;
        idx = motion_idx;
    }

    ICF void invalidate() noexcept { idx = slot = u16(-1); }

    [[nodiscard]]
    ICF bool valid() const noexcept { return val() != u32(-1); }

    [[nodiscard]]
    ICF const MotionID* get() const noexcept { return this; };

    [[nodiscard]]
    ICF explicit operator bool() const noexcept { return valid(); }
};
