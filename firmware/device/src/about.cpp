#include "about.h"
#include "design.h"

// The chip's start-up code expects this section straight after Espressif's record, which puts it at ms::ABOUT_AT
extern const ms::About ABOUT __attribute__((section(".rodata_custom_desc"), used)) =
    {"DESKGLANCE-APP", 1, "SDC2", "claude", "Claude", DESIGN_ID, DESIGN_NAME};
