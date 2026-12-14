// Schermafdruk via de webserver, om de indeling zonder ogen te kunnen controleren.
//
//   1. maak()            in de hoofdlus (bijvoorbeeld via een knop)
//   2. GET /schermafdruk levert de ruwe RGB565-pixels; de afmetingen staan in
//                        de kopregels X-Breedte, X-Hoogte en X-Regel (bytes per regel)
//
// Vereist de bouwvlag -DLV_USE_SNAPSHOT=1.
#pragma once

#include <lvgl.h>
#include <cstdio>
#include <cstring>
#include "esphome/components/web_server_base/web_server_base.h"

namespace schermafdruk {

inline lv_draw_buf_t *buffer = nullptr;

inline bool maak() {
  if (buffer != nullptr) {
    lv_draw_buf_destroy(buffer);
    buffer = nullptr;
  }
  buffer = lv_snapshot_take(lv_screen_active(), LV_COLOR_FORMAT_RGB565);
  return buffer != nullptr;
}

class Afhandeling : public AsyncWebHandler {
 public:
  bool canHandle(AsyncWebServerRequest *request) const override {
    char url[AsyncWebServerRequest::URL_BUF_SIZE];
    return request->url_to(url) == std::string("/schermafdruk");
  }
  void handleRequest(AsyncWebServerRequest *request) override {
    lv_draw_buf_t *b = buffer;
    if (b == nullptr) {
      request->send(404, "text/plain", "Nog geen schermafdruk gemaakt");
      return;
    }
    auto *antwoord = request->beginResponse(200, "application/octet-stream", b->data, b->data_size);
    char getal[3][12];
    snprintf(getal[0], sizeof(getal[0]), "%u", (unsigned) b->header.w);
    snprintf(getal[1], sizeof(getal[1]), "%u", (unsigned) b->header.h);
    snprintf(getal[2], sizeof(getal[2]), "%u", (unsigned) b->header.stride);
    antwoord->addHeader("X-Breedte", getal[0]);
    antwoord->addHeader("X-Hoogte", getal[1]);
    antwoord->addHeader("X-Regel", getal[2]);
    request->send(antwoord);
  }
};

inline void registreer() {
  esphome::web_server_base::global_web_server_base->add_handler(new Afhandeling());  // NOLINT
}

}  // namespace schermafdruk
