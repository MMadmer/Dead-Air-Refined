#pragma once
#include "item/firedeps.h"

#include "base/actor_defs.h"
#include "item/da_hud_hands.h"
#include "item/da_hud_obstacle.h"
#include "item/da_hud_sway.h"
#include "item/hands_data.h"
#include "item/hands_offset.h"
#include "item/HandsDirector.h"

#include "xrEngine/device.h"

#include <optional>

class player_hud;
class CHudItem;
class CMotionDef;
class InHands;

// -1 while the hud is drawn mirrored (the left-handed mode), else 1 (player_hud::update).
extern float g_hud_mirror;

// A canvas drawn on a mirrored hud item would read backwards: it is mirrored back across its own
// middle (canvas in the ui coordinates the world matrix takes).
inline void hud_unmirror_canvas(Fmatrix& world, const Frect& canvas)
{
    if (g_hud_mirror > 0.f)
        return;
    Fmatrix flip;
    flip.identity();
    flip.i.x = -1.f;
    flip.c.x = canvas.lt.x + canvas.rb.x;
    world.mulB_43(flip);
}

struct motion_descr
{
    MotionID mid;
    shared_str name;
};

struct player_hud_motion
{
    shared_str m_base_name;
    shared_str m_additional_name;
    xr_vector<motion_descr> m_animations;
    float m_anim_speed;
};

struct player_hud_motion_container
{
    xr_node_hash_map<shared_str, player_hud_motion> m_anims;
    // aliases the section names whose cycles the hands do not carry
    xr_set<shared_str> m_missing;

    [[nodiscard]]
    const player_hud_motion* find_motion(const shared_str& name) const;

    // A cycle missing from the hands model is logged and skipped, never fatal: a mod's hud section
    // may name a motion set its author attached to other hands, and the first draw of such an
    // item ended the game. The item then plays nothing for it.
    // missing, when given, COUNTS those instead of naming each: rebinding a whole item against
    // another rig loses its entire set at once, and the log does not need every line of it.
    void load(IKinematicsAnimated* model, const shared_str& sect, u32* missing = nullptr);
};

struct hud_item_measures
{
    enum
    {
        e_fire_point = (1 << 0),
        e_fire_point2 = (1 << 1),
        e_shell_point = (1 << 2)
    };

    Fvector m_hands_offset[2][hands_offset::scope]{}; // pos,rot/ normal,aim,GL
    // Instead of the aim's with the scope of that place on; empty where the section does not say.
    std::optional<Fvector> m_scope_offset[2][hands_offset::scopes]; // pos,rot
    // The hands at a full lean to the RIGHT, camera space: position in metres, rotation in radians
    // like aim_hud_offset_rot. A left lean mirrors it. Zero (the default) changes nothing.
    Fvector m_lean_offset[2]{};
    Fvector m_hands_attach[2]{}; // pos,rot
    Fvector m_item_attach[2]{}; // pos,rot

    Fvector m_fire_point_offset{};
    Fvector m_fire_point2_offset{};
    Fvector m_shell_point_offset{};

    u16 m_fire_bone;
    u16 m_fire_bone2;
    u16 m_shell_bone;
    Flags8 m_prop_flags;

    // `part`: 0 is the position, 1 the rotation; `idx` is one of hands_offset.h.
    const Fvector& offset(size_t part, u8 idx) const;

    Fmatrix load(const shared_str& sect_name, IKinematics* K);
    Fmatrix load_monolithic(const shared_str& sect_name, IKinematics* K, CHudItem* owner);
    void load_inertion_params(const shared_str& sect_name);
    void update(Fmatrix& attach_offset);

    // How the hands come after a turn of the view, and what looking up and down does to them.
    struct inertion_params
    {
        // Metres a radian of pitch: to the left, up, nearer to the eye.
        float m_pitch_offset_r{};
        float m_pitch_offset_n{};
        float m_pitch_offset_d{};
        // The least pitch the way up is worked out from.
        float m_pitch_low_limit{ -PI };
        // Metres of the origin for a whole length of delay, at the hip and in the sights: the lesser, the wider the hands go.
        float m_origin_offset{};
        float m_origin_offset_aim{};
        // Shares of the delay that are made up in a second.
        float m_tendto_speed{};
        float m_tendto_speed_aim{};

