# Writes the layouts of the options: the window with its pages (ui_mm_opt.xml), the window of the weather it had before its
# pages did (ui_mm_atmosfear_options.xml) and the questions over them (message_box_options_*.xml).
#
# Three panes in one steel: the pages, the rows of a page, and what the row under the cursor does - a hole to the level, or a
# thing drawn over it. A row is laid by scripts (dead_air_x64_option_list.script) from the templates of <option_list>; its
# control is a node of its own only where a command had one before (<video_page>, <sound_page>, <controls_page>,
# <tab_gameplay>), the others are made from the templates too.
import layout
from layout import BAR, BUTTON, POST, STRIP, U, num

ROW = 44
TITLE = 54          # the name of a section over its rows
MARGIN = 14         # from the steel to a row
TEXT = 30           # from the edge of a row to its name
GAP = 8             # between two controls of a row
TASK = 62           # the column of the box beside a list
PAGES = [('video', 'ui_mm_page_video'), ('sound', 'ui_mm_sound'), ('gameplay', 'ui_mm_gameplay'), ('interface', 'ui_mm_page_interface'),
         ('controls', 'ui_mm_controls'), ('gamepad', 'ui_mm_page_gamepad'), ('access', 'ui_mm_page_access'),
         ('other', 'ui_mm_page_other')]
VIDEO, ADVANCED, PRESET = 'mm_opt_video', 'mm_opt_video_adv', 'mm_opt_video_preset'
SOUND, CONTROLS, GAME = 'mm_opt_sound', 'mm_opt_controls', 'mm_opt_gameplay'


class Panes:
    """Where the three panes stand and what a row is cut into, in pixels of 1080 lines."""

    def __init__(self, p):
        self.pages = (POST, 300 if p.wide else 240)
        self.rows = (self.pages[0] + self.pages[1] + POST, 860 if p.wide else 740)
        self.view = (self.rows[0] + self.rows[1] + POST, 0)
        self.view = (self.view[0], p.W - POST - self.view[0])
        self.top, self.bottom = POST, p.H - POST - STRIP - BAR
        self.body = self.bottom - self.top
        self.row = self.rows[1] - 2 * MARGIN - 26
        self.at = 440 if p.wide else 330
        self.wide = self.row - self.at - MARGIN


# ---- the controls: what each is made of; `item` is the command it holds
def item(p, bound):
    if bound:
        entry, group, depend = (*bound, None)[:3]
        p.leaf('options_item', entry=entry, group=group, depend=depend)


def drop(p, tag, x, y, w, h=ROW - 8, shape='option_field', length=8, bound=None, **attrs):
    with p.node(tag, x, y, w, h, shape=shape, list_length=length, always_show_scroll=0, **attrs):
        item(p, bound)
        p.leaf('list_font', **p.font(21, False), color='$text')


def box(p, tag, x, y, shape='option_check', bound=None, **attrs):
    with p.node(tag, x, y, 28, 28, shape=shape, **attrs):
        item(p, bound)


def slide(p, tag, x, y, w, h=30, bound=None, **attrs):
    if bound:
        with p.node(tag, x, y, w, h, **attrs):
            item(p, bound)
    else:
        p.leaf(tag, x, y, w, h, **attrs)


def press(p, tag, x, y, w, h=ROW - 6, words='', hint=None):
    p.button(tag, x, y, w, words, h=h, size=22, hint=hint)


CONTROL = {'list': lambda p, tag, s, bound, a: drop(p, tag, s.at, 4, s.wide, bound=bound, **a),
           'check': lambda p, tag, s, bound, a: box(p, tag, s.at, 8, bound=bound, **a),
           'track': lambda p, tag, s, bound, a: slide(p, tag, s.at, 7, s.wide, bound=bound, **a)}


def controls(p, s, page, rows):
    """The controls that had nodes of their own: (kind_row, command, group, what its change needs, attributes)."""
    with p.node(page):
        for tag, command, group, *more in rows:
            depend, attrs = (*more, None, None)[:2]
            CONTROL[tag.split('_')[0]](p, tag, s, (command, group, depend), attrs or {})
        EXTRA.get(page, lambda *a: None)(p, s)


