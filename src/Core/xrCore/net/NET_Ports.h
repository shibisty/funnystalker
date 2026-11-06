#pragma once

// net175 (I2): порты сервера и клиента. Раньше жили в
// xrGameSpy/xrGameSpy_MainDefs.h и были завязаны на базовый порт QR2 GameSpy;
// GameSpy уходит (I3), значения остаются прежними, чтобы не менять ключи
// запуска и настройки у тех, кто уже играет.
#define START_PORT 0
#define END_PORT 65535
#define START_PORT_LAN 5445
#define START_PORT_LAN_SV (START_PORT_LAN + 1)
#define START_PORT_LAN_CL (START_PORT_LAN + 2)
#define END_PORT_LAN (START_PORT_LAN + 250)
