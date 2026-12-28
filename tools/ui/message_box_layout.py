# Writes the questions of the game (message_box.xml): every template of the original file, of its type and with its words, in
# the steel of the new windows. A template is opened by its name by the engine, by scripts and by mods, so none may go.
import layout
from layout import BUTTON, FIELD, POST
from system_windows_layout import BIG, GAP, SIDE, middle

YES_NO = (('button_yes', 'Btn_Yes'), ('button_no', 'Btn_No'))
OK_CANCEL = (('button_yes', 'Btn_OK'), ('button_no', 'Btn_Cancel'))
OK = (('button_ok', 'Btn_OK'),)

# name: type, words, buttons
BOXES = {
    'message_box_change_level': ('yes_no', 'level_changer_invitation', YES_NO),
    'message_box_change_level_disabled': ('ok', 'level_changer_invitation', (('button_ok', 'Btn_Yes'),)),
    'message_box_error': ('ok', 'ui_st_error', OK),
    'message_box_empty_file_name': ('ok', 'ui_st_file_name_is_empty', OK),
    'message_box_delete_file_name': ('yes_no', 'ui_mm_delete_existing_file_q', YES_NO),
    'message_box_file_already_exist': ('yes_no', 'ui_st_file_exist_owerwrite_q', YES_NO),
    'message_box_buy_spawn': ('yes_no', 'a', YES_NO),
    'message_box_quit_windows': ('quit_windows', 'ui_mm_quit_windows_message', YES_NO),
    'message_box_quit_game': ('quit_game', 'ui_st_want_to_leave_game_q', YES_NO),
    'message_box_confirm_load_save': ('yes_no', 'ui_st_load_game_confirm', YES_NO),
    'message_box_invalid_saved_game': ('ok', 'ui_st_invalid_saved_game', OK),
    'message_box_invalid_host': ('ok', 'ui_st_conn_invalid_host', OK),
    'message_box_invalid_pass': ('ok', 'ui_st_conn_invalid_pass', OK),
    'message_box_session_full': ('ok', 'ui_st_conn_sess_full', OK),
    'message_box_server_reject': ('ok', 'ui_st_conn_rejected_server', OK),
    'message_box_cdkey_invalid': ('ok', 'ui_st_conn_cdkey_invalid', OK),
    'message_box_cdkey_in_use': ('ok', 'ui_st_conn_cdkey_in_use', OK),
    'message_box_cdkey_disabled': ('ok', 'ui_st_conn_cdkey_disabled', OK),
    'message_box_different_version': ('ok', 'ui_st_conn_version_differs', OK),
    'message_box_gs_service_not_available': ('ok', 'ui_st_err_gs_not_available', OK),
    'message_box_sb_master_server_connect_failed': ('ok', 'ui_st_err_sb_master_server_conn_fail', OK),
    'msg_box_new_patch': ('yes_no', 'ui_st_conn_new_patch', YES_NO),
    'msg_box_no_new_patch': ('ok', 'ui_st_conn_no_new_patch', OK),
    'cant_vote': ('ok', 'ui_st_voting_disabled', OK),
    'select_map': ('ok', 'ui_st_select_one_map', OK),
    'message_box_restart_game': ('ok', 'ui_mm_need_restart', OK),
    'message_box_check_r2': ('ok', 'ui_st_cant_run_r2', OK),
    'msg_box_patch_download_error': ('ok', 'ui_st_patch_download_error', OK),
    'msg_box_patch_download_success': ('yes_no', 'ui_st_patch_download_success', YES_NO),
    'msg_box_connect_to_master_server': ('ok', 'ui_st_connecting_to_masterserver', (('button_ok', 'ui_mm_cancel'),)),
    'msg_box_kicked_by_server': ('ok', 'ui_st_kicked_by_server', OK),
    'msg_box_error_loading': ('ok', 'ui_st_error_loading', OK),
    'message_box_yes_no': ('yes_no', 'a', YES_NO),
    'message_box_ok': ('ok', 'a', OK),
    'message_box_direct_ip': ('direct_ip', None, OK_CANCEL),
    'message_box_password': ('password', None, OK_CANCEL),
    'message_box_download_level': ('yes_no_copy', 'download_map',
                                   (('button_copy', 'ui_st_btn_copy_url'), ('button_yes', 'ui_st_btn_download_map'), ('button_no', 'Btn_Cancel'))),
    'message_box_gs_info': ('ok', '', (('button_ok', 'Btn_Cancel'),)),
    'message_box_gs_acc_creation': ('info', '', ()),
    'message_box_gs_changing_unick': ('info', '', ()),
    'message_box_gs_result': ('ok', '', OK),
    'message_box_gs_question': ('yes_no', '', YES_NO),
}
# Fields a box asks for: the name of the node after edit_ and cap_, the caption, how many letters.
FIELDS = {
    'message_box_direct_ip': (('host', 'mm_mp_host_port', 24, False), ('password', 'mm_mp_password', 24, True)),
    'message_box_password': (('user_password', 'mm_mp_userpassword', 24, True), ('password', 'mm_mp_password', 24, True)),
}
# What cannot be taken back: the focus stands on the answer that changes nothing.
REFUSE_FIRST = {'message_box_change_level', 'message_box_quit_windows', 'message_box_quit_game', 'message_box_delete_file_name',
                'message_box_file_already_exist', 'message_box_confirm_load_save'}