VIDEO_ROWS = [
    ('list_resolution', 'vid_mode', VIDEO, 'vid', {'length': 12}), ('list_window_mode', 'vid_window_mode', VIDEO, 'vid'),
    ('list_fps_limit', 'vid_fps_limit', VIDEO, 'runtime', {'length': 9}), ('list_vsync', 'rs_vsync', VIDEO, 'runtime'),
    ('list_low_latency', 'r__low_latency', VIDEO, 'runtime'), ('list_hdr', 'r__hdr_output', VIDEO, 'vid'),
    ('track_hdr_paper_white', 'r__hdr_paper_white', VIDEO, 'runtime', {'step': 10}),
    ('track_hdr_peak', 'r__hdr_peak', VIDEO, 'runtime', {'step': 50}), ('list_preset', '_preset', PRESET, 'restart'),
    ('list_aa', 'r__aa', VIDEO, 'vid'), ('list_fsr', 'r__fsr', VIDEO, 'vid'), ('list_dlss', 'r__dlss', VIDEO, 'vid'),
    ('list_dlss_model', 'r__dlss_model', VIDEO, 'vid'), ('list_xess', 'r__xess', VIDEO, 'vid'),
    ('list_framegen', 'r__framegen', VIDEO, 'vid'), ('track_upscale_sharpness', 'r__upscale_sharpness', VIDEO, 'vid', {'step': 0.05}),
    ('check_rt_reflections', 'r__rt_reflections', VIDEO, 'vid'), ('check_rt_shadows', 'r__rt_shadows', VIDEO, 'vid'),
    ('check_rtao', 'r__rtao', VIDEO, 'vid'), ('check_rt_gi', 'r__rt_gi', VIDEO, 'vid'),
    ('list_grass_distance', 'r__grass_distance', VIDEO), ('list_rt_quality', 'r__rt_quality', VIDEO, 'vid'),
    ('track_gamma', 'rs_c_gamma', VIDEO, 'runtime', {'step': 0.05}), ('track_contrast', 'rs_c_contrast', VIDEO, 'runtime', {'step': 0.05}),
    ('track_brightness', 'rs_c_brightness', VIDEO, 'runtime', {'step': 0.05}), ('track_fov', 'fov', VIDEO, 'runtime', {'step': 1, 'min': 50, 'max': 110}),
    ('track_hud_fov', 'hud_fov', VIDEO, 'runtime', {'step': 0.01, 'min': 0.25, 'max': 0.8}), ('track_detail_height', 'r__detail_height', ADVANCED, 'vid', {'step': 0.1}),
    ('track_sun_shafts', 'r2_sss_intensity', ADVANCED, None, {'step': 0.1}), ('track_sharp', 'r2_lumasharpen', ADVANCED, None, {'step': 0.1}),
    ('track_bloom', 'r2_ls_bloom_kernel_scale', ADVANCED, None, {'step': 0.1}),
    ('track_aberration', 'r2_aberration_val', ADVANCED, None, {'step': 0.1}), ('check_dof', 'r2_dof_enable', ADVANCED, 'vid'),
    ('check_motion_blur', 'r__mblur', ADVANCED), ('check_technicolor', 'r2_technicolor', ADVANCED, 'vid'),
    ('check_vignette', 'r2_vignette', ADVANCED, 'vid'), ('track_color_r', 'r__color_base_r', VIDEO, 'runtime', {'step': 0.01}),
    ('track_color_g', 'r__color_base_g', VIDEO, 'runtime', {'step': 0.01}), ('track_color_b', 'r__color_base_b', VIDEO, 'runtime', {'step': 0.01}),
    ('track_vibrance', 'r2_vibrance_val', VIDEO, 'runtime', {'step': 0.1})]
SOUND_ROWS = [(f'track_{row}_volume', 'snd_volume_' + command, SOUND, None, {'step': 0.05}) for row, command in (
    ('master', 'eff'), ('voices', 'voices'), ('ambience', 'ambience'), ('radio', 'radio'), ('interface', 'interface'), ('music', 'music'))] + [
    ('list_snd_device', 'snd_device', SOUND), ('list_snd_headphones', 'snd_headphones', SOUND), ('list_dynamic_range', 'snd_dynamic_range', SOUND),
    ('check_eax', 'snd_efx', SOUND), ('check_dynamic_music', 'g_dynamic_music', SOUND), ('check_streamer_mode', 'snd_streamer_mode', SOUND)]
CONTROL_ROWS = [
    ('track_mouse_sense', 'mouse_sens', CONTROLS, None, {'step': 0.01}), ('check_invert_mouse', 'mouse_invert', CONTROLS),
    ('check_aim_toggle', 'wpn_aim_toggle', CONTROLS), ('track_pad_look_x', 'gamepad_look_x', CONTROLS, None, {'step': 10}),
    ('track_pad_look_y', 'gamepad_look_y', CONTROLS, None, {'step': 10}), ('track_pad_aim_look', 'gamepad_aim_look', CONTROLS, None, {'step': 0.05}),
    ('track_pad_deadzone', 'gamepad_stick_inner_deadzone', CONTROLS, None, {'step': 0.01}),
    ('track_pad_curve', 'gamepad_look_curve', CONTROLS, None, {'step': 0.1}), ('check_pad_invert_x', 'gamepad_invert_x', CONTROLS),
    ('check_pad_invert_y', 'gamepad_invert_y', CONTROLS), ('list_pad_assist', 'gamepad_aim_assist', CONTROLS),
    ('list_pad_gyro', 'gamepad_gyro', CONTROLS), ('track_pad_gyro_sens', 'gamepad_gyro_sens', CONTROLS, None, {'step': 0.1}),
    ('track_pad_vibration', 'gamepad_vibration', CONTROLS, None, {'step': 0.05}), ('check_pad_triggers', 'gamepad_trigger_effects', CONTROLS),
    ('check_pad_light', 'gamepad_light', CONTROLS), ('list_pad_glyphs', 'gamepad_glyphs', CONTROLS)]
GAME_ROWS = [('check_' + row, command, GAME) for row, command in (
    ('crosshair', 'hud_crosshair'), ('dyn_crosshair', 'cl_dynamiccrosshair'), ('show_weapon', 'hud_weapon'), ('dist', 'hud_crosshair_dist'),
    ('tips', 'hud_info'), ('crouch_toggle', 'g_crouch_toggle'), ('important_save', 'g_important_save'), ('hud_draw', 'hud_draw_info'),
    ('map_draw', 'hud_draw_map'), ('auto_continue_on_load', 'auto_continue_on_load'), ('show_tracers', 'g_use_tracers'))]


def column(p, tag, x, w, words, align='c'):
    """A word over a column of a section."""
    p.text(tag, x, 14, w, 28, words, 18, 'text_muted', align=align)


def sound_extra(p, s):
    drop(p, 'list_radio_station', s.at, 4, s.wide)
    p.leaf('place_radio_station', s.at, 4, s.wide, ROW)
    p.leaf('place_cc_captioning', s.at, 4, s.wide, ROW)
    p.leaf('place_cc_icc', s.at, 8, 28, ROW)


def keys(p, s):
    """The columns of the keys: (x, width) of the key, the other one, the button of the gamepad."""
    wide = 128 if p.wide else 124
    return (s.at, wide), (s.at + wide + GAP, wide), (s.at + 2 * (wide + GAP), s.wide - 2 * (wide + GAP))


