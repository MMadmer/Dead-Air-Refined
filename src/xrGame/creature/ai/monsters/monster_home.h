#pragma once

#include <array>
#include <optional>

class CBaseMonster;
class CPatrolPath;

// Where the round of a day leads (monster_state_rest_round.h).
enum class HomePlace : u8
{
    Den,
    Water,
    Shelter,
    Carrion, // no part of the home: it lies where somebody died
};

class CMonsterHome
{
public:
    struct Spot
    {
        u32 node{u32(-1)};
        Fvector face{}; // what it looks at there
    };

private:
    using Spots = xr_vector<Spot>;

    CBaseMonster* m_object;
    const CPatrolPath* m_path;
    u32 m_level_vertex_id;
    float m_radius_min;
    float m_radius_max;
    float m_radius_middle;
    u32 min_move_dist;
    u32 max_move_dist;

    bool m_aggressive;

    // Of the round of a day. A place is looked for once, when it is first asked for.
    bool m_may_have_round{};
    std::array<std::optional<Spots>, size_t(HomePlace::Carrion)> m_places;
    xr_vector<u32> m_struck_off; // nodes nobody came to

    void forget_places();
    bool belongs_to_a_free_squad() const;
    float place_radius() const { return m_radius_middle - 5.f; }
    // Whether a node is one to walk to within that radius.
    bool may_go_to(u32 node) const;
    Spots find_dens() const;
    Spots find_banks() const;
    Spots find_shelters() const;
    std::optional<Spot> find_carrion() const;

public:
    CMonsterHome(CBaseMonster* obj) : m_object(obj) {}
    void load(LPCSTR line);
    void setup(
        LPCSTR path_name, float min_radius, float max_radius, bool aggressive = false, float middle_radius = 0.f);
    void setup(u32 lv_ID, float min_radius, float max_radius, bool aggressive = false, float middle_radius = 0.f);
    void remove_home();
    void set_move_dists(u32 min_dist, u32 max_dist);

    u32 get_place_in_min_home();
    u32 get_place_in_mid_home();
    u32 get_place_in_max_home_to_direction(Fvector to_direction);
    u32 get_place_in_max_home();
    u32 get_place();
    u32 get_place_in_cover();
    bool at_home();
    bool at_home(const Fvector& pos);
    bool at_home(const Fvector& pos, float radius);
    bool at_min_home(const Fvector& pos);
    bool at_mid_home(const Fvector& pos);
    Fvector get_home_point();
    float get_min_radius() { return m_radius_min; }
    float get_mid_radius() { return m_radius_middle; }
    float get_max_radius() { return m_radius_max; };
    IC bool has_home() { return m_path || m_level_vertex_id != u32(-1); }
    IC bool is_aggressive() { return m_aggressive; }

    // Whether it spends the day by the hour round this home: a squad of nobody's story whose home a smart terrain of the
    // simulation gave it by the number of a node. A home by a path is somebody's scene, and is left as it is written.
    bool may_have_round() const { return m_may_have_round; }
    // Of several one by chance; nothing when there is none, or nobody comes there.
    std::optional<Spot> find_place(HomePlace kind);
    // It has not come there: no more trips to it while the home is this one.
    void strike_off(u32 node);
};