def box(p, name):
    kind, words, buttons = BOXES[name]
    w, h = 700, 268
    with p.node(name, (p.W - w) / 2, (p.H - h) / 2, w, h, type=kind, shape='case', grows=1, refuse_first=1 if name in REFUSE_FIRST else None):
        p.plain(0, 0, w, POST, 'post')
        p.plain(0, h - POST, w, POST, 'post')
        p.post(0, 0, h)
        p.post(w - POST, 0, h)
        y = h - POST - 20 - BIG
        if words is not None:
            low = y - POST - 24 - (FIELD + 12 if kind == 'yes_no_copy' else 0)
            middle(p, 'message_text', SIDE, POST + 12, w - 2 * SIDE, low, 22, words=words)
        for i, (tag, caption, letters, secret) in enumerate(FIELDS.get(name, ())):
            line = POST + 26 + i * (FIELD + 14)
            p.text('cap_' + tag, SIDE, line, 230, FIELD, caption, 20, 'text_muted')
            with p.node('edit_' + tag, SIDE + 240, line, w - 2 * SIDE - 240, FIELD, max_symb_count=letters, password=1 if secret else None):
                p.leaf('shape', style='field')
                p.leaf('text', x_=6, **p.font(20, False), vert_align='c', color='$text')
        if kind == 'yes_no_copy':
            with p.node('edit_url', SIDE, y - FIELD - 16, w - 2 * SIDE, FIELD, read_only=1, max_symb_count=110):
                p.leaf('shape', style='field')
                p.leaf('text', x_=6, **p.font(20, False), vert_align='c', color='$text')
        room = w - 2 * POST - 40
        each = (room - GAP * (max(len(buttons), 2) - 1)) / max(len(buttons), 2)
        left = (w - each) / 2 if len(buttons) == 1 else POST + 20
        for i, (tag, caption) in enumerate(buttons):
            with p.node(tag, left + i * (each + GAP), y, each, BIG, check_mode=0):
                p.leaf('window_name', text=tag)
                p.leaf('shape', style='button_primary' if tag in ('button_yes', 'button_ok') else 'button')
                p.leaf('text', text=caption, **p.font(24, True), align='c', vert_align='c')


def boxes(p):
    for name in BOXES:
        box(p, name)


if __name__ == '__main__':
    keeps = []
    for name, (kind, words, buttons) in BOXES.items():
        keeps += [name] + ([] if words is None else [name + ':message_text']) + ['%s:%s' % (name, tag) for tag, _ in buttons]
        keeps += ['%s:%s_%s' % (name, part, tag) for tag, *_ in FIELDS.get(name, ()) for part in ('cap', 'edit')]
    layout.write('message_box.xml', boxes, keeps=keeps, under_mods='nodes')