def controls_extra(p, s):
    press(p, 'button_keyb_default', s.at, 3, s.wide, words='ui_st_reset')
    for name, words, (x, w) in zip(('key_primary', 'key_secondary', 'key_pad'), ('ui_mm_key', 'ui_mm_alternative', 'ui_mm_gamepad_key'), keys(p, s)):
        column(p, 'cap_' + name, x, w, words)
        with p.node(name, x, 2, w, ROW - 4, shape='field'):
            p.leaf('text', text='', **p.font(21, False), align='c', vert_align='c')
    p.text('cap_key', TEXT, 0, s.at - TEXT - 10, ROW, '', 21)


EXTRA = {'sound_page': sound_extra, 'controls_page': controls_extra}


# ---- the pages scripts of other makers build themselves: every node by its name, a row under a row
def stock(p, s, page, rows, before=None, y=14):
    with p.node(page):
        if before:
            before(p, s)
        for row in rows:
            caption, words, tag, bound, *more = row
            attrs = more[0] if more else {}
            at = 0 if before else y
            if caption:
                p.text(caption, TEXT, at, s.at - TEXT - 10, ROW, words, 21)
            if tag:
                kind = tag.split('_')[0]
                x = s.at
                if kind in ('list', 'combo'):
                    drop(p, tag, x, at + 4, s.wide, shape='field', bound=bound, **attrs)
                elif kind == 'check':
                    box(p, tag, x, at + 8, shape='check', bound=bound, **attrs)
                elif kind == 'track':
                    slide(p, tag, x, at + 7, s.wide - 90, bound=bound, **attrs)
                elif kind in ('radio', 'tab'):
                    radio(p, tag, x, at, s.wide, bound, **attrs)
                    y += ROW * (len(attrs['buttons']) - 1)
            y += ROW
        AFTER.get(page, lambda *a: None)(p, s, y)


def radio(p, tag, x, y, w, bound, buttons=()):
    with p.node(tag, x, y, w, ROW * len(buttons), radio=1):
        item(p, bound)
        for i, (name, words) in enumerate(buttons):
            with p.node('button', 0, i * ROW + 8, w, 28, id=name):
                p.leaf('shape', style='check')
                p.leaf('text', text=words, x_=num(42 * U * p.kx), **p.font(21, False), align='l', vert_align='c', color='$text')


TRACK = {'step': 0.1}
WHOLE = {'step': 1, 'is_integer': 1}
STOCK_VIDEO = [
    ('cap_renderer', 'ui_mm_renderer', 'list_renderer', ('renderer', VIDEO, 'restart')), ('cap_preset', 'ui_mm_quality_presets', 'list_presets', ('_preset', PRESET, 'restart')),
    ('cap_resolution', 'ui_mm_resolution', 'list_resolution', ('vid_mode', VIDEO, 'vid')), ('cap_window_mode', 'ui_mm_window_mode', 'list_window_mode', ('vid_window_mode', VIDEO, 'vid')),
    ('cap_fps_limit', 'ui_mm_fps_limit', 'list_fps_limit', ('vid_fps_limit', VIDEO, 'runtime')), ('cap_vsync', 'ui_mm_vsync', 'check_vsync', ('rs_v_sync', VIDEO, 'runtime')),
    ('cap_gamma', 'ui_mm_gamma', 'track_gamma', ('rs_c_gamma', VIDEO, 'runtime')), ('cap_contrast', 'ui_mm_contrast', 'track_contrast', ('rs_c_contrast', VIDEO, 'runtime')),
    ('cap_brightness', 'ui_mm_brightness', 'track_brightness', ('rs_c_brightness', VIDEO, 'runtime')), ('cap_fov', 'ui_mm_fov', 'track_fov', ('fov', VIDEO, 'runtime'), {'step': 1}),
    ('cap_hud_fov', 'ui_mm_hud_fov', 'track_hud_fov', ('hud_fov', VIDEO, 'runtime'), {'step': 0.05}), ('cap_fullscreen', 'ui_mm_fullscreen', 'check_fullscreen', ('rs_fullscreen', VIDEO, 'vid')),
    ('cap_color_correction', 'ui_mm_color_correction', None, None), ('cap_color_r', 'ui_mm_color_r', 'track_color_r', ('r__color_base_r', VIDEO, 'runtime'), {'step': 0.01}),
    ('cap_color_g', 'ui_mm_color_g', 'track_color_g', ('r__color_base_g', VIDEO, 'runtime'), {'step': 0.01}), ('cap_color_b', 'ui_mm_color_b', 'track_color_b', ('r__color_base_b', VIDEO, 'runtime'), {'step': 0.01}),
    ('cap_vibrance', 'ui_mm_vibrance', 'track_vibrance_val', ('r2_vibrance_val', VIDEO, 'runtime'), TRACK)]