        // Those of a section that says nothing of it.
        static inertion_params usual();
    };
    inertion_params m_inertion_params;
};

struct attachable_hud_item
{
    player_hud* m_parent{};
    InHands* m_parent_hud_item{};
    shared_str m_sect_name;
    shared_str m_visual_name;
    IKinematics* m_model{};
    poses::LayerId m_still_root{}; // the item sits on the hands' bone whatever its root does
    u16 m_attach_place_idx{};
    bool m_monolithic{};
    hud_item_measures m_measures;
    hud_obstacle m_obstacle;

    // runtime positioning
    Fmatrix m_attach_offset{};
    Fmatrix m_item_transform{ Fidentity }; // as the hud placed the item last (player_hud::pose)

    player_hud_motion_container m_hand_motions;

    attachable_hud_item(player_hud* parent, const shared_str& sect_name, IKinematicsAnimated* model);
    ~attachable_hud_item();

    // The item of the inventory in the hand, if it is one.
    [[nodiscard]]
    CHudItem* inventory_item() const;

    void reload_measures();
    // The hands model has been replaced. A non-monolithic item's cycles live in the HANDS rig,
    // so every id this one holds indexes a model that no longer exists - see player_hud::load.
    void rebind_hand_motions(IKinematicsAnimated* hands_model);
    [[nodiscard]]
    bool has_cycle(pcstr alias) const;
    // The section names this cycle, but the hands model does not carry it.
    [[nodiscard]]
    bool cycle_missing(const shared_str& anm_name_b) const;
    // How many times faster than its file the section plays this cycle.
    [[nodiscard]]
    float cycle_speed(pcstr alias) const;

    void advance();
    // The place and the bones of the item on the hands as they stand now. Part of player_hud::pose.
    void pose();
    // Leaning out moves the hands to that side, in step with the roll of the head.
    [[nodiscard]]
    hud_offset lean() const;
    // What the item adds to the hands: `view` is what they hang on, `aim` is 0 at the hip and 1 in the sights.
    void update_hud_additional(const Fmatrix& view, float aim, Fmatrix& hands);

    void setup_firedeps(firedeps& fd);

    void render_item_ui() const;
    bool render_item_ui_query() const;
    bool need_renderable() const;
    void set_bone_visible(const shared_str& bone_name, BOOL bVisibility, BOOL bSilent = FALSE);

private:
    void alias_here(string256& alias, pcstr name) const;
    // The model starts a cycle where the hands have started theirs, or, with the hands in it, where it is itself.
    [[nodiscard]]
    float own_cycle_start(IKinematicsAnimated& model, const MotionID& motion, bool carried) const;

public:
    // hands bind position
    Fvector& hands_attach_pos();
    Fvector& hands_attach_rot();

    // hands runtime offset
    // The hands on the way to an offset of the item: `share` of the way, 1 is all of it.
    void offset_hands(u8 idx, float share, Fmatrix& hands) const;

    u32 anim_play(const shared_str& anim_name, BOOL bMixIn, const CMotionDef*& md, u8& rnd,
        hud_takeover takeover = hud_takeover::by_kind);
};

class player_hud final : public CUIResetNotifier, private hands::Guest
{
public:
    player_hud() = default;
    ~player_hud() override;
    void OnUIReset() override;
    void load(const shared_str& model_name);
    void load_default() { load(g_hands_data->usual); };
    // Whose the hands are: whoever needs them for something else asks here (player/HandsHold.h).
    hands::Director& director() { return m_director; }
    const hands::Director& director() const { return m_director; }
    // Once a frame, before the view: a scene whose time is over gives the hands back, and whoever has got or lost them
    // is told.
    void settle();

