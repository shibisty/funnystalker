// net971 (U5.2): группы действий для вкладок «Управление» (как configs/ui/ui_keybinding.xml).
// Подпись - id строки из таблицы текстов игры (ui.text), действие - имя консольной команды bind.
export const KEY_GROUPS = [
    { id: 'kb_grp_movement', actions: [['kb_forward', 'forward'], ['kb_backward', 'back'], ['kb_left_strafe', 'lstrafe'],
        ['kb_right_strafe', 'rstrafe'], ['kb_jump', 'jump'], ['kb_crouch', 'crouch'], ['kb_always_run', 'accel'],
        ['kb_sprint', 'sprint_toggle'], ['kb_left_lookout', 'llookout'], ['kb_right_lookout', 'rlookout']] },
    { id: 'kb_grp_weapons', actions: [['kb_weapon1', 'wpn_1'], ['kb_weapon2', 'wpn_2'], ['kb_weapon3', 'wpn_3'],
        ['kb_weapon4', 'wpn_4'], ['kb_weapon5', 'wpn_5'], ['kb_weapon6', 'wpn_6'], ['kb_wpn_next', 'wpn_next'],
        ['kb_next_slot', 'next_slot'], ['kb_prev_slot', 'prev_slot'], ['kb_fire', 'wpn_fire'], ['kb_zoom', 'wpn_zoom'],
        ['kb_reload', 'wpn_reload'], ['kb_func', 'wpn_func'], ['kb_firemode_next', 'wpn_firemode_next'],
        ['kb_firemode_prev', 'wpn_firemode_prev']] },
    { id: 'kb_grp_inventory', actions: [['kb_inventory', 'inventory'], ['kb_active_jobs', 'active_jobs'],
        ['kb_torch', 'torch'], ['kb_detector', 'show_detector'], ['kb_night_vision', 'night_vision'],
        ['kb_quick_use_1', 'quick_use_1'], ['kb_quick_use_2', 'quick_use_2'], ['kb_quick_use_3', 'quick_use_3'],
        ['kb_quick_use_4', 'quick_use_4'], ['kb_drop', 'drop']] },
    { id: 'kb_grp_common', actions: [['kb_pause', 'pause'], ['kb_use', 'use'], ['kb_screenshot', 'screenshot'],
        ['kb_quit', 'quit'], ['kb_console', 'console'], ['ui_mm_save_game', 'quick_save'], ['ui_mm_load_game', 'quick_load']] },
    { id: 'kb_grp_direction', actions: [['kb_left', 'left'], ['kb_right', 'right'], ['kb_up', 'up'], ['kb_down', 'down']] },
    { id: 'kb_grp_multiplayer', actions: [['kb_artefact', 'artefact'], ['kb_scores', 'scores'], ['kb_chat', 'chat'],
        ['kb_chat_team', 'chat_team'], ['kb_buy_menu', 'buy_menu'], ['kb_skin_menu', 'skin_menu'],
        ['kb_team_menu', 'team_menu'], ['kb_vote_begin', 'vote_begin'], ['kb_vote_menu', 'vote'],
        ['kb_vote_yes', 'vote_yes'], ['kb_vote_no', 'vote_no']] },
];
