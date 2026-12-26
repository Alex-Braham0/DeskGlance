#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <nvs_flash.h>
#include "installer.h"

static int64_t started = 0;  // the chip's own count may carry on through a restart
ms::Millis now() { return (esp_timer_get_time() - started) / 1000; }

#ifdef REHEARSAL
static bool home = false;
#endif

static void show() {
  using change::Phase;
  const std::string open = "On a phone or computer,\nopen\n" + wifi::address();
  switch (change::phase()) {
    case Phase::Receiving: return screen::show("Receiving", "Keep it plugged in", change::percent());
    case Phase::Checking: return screen::show("Checking the file", "Keep it plugged in", 100);
    case Phase::Ready: return screen::show("Ready to install", "Confirm it on the page\n" + wifi::address());
#ifdef REHEARSAL
    case Phase::Changing: return screen::show("Rehearsal done", "Storage not changed.\nGoing back to the\nfactory program");
#else
    case Phase::Changing: return screen::show("Installing", "DON'T UNPLUG IT");
#endif
    case Phase::Leaving: return screen::show("Going back", "to the earlier program");
    case Phase::Idle: break;
  }
  if (wifi::trying()) return screen::show("Joining Wi-Fi", "This takes a few seconds");
  if (!wifi::online() && wifi::setupOpen())
    return screen::show(*wifi::problem() ? wifi::problem() : "Wi-Fi setup", "On your phone, join\n" + wifi::setupName() + "\nthen open\n" + wifi::address());
  if (!wifi::online()) return screen::show("Joining Wi-Fi", "Using the network this\nscreen already knows");
  if (change::layout() == change::Layout::Other) return screen::show("Can't install", "This screen is different\ninside. It wasn't changed.\nOpen\n" + wifi::address());
#ifdef REHEARSAL
  if (!home) return screen::show("No way back", "Don't unplug it.\nOpen\n" + wifi::address());
  screen::show("Rehearsal", open);
#else
  screen::show("DeskGlance", open);
#endif
}

extern "C" void app_main() {
  started = esp_timer_get_time();
#ifdef REHEARSAL
  home = change::homeFirst();
#endif
  nvs_flash_init();  // shared with the factory program. If it is damaged or full, leave it so: we can do without
  esp_task_wdt_add(nullptr);  // from here on, getting stuck counts as a crash
  change::begin();
  panel::begin();
  wifi::begin();
  web::begin();
  for (;;) {
    esp_task_wdt_reset();
    wifi::loop();
    show();
    change::loop();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}