VALUES = {'cap_fov_value': 9, 'cap_hud_fov_value': 10, 'cap_color_r_val': 13, 'cap_color_g_val': 14, 'cap_color_b_val': 15, 'cap_vibrance_val': 16}
AO = {'buttons': (('disabled', 'st_opt_off'), ('gtao', 'ui_mm_gtao'))}
STOCK_ADVANCED = [
    ('cap_vis_dist', 'ui_mm_vis_distance', 'track_vis_dist', ('rs_vis_distance', ADVANCED), TRACK), ('cap_geometry_lod', 'ui_mm_geometry_lod', 'track_geometry_lod', ('r__geometry_lod', ADVANCED), TRACK),
    ('cap_detail_density', 'ui_mm_detail_density', 'track_detail_density', ('r__detail_density', ADVANCED, 'restart'), {'step': 0.1, 'invert': 1}),
    ('cap_detail_radius', 'ui_mm_detail_radius', 'track_detail_radius', ('r__detail_radius', ADVANCED, 'restart'), {'step': 10, 'is_integer': 1}),
    ('cap_detail_height', 'ui_mm_detail_height', 'track_detail_height', ('r__detail_height', ADVANCED), TRACK), ('cap_r__detail_height', 'ui_mm_detail_height', 'track_r__detail_height', ('r__detail_height', ADVANCED), TRACK),
    ('cap_texture_lod', 'ui_mm_texture_quality', 'track_texture_lod', ('texture_lod', ADVANCED, 'restart'), {'invert': 1, **WHOLE}), ('cap_aniso', 'ui_mm_anisotropic', 'track_aniso', ('r__tf_aniso', ADVANCED), {'step': 4, 'is_integer': 1}),
    ('cap_ssample', 'ui_mm_supersample', 'track_ssample', ('r__supersample', ADVANCED, 'vid'), WHOLE), (None, None, 'combo_ssample', ('r3_msaa', ADVANCED)),
    ('cap_r2_sun_shafts_value', 'ui_mm_r2_shafts_value', 'track_r2_sun_shafts_value', ('r2_sss_intensity', ADVANCED), TRACK), ('cap_r2_ss_shafts', 'ui_mm_r2_ss_shafts', 'check_r2_ss_shafts', ('r2_sss_enable', ADVANCED, 'vid')),
    ('cap_r2_gloss_factor', 'ui_mm_r2_gloss_factor', 'track_r2_gloss_factor', ('r2_gloss_factor', ADVANCED), {'step': 1}), ('cap_r2_sun', 'ui_mm_r2_sun', 'check_r2_sun', ('r2_sun', VIDEO)),
    ('cap_r2_sun_details', 'ui_mm_r2_sun_details', 'check_r2_sun_details', ('r2_sun_details', VIDEO)), ('cap_r__actor_body', 'ui_mm_r__actor_body', 'check_r__actor_body', None),
    ('cap_vsync', 'ui_mm_vsync', 'check_vsync', ('rs_v_sync', ADVANCED, 'vid')), ('cap_60hz', 'ui_mm_60_hz', 'check_60hz', None),
    ('cap_r1_detail_textures', 'ui_mm_r1_detail_textures', 'check_r1_detail_textures', ('r1_detail_textures', VIDEO)), ('cap_r2_detail_bump', 'ui_mm_r2_detail_bump', 'check_r2_detail_bump', ('r2_detail_bump', VIDEO)),
    ('cap_r2_steep_parallax', 'ui_mm_r2_steep_parallax', 'check_r2_steep_parallax', ('r2_steep_parallax', VIDEO)), ('cap_shadow_map', 'ui_mm_smap_size', 'combo_shadow_map', ('r2_shadow_map_size', VIDEO, 'restart')),
    ('cap_r2_sun_quality', 'ui_mm_r2_sun_quality', 'list_r2_sun_quality', ('r2_sun_quality', VIDEO)), ('cap_r3_dynamic_wet_surfaces', 'ui_mm_r3_dynamic_wet_surfaces', 'check_r3_dynamic_wet_surfaces', ('r3_dynamic_wet_surfaces', VIDEO)),
    ('cap_r3_volumetric_smoke', 'ui_mm_r3_volumetric_smoke', 'check_r3_volumetric_smoke', ('r3_volumetric_smoke', VIDEO)), ('cap_light_distance', 'ui_mm_light_distance', 'track_light_distance', ('r2_slight_fade', ADVANCED)),
    ('cap_npc_torch', 'ui_mm_npc_torch', 'check_npc_torch', ('ai_use_torch_dynamic_lights', ADVANCED)), ('cap_particles_distance', 'ui_mm_sun_quality', 'track_particles_distance', ('r2_ls_squality', ADVANCED), TRACK),
    ('cap_bloom', 'ui_mm_bloom', 'track_bloom', ('r2_ls_bloom_kernel_scale', ADVANCED), TRACK), ('cap_sharp', 'ui_mm_sharp', 'track_sharp', ('r2_lumasharpen', ADVANCED), TRACK),
    ('cap_aberration', 'ui_mm_abberation', 'track_aberration', ('r2_aberration_val', ADVANCED), TRACK), ('cap_fxaa', 'ui_mm_fxaa', 'check_fxaa', ('r2_fxaa', ADVANCED)),
    ('cap_technicolor', 'ui_mm_technicolor', 'check_technicolor', ('r2_technicolor', ADVANCED, 'vid')), ('cap_vignette', 'ui_mm_vignette', 'check_vignette', ('r2_vignette', ADVANCED, 'vid')),
    ('cap_lenswater', 'ui_mm_lenswater', 'check_lenswater', ('r2_lenswater', ADVANCED, 'vid')), ('cap_lensdirt', 'ui_mm_lensdirt', 'check_lensdirt', ('r2_lensdirt', ADVANCED, 'vid')),
    ('cap_reflections', 'ui_mm_reflections', 'check_reflections', ('r2_reflections', ADVANCED, 'restart')), ('cap_sun_shafts', 'ui_mm_sun_shafts', 'combo_sun_shafts', ('r2_sun_shafts', VIDEO, 'vid')),
    ('cap_ao', 'ui_mm_ssao_text', 'radio_tab_ao_options', ('r2_ssao_mode', VIDEO), AO), ('cap_ssao', 'ui_mm_ssao_quality', 'combo_ssao', ('r2_ssao', VIDEO)),
    ('cap_soft_water', 'ui_mm_soft_water', 'check_soft_water', ('r2_soft_water', ADVANCED, 'vid')), ('cap_soft_particles', 'ui_mm_soft_particles', 'check_soft_particles', ('r2_soft_particles', ADVANCED, 'vid')),
    ('cap_dof', 'ui_mm_dof', 'check_dof', ('r2_dof_enable', ADVANCED, 'vid')), ('cap_volumetric_light', 'ui_mm_volumetric_light', 'check_volumetric_light', ('r2_volumetric_lights', ADVANCED, 'vid')),
    ('cap_r3_msaa_alphatest', 'ui_mm_msaa_alphatest', 'combo_r3_msaa_alphatest', ('r3_msaa_alphatest', VIDEO)), ('cap_r3_msaa_opt', 'ui_mm_r3_DX10_1', 'check_r3_msaa_opt', ('r3_msaa_opt', ADVANCED, 'vid')),
    ('cap_r4_tessellation', 'ui_mm_r4_enable_tessellation', 'check_r4_tessellation', ('r4_enable_tessellation', ADVANCED, 'vid'))]