    // The view of this frame and what the body that has the hands does in it. Nothing is posed by it.
    void update(const Fmatrix& trans, const hud_body& body);
    // Brings the hands and all they hold to where they are now. Once a frame, after everything that moves them; whoever
    // needs a place earlier asks here, and it is worked out again only when something has changed after that.
    void pose();
    // The hands and what they hold; owner: whose they are.
    void scene_parts(IRenderable& owner, SceneParts& hands) const;
    void render_item_ui() const;
    bool render_item_ui_query() const;
    u32 anim_play(u16 part, const MotionID& M, BOOL bMixIn, const CMotionDef*& md, float speed,
        IKinematicsAnimated* itemModel, hud_takeover takeover);
    // Where the cycle anim_play just laid on the hands started (seconds of the motion): the item
    // model starts its own there too.
    float cycle_start() const { return m_cycle_start; }
    const shared_str& section_name() const { return m_sect_name; }
    // The rig every non-monolithic item's cycles are bound against. Read-only, for the state
    // dump: when the hands hold nothing playable, the first question is which rig is loaded.
    IKinematicsAnimated* hands_model() const { return m_hands.model(); }
    attachable_hud_item* create_hud_item(const shared_str& sect);
    // The player has got an item with that hud section, or an outfit with those hands: the model is read before it is put
    // to use.
    static void announce_item(const shared_str& sect);
    static void announce_hands(const shared_str& sect);
    // The model that hud section names is there.
    static bool installed_item(const shared_str& sect);

    void attach_item(InHands* item);
    bool allow_activation(CHudItem* item) const;
    attachable_hud_item* attached_item(u16 item_idx) { return m_attached_items[item_idx]; };
    // As it is in the hands now, if it is.
    attachable_hud_item* attached(const InHands& item) const;
    void detach_item_idx(u16 idx);
    void detach_item(const InHands* item);
    void detach_all_items()
    {
        // Through detach_item_idx so on_b_hud_detach still runs: clearing the slots behind the
        // items' backs left them believing they were still attached, and the pooled hud models
        // kept whatever state the last owner had put them in.
        // Left hand first: detach_item_idx only restores the right hand's animation
        // partition while slot 0 is still occupied.
        detach_item_idx(1);
        detach_item_idx(0);
    };

    void calc_transform(u16 attach_slot_idx, const Fmatrix& offset, Fmatrix& result) const;

    // Seat of a hand: 0 = right, 1 = left. Without its own item a hand takes the other's seat;
    // with no item at all, the scene's.
    Fvector attach_pos(u8 part) const;
    Fvector attach_rot(u8 part) const;

    // Script scenes (game.play_hud_motion): a hand cycle from any hud section, with an optional
    // item in the hand and nobody behind it. Length in ms, 0 = nothing to play; target_ms
    // stretches the cycle to the scene length, 0 plays it as recorded.
    u32 scene_motion_length(pcstr section, pcstr anim, float speed);
    u32 scene_play(u8 hand, pcstr section, pcstr anim, bool mix_in, float speed, u32 target_ms = 0, u32 start_ms = 0);
    void scene_stop();
    void scene_hold();
    bool scene_active() const;
    // The ticket of the scene, 0 when there is none. Several modules play scenes on the same hands; each keeps the
    // ticket of its own and stops or holds only that one. A scene that has to wait for a stronger owner of the hands
    // keeps its ticket and its clock.
    u32 scene_id() const { return m_scene_on ? m_scene_id : 0; }
    bool scene_stop(u32 id);
    bool scene_hold(u32 id);
    // A cycle of both hands that goes with the whole body - the landing roll - over all the hands do otherwise, until it is
    // stopped. It takes that many seconds; whoever plays it has asked for the hands before (item/HandsHold.h).
    // `item` is the hud section of what the right hand holds in it, or nothing.
    void body_play(pcstr section, pcstr anim, float seconds, float passed = 0.f, const shared_str& item = {});
    // The eye the cycle is told from stands there in this frame; each hand goes so far from where the cycle has it, in the
    // frame of that eye.
    void body_place(const Fmatrix& place, const Fvector& right_way, const Fvector& left_way);
    void body_stop();
    void scene_item_tune(Fvector& pos, Fvector& rot, float& scale) const
    {
        pos = m_scene_item_pos;
        rot = m_scene_item_rot;
        scale = m_scene_item_scale;
    }
    u32 motion_length(const MotionID& M, const CMotionDef*& md, float speed, IKinematicsAnimated* itemModel) const;
    u32 motion_length(const shared_str& anim_name, const shared_str& hud_name, const CMotionDef*& md);
    void OnMovementChanged(ACTOR_DEFS::EMoveCommand cmd) const;

private:
    // The scene's: it is a guest of the hands like any other.
    void hands_given() override;
    void hands_taken() override;

