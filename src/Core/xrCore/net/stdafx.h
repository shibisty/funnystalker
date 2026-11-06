#pragma once

#include "Core/xrCore/common/Common.hpp"
#include "Core/xrCore/xrCore.h"
#include "Core/xrCore/_std_extensions.h"

// DirectPlay8 отсюда ушёл вместе с шагом 7: транспорт - GameNetworkingSockets
// через transport/ (бывший xrNet2). Ни GUID приложения, ни сетевой симулятор DP больше не нужны.
#include "NET_Shared.h"
