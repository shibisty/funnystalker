#pragma once
// net192 (R4): функции «вида игрока» из level_script.cpp (level.* для
// скриптов). Сервер исполняет их по вызову скрипта и шлёт команду владельцу
// актёра (mp/server/present.h); клиент исполняет их же по команде
// (mp/client/present.cpp).
void hide_indicators();
void hide_indicators_safe();
void show_indicators();
void show_weapon(bool b);
void disable_input();
void enable_input();
void set_snd_volume(float v);
float add_cam_effector(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func);
float add_cam_effector2(LPCSTR fn, int id, bool cyclic, LPCSTR cb_func, float cam_fov);
void remove_cam_effector(int id);
void add_pp_effector(LPCSTR fn, int id, bool cyclic);
void set_pp_effector_factor(int id, float f, float f_sp);
void set_pp_effector_factor2(int id, float f);
void remove_pp_effector(int id);
void add_complex_effector(LPCSTR section, int id);
void remove_complex_effector(int id);
void start_tutorial_local(LPCSTR name, bool remote, u32 serial = 0); // net319; net321 - номер показа
void stop_tutorial();
