#pragma once

// smart_cast for modules below xrGame (architecture step 2c).
//
// xrGame has a typelist-driven smart_cast (xrServerEntities/smart_cast.h) with
// fast paths for its own class hierarchy. No other module gets a
// specialisation from it - for them the template ends in dynamic_cast anyway,
// and in DEBUG that header itself is `#define smart_cast dynamic_cast`. So
// say it directly and keep the game header out of the lower layers.
//
// Inside xrGame (XRGAME_EXPORTS) this header is a no-op: the game includes
// its own smart_cast.h and must not see the macro.
#ifndef XRGAME_EXPORTS
#   ifndef smart_cast
#       define smart_cast dynamic_cast
#   endif
#endif