SAID = {'buttons': (('none', 'ui_mm_cc_none'), ('storyonly', 'ui_mm_cc_storyonly'), ('all', 'ui_mm_cc_all'))}
STOCK_SOUND = [
    ('cap_mastervolume', 'ui_mm_master_volume', 'track_mastervolume', ('snd_volume_eff', SOUND)), ('cap_musicvolume', 'ui_mm_music_volume', 'track_musicvolume', ('snd_volume_music', SOUND)),
    ('cap_snd_device', 'ui_mm_snd_device', 'list_snd_device', ('snd_device', SOUND)), ('cap_check_eax', 'ui_mm_eax', 'check_eax', ('snd_efx', SOUND)),
    ('cap_check_dynamic_music', 'ui_mm_dynamic_music', 'check_dynamic_music', ('g_dynamic_music', SOUND)), ('cap_captioning', 'ui_mm_cc_captioning', 'tab_captioning', None, SAID),
    ('cap_check_closed_captions', 'ui_mm_cc_icc', 'check_closed_captions', None)]
STOCK_CONTROLS = [
    ('cap_aim_toggle', 'ui_mm_aim_toggle', 'check_aim_toggle', ('wpn_aim_toggle', CONTROLS)), ('cap_check_mouseinvert', 'ui_mm_invert_mouse', 'check_mouseinvert', ('mouse_invert', CONTROLS)),
    ('cap_mousesens', 'ui_mm_mouse_sense', 'track_mousesens', ('mouse_sens', CONTROLS), {'step': 0.01})]


def video_after(p, s, y):
    for tag, row in VALUES.items():
        p.text(tag, s.at + s.wide - 80, 14 + row * ROW, 80, ROW, '', 20, align='r')
    press(p, 'btn_advanced', s.at, y + 6, s.wide, words='ui_mm_advanced')


def advanced_before(p, s):
    p.leaf('scroll_v', MARGIN, 10, s.row + 26, s.body - 80, always_show_scroll=0, vert_interval=0)
    p.raw('<templ_item width="%s" height="%s"/>' % (num(s.row * U * p.kx), num(ROW * U)))


def advanced_after(p, s, y):
    press(p, 'btn_to_simply', s.at, s.body - 60, s.wide, words='ui_mm_simply')


def controls_after(p, s, y):
    """The table of keys of the old kind (CUIKeyBinding)."""
    p.leaf('cap_keyboardsetup', 0, 0, 1, 1)
    first, second, wide = 380, 200, s.row
    tall = s.body - y - 90
    with p.node('key_binding', MARGIN, y + 10, wide, tall):
        for tag, x, w, words in (('header_1', 0, first, 'ui_mm_action'), ('header_2', first, second, 'ui_mm_key'), ('header_3', first + second, wide - first - second, 'ui_mm_alternative')):
            with p.node(tag, x, 0, w, 32):
                p.text('auto_static', 0, 0, w, 32, words, 18, 'text_muted')
        p.leaf('frame', 0, 36, wide, tall - 36)
        with p.node('list', 0, 36, wide, tall - 36, item_height=num(34 * U), always_show_scroll=1):
            p.leaf('group_name', **p.font(21, False), color='$accent')
            p.leaf('item_text', **p.font(20, False), color='$text')
        with p.node('scroll_view', 0, 36, wide, tall - 36, always_show_scroll=1, vert_interval=3):
            p.text('item_group', 0, 0, wide - 30, 34, '', 21, 'accent')
            p.text('item_key', 0, 0, wide - 30, 34, '', 20)
    press(p, 'btn_default', s.at, s.body - 60, s.wide, words='ui_mm_default')


AFTER = {'tab_video': video_after, 'video_adv': advanced_after, 'tab_controls': controls_after}


# ---- the window
def templates(p, s):
    """What the rows of a list are made from."""
    p.leaf('scroll_v', MARGIN, 10, s.row + 26, s.body - 14, always_show_scroll=0, vert_interval=0)
    p.raw('<templ_header width="%s" height="%s"/>' % (num(s.row * U * p.kx), num(TITLE * U)))
    p.head('cap_header', TEXT, 12, 420, 34, '', 24)
    p.leaf('rule_header', 0, 30, s.row, 1.5, shape='rule')
    p.raw('<templ_item width="%s" height="%s" shape="option_row"/>' % (num(s.row * U * p.kx), num(ROW * U)))
    p.raw('<templ_item_many width="%s" height="%s" shape="option_row_many"/>' % (num(s.row * U * p.kx), num(ROW * U)))
    p.raw('<templ_more width="%s" height="%s"/>' % (num(s.row * U * p.kx), num((ROW + 32) * U)))
    press(p, 'more', TEXT, 16, s.row - 2 * TEXT)
    p.text('cap_item', TEXT, 0, s.at - TEXT - 14, ROW, '', 21, complex_mode=1)
    p.text('readout', s.at - 116, 0, 100, ROW, '', 20, align='r')


