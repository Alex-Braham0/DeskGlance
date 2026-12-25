#pragma once
// The one look that is built in, chosen in platformio.ini. The id is for files and lists, the name is for people.
#if defined(DESIGN_glass)
#include "glass.h"
using Design = ms::glass::Glass;
#define DESIGN_ID "liquid-glass"
#define DESIGN_NAME "Liquid Glass"
#elif defined(DESIGN_desktop)
#include "desktop.h"
using Design = ms::desktop::Desktop;
#define DESIGN_ID "y2k-desktop"
#define DESIGN_NAME "Y2K Desktop"
#else
#error "Unknown design"
#endif
