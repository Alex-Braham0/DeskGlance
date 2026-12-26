#pragma once
// The one design that is built in, chosen in platformio.ini. The id is for files and lists, the name is for people.
// DESIGN_PAGE is its look for the web pages. One without its own can use NEUTRAL_PAGE, from neutral_page.h
#if defined(DESIGN_glass)
#include "glass.h"
#include "glass_page.h"
using Design = ms::glass::Glass;
#define DESIGN_ID "liquid-glass"
#define DESIGN_NAME "Liquid Glass"
#define DESIGN_PAGE GLASS_PAGE
#elif defined(DESIGN_desktop)
#include "desktop.h"
#include "desktop_page.h"
using Design = ms::desktop::Desktop;
#define DESIGN_ID "y2k-desktop"
#define DESIGN_NAME "Y2K Desktop"
#define DESIGN_PAGE DESKTOP_PAGE
#else
#error "Unknown design"
#endif