def made(p, s):
    """The controls of rows without a node of their own."""
    drop(p, 'list', s.at, 4, s.wide)
    box(p, 'check', s.at, 8)
    slide(p, 'track', s.at, 7, s.wide)
    press(p, 'button', s.at, 3, s.wide)
    half = s.wide / 2 - 4
    drop(p, 'list_first', s.at, 4, half, shape='field')
    drop(p, 'list_second', s.at + half + 8, 4, half, shape='field')
    column(p, 'cap_first', s.at + 14, half - 14, 'ui_mm_af_period_good', 'l')
    column(p, 'cap_second', s.at + half + 22, half - 14, 'ui_mm_af_period_bad', 'l')
    drop(p, 'list_event', s.at, 4, s.wide - TASK - 8, shape='field')
    box(p, 'check_event', s.at + s.wide - TASK / 2 - 14, 8, shape='check')
    column(p, 'cap_event', s.at + s.wide - TASK - 14, TASK + 28, 'ui_mm_af_task_short')


def steel(p, s, posts):
    """The panes at the left, the strip of hints, the steel round everything; at the right stays a hole."""
    right = s.view[0]
    p.plain(0, 0, right, p.H, 'case')
    p.plain(right, s.bottom, p.W - right, p.H - s.bottom, 'case')
    p.plain(POST, s.bottom + BAR, p.W - 2 * POST, STRIP, 'strip')
    p.plain(0, s.bottom, p.W, BAR, 'bar')
    for x in posts:
        p.post(x, POST, s.body)
    p.plain(0, 0, p.W, POST, 'post')
    p.plain(0, p.H - POST, p.W, POST, 'post')
    p.post(0, 0, p.H)
    p.post(p.W - POST, 0, p.H)


def options(p):
    s = Panes(p)
    with p.node('background', 0, 0, p.W, p.H):
        steel(p, s, (s.rows[0] - POST, s.view[0] - POST))
    with p.node('main_dialog'):
        p.leaf('dialog', 0, 0, p.W, p.H)
        p.head('cap_options', s.pages[0] + 34, 18, s.pages[1] - 48, 36, '', 24)
        with p.node('tab', s.pages[0] + 14, 70, s.pages[1] - 28, 884, accelerators=1):
            for i, (name, words) in enumerate(PAGES):
                with p.node('button', 0, i * 88, s.pages[1] - 28, 80, id=name):
                    p.leaf('shape', style='option_page')
                    p.leaf('text', text=words, x_=num(20 * U * p.kx), **p.font(26, True), align='l', vert_align='c')
        p.leaf('view', s.view[0], s.top, s.view[1], s.body)
        with p.node('view_words', s.view[0], s.bottom - 100, s.view[1], 100, shape='case'):
            p.bar(0, 0, s.view[1])
        p.text('view_words_text', 28, BAR + 22, s.view[1] - 56, 30, '', 21, valign='t', complex_mode=1)
        p.leaf('hint_strip', POST, s.bottom + BAR, p.W - 2 * POST, STRIP)
        p.button('btn_accept', POST + 8, s.bottom + BAR + 2, 200, 'ui_mm_apply', h=STRIP - 4, size=22)
        p.button('btn_cancel', POST + 216, s.bottom + BAR + 2, 200, 'ui_mm_cancel', h=STRIP - 4, size=22)
    p.leaf('tab_size', s.rows[0], s.top, s.rows[1], s.body)
    with p.node('option_list'):
        templates(p, s)
        made(p, s)
    with p.node('keep_scale', 52, 126, 594, 26, horz=1, min=0, max=15, pos=15):
        p.leaf('progress', shape='keep_scale')
    controls(p, s, 'video_page', VIDEO_ROWS)
    controls(p, s, 'sound_page', SOUND_ROWS)
    controls(p, s, 'controls_page', CONTROL_ROWS)
    with p.node('tab_gameplay'):
        for tag, command, group in GAME_ROWS:
            box(p, tag, s.at, 8, bound=(command, group))
        for tag, words in (('cap_check_crosshair', 'ui_mm_show_crosshair'), ('cap_check_dyn_crosshair', 'ui_mm_dyn_crosshair'), ('cap_check_show_weapon', 'ui_mm_show_weapon'),
                           ('cap_check_dist', 'ui_mm_crosshair_distance'), ('cap_check_tips', 'ui_mm_tips'), ('cap_check_crouch_toggle', 'ui_mm_crouch_toggle'),
                           ('cap_check_important_save', 'ui_mm_important_save'), ('cap_check_hud_draw', 'ui_mm_hud_draw_info'), ('cap_check_map_draw', 'ui_mm_hud_draw_map'),
                           ('cap_auto_continue_on_load', 'ui_mm_auto_continue_on_load'), ('cap_check_axr', '')):
            p.text(tag, TEXT, 0, s.at - TEXT - 14, ROW, words, 21, complex_mode=1)
        box(p, 'check_axr', s.at, 8)
        press(p, 'btn_axr', s.at, 3, s.wide)
        drop(p, 'list_axr', s.at, 4, s.wide)
        templates(p, s)
    stock(p, s, 'tab_video', STOCK_VIDEO)
    stock(p, s, 'video_adv', STOCK_ADVANCED, advanced_before)
    stock(p, s, 'tab_sound', STOCK_SOUND)
    stock(p, s, 'tab_controls', STOCK_CONTROLS)
    # the line of a download the stock window of the options had
    p.leaf('download_static', p.W - 700, p.H - 120, 680, 100, shape='case')
    p.text('download_text', p.W - 680, p.H - 112, 500, 36, 'mm_mp_progress', 20)
    with p.node('progress_download', p.W - 680, p.H - 64, 500, 16, horz=1, min=0, max=100, pos=0):
        p.leaf('progress', shape='sys_bar_fill')
        p.leaf('background', shape='sys_bar_track')
    p.button('btn_cancel_download', p.W - 160, p.H - 92, 130, 'mm_mp_cancel', size=22)


