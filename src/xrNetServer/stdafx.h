#pragma once

#include "Common/Common.hpp"
#include "xrCore/xrCore.h"
#include "xrCore/_std_extensions.h"

// DirectPlay8 отсюда ушёл вместе с шагом 7: транспорт - GameNetworkingSockets
// через transport/ (бывший xrNet2). Ни GUID приложения, ни сетевой симулятор DP больше не нужны.
#include "NET_Shared.h"
