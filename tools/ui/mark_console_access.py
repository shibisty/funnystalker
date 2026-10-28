# net1061: одноразовая разметка колонки "Доступ" в doc/console_commands.md. Дальше колонку правят руками,
# а tools/ui/gen_console_access.py собирает из неё src/xrEngine/console_access.inl.
import re, pathlib
p = pathlib.Path(__file__).resolve().parents[2] / 'doc' / 'console_commands.md'
SDK_ONLY = {
 'Общее': set(),
 'Игра': 'alife_freecam jump_to_level g_god g_no_clip g_unlimitedammo g_spawn g_spawn_to_inventory time_factor time_factor_single start_time_single g_game_difficulty g_p2_respawn_at_start dbg_cleanup_tasks g_sleep_time wpn_aim_diag'.split(),
 'Камера и HUD': 'cam_trace demo_play demo_record demo_set_cam_position'.split(),
 'Звук': 'world_wind g_jump_buffer g_air_crouch'.split(),
 'Интерфейс': 'ui_time_factor time_dilation_inventory time_dilation_pda'.split(),
 'Сеть': 'net_dedicated_sleep net_dbg_dump_export_obj net_dbg_dump_import_obj sv_console_update_rate sv_dedicated_server_update_rate net_sv_clearstats net_sv_update_rate net_sv_pending_lim net_sv_gpmode net_sv_log_data g_eventdelay sv_kick_id sv_listplayers sv_remove_weapon sv_remove_corpse sv_no_auth_check sv_ignore_version_mismatch net_dbg_dump_update_write net_dbg_dump_update_read sv_client_reconnect_time sv_max_ping_limit net_compressor_enabled net_compressor_gather_stats sv_write_update_bin sv_traffic_optimization_level'.split(),
 'Статистика и диагностика': 'stat_dump frame_hold rdoc_capture rdoc_capture_on_switch rdoc_ui rdoc_status rs_cam_pos stat_memory flight_dump'.split(),
}
ALL_SDK_SECTIONS = ('ИИ и A-Life', 'Скрипты Lua', 'SDK', 'Только в Debug-сборке')
PHYS_CLIENT = re.compile(r'^(dg_|fx_)')
RENDER_SDK = re.compile(r'debug|dump|capture|wireframe|^rs_render_statics$|^stat_|^res_dump|render_memory_stats|^ui_test$|gpu_passes|hom_depth_draw|reset_refs_watch|^r__step|_test$|census|^cam_lock')
def sdk_only(sec, n):
    if sec in ALL_SDK_SECTIONS: return True
    if sec == 'Физика': return not PHYS_CLIENT.match(n) or 'debug' in n or n == 'dg_portal_dbg'
    if sec.startswith('Рендер') or sec.startswith('Окно'): return bool(RENDER_SDK.search(n))
    return n in SDK_ONLY.get(sec, ())
sec = ''; out = []
for l in p.read_text(encoding='utf-8').split('\n'):
    if l.startswith('## '): sec = l[3:].strip()
    if l.startswith('| Команда |') and not l.rstrip().endswith('Доступ |'):
        l = l.rstrip() + ' Доступ |'
    elif re.match(r'\|---\|', l) and l.count('|') == 5:
        l = l.rstrip() + '---|'
    else:
        m = re.match(r'\|\s*`([A-Za-z0-9_]+)[^`]*`', l)
        if m and l.rstrip().endswith('|') and not re.search(r'\| (SDK|SDK, клиент) \|$', l):
            l = l.rstrip() + (' SDK |' if sdk_only(sec, m.group(1)) else ' SDK, клиент |')
    out.append(l)
p.write_text('\n'.join(out), encoding='utf-8')