# ---- the window of the weather
EVENTS = [('blowout', 'st_cap_af_blowout'), ('psi_storm', 'st_cap_af_psi_storm'), ('fallout', 'st_cap_af_fallout')]
WEATHER = [('btn_weather_options', 'st_cap_af_weather_options'), ('btn_event_options', 'st_cap_af_event_options'), ('btn_season_options', 'st_cap_af_season_options')]
MOONS = [('8days', 'st_cap_moon_cycle_length_8'), ('28days', 'st_cap_moon_cycle_length_28')] + [('moon%d' % i, 'st_cap_moon_phase_%d' % i) for i in range(8)]


def atmosfear(p):
    s = Panes(p)
    with p.node('background', 0, 0, p.W, p.H):
        steel(p, s, (s.rows[0] - POST, s.view[0] - POST))
    with p.node('main_dialog'):
        p.leaf('dialog', 0, 0, p.W, p.H)
        for i, (tag, words) in enumerate(WEATHER + [('btn_moon_options', 'st_cap_af_moon_options'), ('btn_default_options', 'ui_mm_default')]):
            with p.node(tag, s.pages[0] + 14, 70 + i * 88, s.pages[1] - 28, 80):
                p.leaf('shape', style='option_page')
                p.leaf('text', text=words, x_=num(20 * U * p.kx), **p.font(26, True), align='l', vert_align='c')
        p.button('btn_accept', p.W - POST - 428, s.bottom + BAR + 2, 210, 'ui_mm_apply', h=STRIP - 4, size=22, accel='gpSTART')
        p.button('btn_cancel', p.W - POST - 212, s.bottom + BAR + 2, 204, 'ui_mm_cancel', h=STRIP - 4, size=22, accel='ui_back')
    p.leaf('tab_size', s.rows[0], s.top, s.rows[1], s.body)
    with p.node('option_list'):
        templates(p, s)
    with p.node('event_page'):
        for name, _ in EVENTS:
            box(p, 'check_enable_' + name, s.at, 8)
            drop(p, 'list_%s_freq' % name, s.at, 4, s.wide)
            drop(p, 'list_%s_task' % name, s.at, 4, s.wide)
    with p.node('season_page'):
        drop(p, 'list_season', s.at, 4, s.wide, length=14)
        drop(p, 'list_season_day', s.at, 4, s.wide, length=10)
        box(p, 'check_season_weather', s.at, 8)
    half = s.wide / 2 - 4
    with p.node('weather_page'):
        p.raw('<templ_level width="%s" height="%s" shape="option_row_many"/>' % (num(s.row * U * p.kx), num(ROW * U)))
        p.text('cap_level', TEXT, 0, s.at - TEXT - 14, ROW, '', 21, complex_mode=1)
        column(p, 'cap_period_good', s.at + 14, half - 14, 'ui_mm_af_period_good', 'l')
        column(p, 'cap_period_bad', s.at + half + 22, half - 14, 'ui_mm_af_period_bad', 'l')
        drop(p, 'list_period_good', s.at, 4, half, shape='field')
        drop(p, 'list_period_bad', s.at + half + 8, 4, half, shape='field')
    # the pages an older script of this window builds itself
    with p.node('event_dialog'):
        for i, (name, words) in enumerate(EVENTS):
            y = 20 + i * (TITLE + 3 * ROW + 20)
            p.head('cap_af_' + name, TEXT, y, s.at, TITLE, words, 24)
            y += TITLE
            for n, (tag, said) in enumerate((('cap_check_enable_' + name, 'st_cap_check_event_enable'), ('cap_%s_freq' % name, 'st_cap_freq'), ('cap_%s_task' % name, 'st_cap_task'))):
                p.text(tag, TEXT, y + n * ROW, s.at - TEXT - 14, ROW, said, 21)
            box(p, 'check_enable_' + name, s.at, y + 8, shape='check')
            drop(p, 'list_%s_freq' % name, s.at, y + ROW + 4, s.wide, shape='field')
            drop(p, 'list_%s_task' % name, s.at, y + 2 * ROW + 4, s.wide, shape='field')
    with p.node('weather_dialog'):
        p.leaf('scroll_v', MARGIN, 10, s.row + 26, s.body - 14, always_show_scroll=1, vert_interval=0)
        p.raw('<templ_item width="%s" height="%s"/>' % (num(s.row * U * p.kx), num(ROW * U)))
        p.text('cap_name', TEXT, 0, s.at - TEXT - 14, ROW, '', 21)
        drop(p, 'list_period', s.at, 4, half, shape='field')
    with p.node('moon_dialog'):
        p.head('cap_moon_phases', TEXT, 20, s.at, TITLE, 'st_cap_moon_phases', 24)
        p.text('cap_moon_frequency', TEXT, 74, s.at - TEXT, ROW, 'st_cap_moon_cycle_length', 21)
        p.text('cap_moon_static', s.at, 74, s.wide, ROW, 'st_cap_moon_static', 21)
        with p.node('radio_moon_phase', TEXT, 74 + ROW, s.row - TEXT, 8 * ROW, radio=1):
            p.leaf('options_item', entry='opt_moon_phase', group='mm_opt_atmosfear')
            for i, (name, words) in enumerate(MOONS):
                x, line = (0, i) if i < 2 else (s.at - TEXT, i - 2)
                with p.node('button', x, line * ROW + 8, s.at - TEXT - 14, 28, id=name):
                    p.leaf('shape', style='check')
                    p.leaf('text', text=words, x_=num(42 * U * p.kx), **p.font(21, False), align='l', vert_align='c', color='$text')