    void load_ancors();
    void release_hands();
    [[nodiscard]]
    Fmatrix hand_place(u8 hand) const;
    void play_on_hands(u8 hand, const MotionID& motion, bool mix, float speed, float start, float within);
    // Takes what moves the hands in this frame, and tells where they stand at the hip.
    hud_offset feel(const Fmatrix& view, const hud_body& body, float aim);
    void read_scene_seat();
    void read_body_seat();
    void lay_body_cycle();
    bool inertion_allowed() const;
    void scene_item_release();
    // The scene item's matrix: the grip bone of the hand that plays, plus the section's own seat.
    void scene_item_calc_transform();
    // The hands it was to play on are free again; the scene itself may still stand.
    void scene_leave_hands();
    // There is a scene and the hands are its.
    bool scene_shown() const { return m_scene_hand != hud_hands::none && scene_active(); }
    void rest_items();
    player_hud_motion_container& scene_motions(const shared_str& sect);

private:
    shared_str m_sect_name;

    hud_hands m_hands;
    // What hands without an item hang on since the last update, and the same with what the item of each hand adds to it.
    Fmatrix m_view{ Fidentity };
    Fmatrix m_hand_view[2]{ Fidentity, Fidentity };
    // Something has changed since the hands were posed.
    bool m_pose_due{};
    float m_cycle_start{};

    hands::Director m_director;

    struct body_cycle
    {
        shared_str section, anim;
        float seconds{};
        u32 started{};
        Fvector pos{}, rot{};
        bool placed{}; // the view of the cycle has a place of its own in the world
        Fmatrix place{Fidentity};

        explicit operator bool() const { return !!section; }
    };
    body_cycle m_body_cycle;
    struct body_item
    {
        IRenderVisual* visual{};
        u16 anchor{};
        Fmatrix seat{Fidentity}, place{Fidentity};
    };
    body_item m_body_item;
    void take_body_item(const shared_str& sect);
    void drop_body_item();

    // Scene state. Motion sets are cached per section: loading walks the config and looks each
    // cycle up in the hands model, and a section is played on every climb or bite.
    xr_map<shared_str, player_hud_motion_container> m_scene_motions;
    u32 m_scene_end{};
    bool m_scene_on{};
    u32 m_scene_id{}; // the ticket the hands gave for it
    // What the scene plays, kept to lay it again on other hands: section, cycle, the variant the
    // cycle picked, the hands, the speed and the moment its frame zero would have been.
    shared_str m_scene_sect;
    shared_str m_scene_anim;
    shared_str m_scene_motion;
    u8 m_scene_plays{ hud_hands::none };
    float m_scene_speed{ 1.f };
    u32 m_scene_started{};
    bool m_scene_mix{}; // its first pose comes out of the one the hands are in
    Fvector m_scene_hands_pos{};
    Fvector m_scene_hands_rot{}; // degrees
    // The hand the scene has at this moment. While it has one, the items' cycles skip it. The seat of that hand
    // slides toward the scene seat (k 0..1): the hand is free at once while the seat still returns for a moment - of
    // the hand the scene plays on.
    u8 m_scene_hand{ hud_hands::none };
    float m_scene_seat_k{};
    // The scene item (a bottle, a bag): owned here, created on play, deleted on stop. The
    // animated view may be null: a model without motions is held still.
    IRenderVisual* m_scene_item_visual{};
    IKinematicsAnimated* m_scene_item_model{};
    poses::LayerId m_scene_item_still_root{};
    Fmatrix m_scene_item_offset{};
    Fvector m_scene_item_pos{};
    Fvector m_scene_item_rot{}; // degrees
    float m_scene_item_scale{ 1.f };
    u16 m_scene_item_attach{};
    bool m_scene_item_attached{ true };
    bool m_scene_item_root_lock{ true };
    bool m_scene_item_lead_gun{};
    Fmatrix m_scene_item_transform{};

    hud_sources m_sources;
    hud_sway m_sway[2]; // of each hand with its item
    hud_sway m_free_sway; // of hands without one
    u32 m_updated{}; // the time of the last update

    xr_vector<u16> m_ancors;
    attachable_hud_item* m_attached_items[2]{};
    xr_flat_hash_map<shared_str, attachable_hud_item*> m_pool;
};

extern player_hud* g_player_hud;
