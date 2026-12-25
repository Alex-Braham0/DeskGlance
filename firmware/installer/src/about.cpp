#include "about.h"

// The mark every DeskGlance file has, so that our normal firmware takes the installer too. It must come straight after Espressif's record
extern const ms::About ABOUT __attribute__((section(".rodata_custom_desc"), used)) =
    {"DESKGLANCE-APP", 1, "SDC2", "installer", "Installer", "", ""};