# ---- the questions
QUESTIONS = {
    'apply': ('ui_mm_ask_apply', 818, 204, [('button_yes', 'ui_mm_apply', 'button_primary'), ('button_no', 'ui_mm_ask_leave', 'button'), ('button_cancel', 'ui_mm_cancel', 'button')]),
    'defaults': ('ui_mm_ask_defaults', 818, 204, [('button_yes', 'ui_mm_ask_restore', 'button_primary'), ('button_no', 'ui_mm_cancel', 'button')]),
    'restart': ('ui_mm_ask_restart', 818, 204, [('button_yes', 'ui_mm_ask_restart_now', 'button_primary'), ('button_no', 'ui_mm_ask_later', 'button')]),
    'keep': ('ui_mm_ask_keep_screen', 698, 260, [('button_yes', 'ui_mm_ask_keep', 'button_primary'), ('button_no', 'ui_mm_ask_restore', 'button')]),
}


def question(p, kind):
    words, w, h, buttons = QUESTIONS[kind]
    side, big = POST + 22, 56
    h += 2 * POST
    with p.node('message_box_options_' + kind, (p.W - w) / 2, (p.H - h) / 2, w, h, type='yes_no_cancel' if len(buttons) == 3 else 'yes_no', shape='case',
                refuse_first=1):
        p.plain(0, 0, w, POST, 'post')
        p.plain(0, h - POST, w, POST, 'post')
        p.post(0, 0, h)
        p.post(w - POST, 0, h)
        y = h - POST - 20 - big
        room = 62 if kind == 'keep' else 0
        p.text('message_text', side, POST + 12, w - 2 * side, y - POST - 24 - room, words, 22, align='c', complex_mode=1)
        each = (w - 2 * POST - 40 - 10 * (len(buttons) - 1)) / len(buttons)
        for i, (tag, said, style) in enumerate(buttons):
            with p.node(tag, POST + 20 + i * (each + 10), y, each, big, check_mode=0):
                p.leaf('window_name', text=tag)
                p.leaf('shape', style=style)
                p.leaf('text', text=said, **p.font(24, True), align='c', vert_align='c')


def names(page, rows, *more):
    return [page + ':' + tag for row in rows for tag in (row[0], row[2]) if tag] + [page + ':' + tag for tag in more]


if __name__ == '__main__':
    own = [page + ':' + row[0] for page, rows in (('video_page', VIDEO_ROWS), ('sound_page', SOUND_ROWS), ('controls_page', CONTROL_ROWS), ('tab_gameplay', GAME_ROWS)) for row in rows]
    layout.write('ui_mm_opt.xml', options, keeps=[
        'background', 'main_dialog:dialog', 'main_dialog:cap_options', 'main_dialog:btn_accept', 'main_dialog:btn_cancel', 'main_dialog:tab:button',
        'main_dialog:view', 'main_dialog:view_words', 'main_dialog:view_words_text', 'main_dialog:hint_strip', 'tab_size', 'keep_scale',
        'sound_page:list_radio_station', 'sound_page:place_radio_station', 'sound_page:place_cc_captioning', 'sound_page:place_cc_icc',
        'controls_page:button_keyb_default', 'controls_page:cap_key', 'controls_page:key_primary', 'controls_page:key_secondary', 'controls_page:key_pad',
        'controls_page:cap_key_primary', 'controls_page:cap_key_secondary', 'controls_page:cap_key_pad', 'tab_gameplay:check_axr', 'tab_gameplay:list_axr',
        'tab_gameplay:btn_axr', 'tab_gameplay:cap_check_axr', 'tab_gameplay:scroll_v', 'tab_gameplay:templ_item', 'tab_gameplay:templ_header', 'tab_gameplay:cap_header',
        'tab_controls:key_binding:list:item_text', 'tab_controls:key_binding:scroll_view:item_key', 'tab_controls:key_binding:frame', 'tab_controls:key_binding:header_3',
        'tab_controls:btn_default', 'tab_controls:cap_keyboardsetup', 'video_adv:scroll_v', 'video_adv:templ_item', 'video_adv:btn_to_simply', 'tab_video:btn_advanced',
        'download_static', 'download_text', 'progress_download', 'btn_cancel_download'] + own +
        ['option_list:' + tag for tag in 'scroll_v templ_header cap_header rule_header templ_more more templ_item templ_item_many cap_item readout list check track button list_first '
                                        'list_second cap_first cap_second list_event check_event cap_event'.split()] +
        names('tab_video', STOCK_VIDEO, *VALUES) + names('video_adv', STOCK_ADVANCED) + names('tab_sound', STOCK_SOUND) + names('tab_controls', STOCK_CONTROLS))
    layout.write('ui_mm_atmosfear_options.xml', atmosfear, keeps=[
        'background', 'main_dialog:dialog', 'main_dialog:btn_accept', 'main_dialog:btn_cancel', 'tab_size', 'option_list:scroll_v', 'option_list:cap_item',
        'weather_page:templ_level', 'weather_page:cap_level', 'weather_page:list_period_good', 'weather_page:list_period_bad', 'season_page:list_season',
        'season_page:list_season_day', 'season_page:check_season_weather', 'weather_dialog:cap_name', 'weather_dialog:list_period', 'weather_dialog:templ_item',
        'weather_dialog:scroll_v', 'moon_dialog:radio_moon_phase:button'] + ['main_dialog:' + tag for tag, _ in WEATHER] +
        [page + ':' + tag % name for name, _ in EVENTS for page in ('event_page', 'event_dialog') for tag in ('check_enable_%s', 'list_%s_freq', 'list_%s_task')])
    for kind, (_, _, _, buttons) in QUESTIONS.items():
        box_name = 'message_box_options_' + kind
        layout.write(box_name + '.xml', question, kind=kind, keeps=[box_name + ':message_text'] + [box_name + ':' + tag for tag, _, _ in buttons])
