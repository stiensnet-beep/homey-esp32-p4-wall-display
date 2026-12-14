// Muurdisplay: de schermen (LVGL 9) en het verwerken van muur.json.
//
// De YAML levert de lettertypen, de klok, het ophalen van muur.json en de
// helderheid. Dit bestand bouwt de schermen op en vult ze. Alle teksten komen
// kant-en-klaar uit muur.json (zie server/muur.js).
//
// Indeling: liggend, 1280 x 800.
#pragma once

#include <lvgl.h>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>
#include "esp_heap_caps.h"
#include "esphome/components/json/json_util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace muur {

static const char *const TAG = "muur";

// Kleuren uit de mockup
static const uint32_t C_ZWART = 0x000000, C_TEKST = 0xECE5D5, C_ZACHT = 0xA9B0BD, C_VLAK = 0x0B0F18,
                      C_RAND = 0x2A3242, C_DRUK = 0x1A2130, C_ZON = 0xFFC23D, C_NET_IN = 0xFF9A5C,
                      C_NET_UIT = 0x47D6A3, C_ACCU = 0xBFA5F7, C_HUIS = 0x66B3FF, C_LAAD = 0x3FD6F2,
                      C_BALK = 0x2E3746, C_GEM = 0x66707F, C_UIT_RAND = 0x6E4630, C_NACHT = 0x7A756C;

static const int SCHERM_B = 1280, SCHERM_H = 800;
static const int INHOUD_X = 20, INHOUD_Y = 18, INHOUD_B = 1240, INHOUD_H = 626;
static const uint32_t TERUG_NA_MS = 60000;    // zonder aanraking terug naar de klok
static const uint32_t MELDING_MS = 12000;     // "Alles is uit" verdwijnt vanzelf
static const uint32_t TIK_PAUZE_MS = 400;     // de GSL3680 splitst een tik soms in twee
static const uint32_t DATA_OUD_MS = 180000;   // zo lang geen gegevens: streepjes
static const uint32_t CAMERA_MS = 180000;     // het camerabeeld sluit vanzelf na 3 minuten

// Volgorde bij swipen: Homey | Overzicht | Energie | Weer | (camerabeeld, schermvullend)
enum Paneel { OVERZICHT = 0, ENERGIE = 1, WEER = 2, HOMEY = 3 };
static const int VOLGORDE[4] = {HOMEY, OVERZICHT, ENERGIE, WEER};

struct Lettertypen {
  const lv_font_t *klok, *tijd, *reuze, *w84, *w52, *t42, *t30, *b30, *t25, *icoon;
};

struct Staat {
  Lettertypen f{};
  lv_obj_t *rust{}, *bediening{}, *klaar{};
  lv_obj_t *rustKlok{}, *rustW[3]{}, *rustC[3]{};
  lv_obj_t *paneel[4]{};
  lv_obj_t *kopTijd{}, *kopDatum{}, *kopW[3]{};
  lv_obj_t *infoGroot[6]{}, *infoKlein[6]{};
  lv_obj_t *eTegel[6]{}, *eTitel[6]{}, *eW[6]{}, *eS[6]{}, *eBaan[6]{}, *eVul[6]{};
  lv_obj_t *prijsRegel{}, *balken{}, *tijdas{};
  lv_obj_t *weerTitel{}, *weerRegen{}, *weerTekst{}, *dagVak{}, *dag[5][4]{};
  lv_obj_t *radarVak{}, *radar{};
  lv_obj_t *kLicht{}, *kLichtIcoon{}, *kLichtTekst{}, *kEnergie{}, *kWeer{};
  lv_obj_t *klaarTitel{}, *klaarLijst{}, *klaarKnop{};
  std::string balkenSleutel, allesUit;
  int actief{OVERZICHT};
  bool nacht{false}, lichtAan{false}, klaarZichtbaar{false};
  int minuut{-1};
  uint32_t laatsteTik{0}, laatsteData{0}, klaarSinds{0};
  bool ooitData{false};
  // instellingen (naar beneden swipen)
  lv_obj_t *inst{}, *slider[3]{}, *sliderW[3]{}, *infoW[13]{};
  bool instOpen{false}, instVanKlok{false};
  // Homey-pagina
  lv_obj_t *homeyLijst{}, *homeyMelding{};
  std::string homeySleutel;
  std::vector<std::string> homeyId;
  std::vector<lv_obj_t *> hTegel, hIcoon, hNaam, hWaarde;
  std::vector<bool> hAan, hSchakel;
  uint32_t homeyTijd{0};
  // camerabeeld (verder vegen dan Weer)
  lv_obj_t *cam{}, *camBeeld{}, *camTekst{};
  lv_image_dsc_t camDsc{};
  bool camOpen{false};
};
inline Staat s;

// Koppelingen naar de YAML
inline std::function<void(const char *)> bij_actie;   // "licht_aan", "licht_uit", "alles_uit", "ongedaan"
inline std::function<void()> bij_weer_open;           // radar verversen
inline std::function<void()> bij_homey_open;          // apparatenlijst ophalen
inline std::function<void(const char *)> bij_schakel; // Homey-apparaat aan/uit (id)
inline std::function<float(int)> lees_helderheid;     // 0 dag, 1 avond, 2 nacht: procent
inline std::function<void(int, float)> bij_helderheid; // opslaan na loslaten
inline std::function<void(float)> bij_voorbeeld;      // tijdens schuiven: meteen zo fel
inline std::function<bool(bool)> bij_camera;          // camera aan of uit; false = er is geen camera

/* ---------- bouwstenen ---------- */
inline lv_obj_t *vlak(lv_obj_t *ouder, int x, int y, int b, int h) {
  lv_obj_t *o = lv_obj_create(ouder);
  lv_obj_remove_style_all(o);
  lv_obj_set_pos(o, x, y);
  lv_obj_set_size(o, b, h);
  lv_obj_set_scrollable(o, false);
  lv_obj_set_clickable(o, false);
  lv_obj_add_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
  return o;
}
inline void vul(lv_obj_t *o, uint32_t kleur) {
  lv_obj_set_style_bg_color(o, lv_color_hex(kleur), 0);
  lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
}
inline void rand(lv_obj_t *o, uint32_t kleur, int dikte) {
  lv_obj_set_style_border_color(o, lv_color_hex(kleur), 0);
  lv_obj_set_style_border_width(o, dikte, 0);
  lv_obj_set_style_border_opa(o, LV_OPA_COVER, 0);
}
inline lv_obj_t *tegel(lv_obj_t *ouder, int x, int y, int b, int h, uint32_t randkleur = C_RAND, int dikte = 2) {
  lv_obj_t *o = vlak(ouder, x, y, b, h);
  vul(o, C_VLAK);
  rand(o, randkleur, dikte);
  lv_obj_set_style_radius(o, 18, 0);
  return o;
}
inline lv_obj_t *knop(lv_obj_t *ouder, int x, int y, int b, int h, lv_event_cb_t cb, void *gegevens = nullptr) {
  lv_obj_t *o = tegel(ouder, x, y, b, h);
  lv_obj_set_clickable(o, true);
  lv_obj_add_flag(o, LV_OBJ_FLAG_GESTURE_BUBBLE);
  lv_obj_set_style_bg_color(o, lv_color_hex(C_DRUK), LV_STATE_PRESSED);
  lv_obj_add_event_cb(o, cb, LV_EVENT_CLICKED, gegevens);
  return o;
}
inline lv_obj_t *tekst(lv_obj_t *ouder, const lv_font_t *font, uint32_t kleur, const char *inhoud = "") {
  lv_obj_t *l = lv_label_create(ouder);
  lv_obj_remove_style_all(l);
  lv_obj_set_style_text_font(l, font, 0);
  lv_obj_set_style_text_color(l, lv_color_hex(kleur), 0);
  lv_label_set_text(l, inhoud);
  return l;
}
// Tekst met een vaste breedte: één regel, uitgelijnd, te lange tekst krijgt puntjes.
inline lv_obj_t *regel(lv_obj_t *ouder, const lv_font_t *font, uint32_t kleur, int x, int y, int b,
                       lv_text_align_t lijn = LV_TEXT_ALIGN_LEFT, const char *inhoud = "") {
  lv_obj_t *l = tekst(ouder, font, kleur, inhoud);
  lv_obj_set_pos(l, x, y);
  lv_obj_set_width(l, b);
  lv_obj_set_height(l, lv_font_get_line_height(font));
  lv_label_set_long_mode(l, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(l, lijn, 0);
  return l;
}
inline void zet(lv_obj_t *l, const char *t) {
  if (l == nullptr) return;
  if (t == nullptr) t = "";
  if (strcmp(lv_label_get_text(l), t) != 0) lv_label_set_text(l, t);
}
inline void toon(lv_obj_t *o, bool zichtbaar) {
  lv_obj_set_hidden(o, !zichtbaar);
}
inline bool tik_mag() {
  uint32_t nu = esphome::millis();
  if (nu - s.laatsteTik < TIK_PAUZE_MS) return false;
  s.laatsteTik = nu;
  return true;
}
inline uint32_t kleur_van(const char *sleutel) {
  if (sleutel == nullptr) return C_RAND;
  if (!strcmp(sleutel, "zon")) return C_ZON;
  if (!strcmp(sleutel, "net-in")) return C_NET_IN;
  if (!strcmp(sleutel, "net-uit")) return C_NET_UIT;
  if (!strcmp(sleutel, "accu")) return C_ACCU;
  if (!strcmp(sleutel, "huis")) return C_HUIS;
  if (!strcmp(sleutel, "laad")) return C_LAAD;
  return C_RAND;
}

/* ---------- schermen wisselen ---------- */
inline void kies_paneel(int nr) {
  s.actief = nr;
  for (int i = 0; i < 4; i++) toon(s.paneel[i], i == nr);
  rand(s.kEnergie, nr == ENERGIE ? C_TEKST : C_RAND, 2);
  rand(s.kWeer, nr == WEER ? C_TEKST : C_RAND, 2);
  if (nr == WEER && bij_weer_open) bij_weer_open();
  if (nr == HOMEY && bij_homey_open) bij_homey_open();
}
inline void instellingen_dicht(bool meteen = false);
inline void bouw_homey(lv_obj_t *p);

/* ---------- camerabeeld ---------- */
inline void camera_dicht() {
  if (!s.camOpen) return;
  s.camOpen = false;
  // Eerst het beeld weg, dan pas de camera uit: het beeld wijst naar geheugen van de camera.
  toon(s.camBeeld, false);
  toon(s.cam, false);
  if (bij_camera) bij_camera(false);
  ESP_LOGI(TAG, "camerabeeld dicht");
}
inline void open_camera() {
  if (s.cam == nullptr || s.camOpen) return;
  s.camOpen = true;
  toon(s.camBeeld, false);
  zet(s.camTekst, "Camera start");
  toon(s.camTekst, true);
  toon(s.cam, true);
  lv_obj_move_foreground(s.cam);
  if (!bij_camera || !bij_camera(true)) zet(s.camTekst, "Geen camera gevonden");
  ESP_LOGI(TAG, "camerabeeld open");
}
// Nieuw beeld van de camera: ruwe RGB565, b x h. nullptr = het beeld is niet meer geldig.
inline void camera_beeld(const uint8_t *d, int b, int h) {
  if (s.camBeeld == nullptr) return;
  if (d == nullptr || !s.camOpen) {
    toon(s.camBeeld, false);
    return;
  }
  s.camDsc.header.magic = LV_IMAGE_HEADER_MAGIC;
  s.camDsc.header.cf = LV_COLOR_FORMAT_RGB565;
  s.camDsc.header.w = b;
  s.camDsc.header.h = h;
  s.camDsc.header.stride = b * 2;
  s.camDsc.data_size = (uint32_t) b * h * 2;
  s.camDsc.data = d;
  lv_image_set_src(s.camBeeld, &s.camDsc);
  lv_obj_center(s.camBeeld);
  lv_obj_invalidate(s.camBeeld);
  toon(s.camTekst, false);
  toon(s.camBeeld, true);
}
inline void bouw_camera(lv_obj_t *scherm) {
  s.cam = vlak(scherm, 0, 0, SCHERM_B, SCHERM_H);
  vul(s.cam, C_ZWART);
  // Aanraakbaar, zodat een tik niet op de knoppen eronder terechtkomt.
  lv_obj_set_clickable(s.cam, true);
  s.camBeeld = lv_image_create(s.cam);
  toon(s.camBeeld, false);
  s.camTekst = tekst(s.cam, s.f.t42, C_ZACHT, "Camera start");
  lv_obj_center(s.camTekst);
  toon(s.cam, false);
}

inline void naar_klok() {
  camera_dicht();
  if (s.instOpen) instellingen_dicht(true);
  s.klaarZichtbaar = false;
  toon(s.klaar, false);
  toon(s.bediening, false);
  toon(s.rust, true);
}
inline void naar_bediening(int nr) {
  camera_dicht();
  s.klaarZichtbaar = false;
  toon(s.klaar, false);
  toon(s.rust, false);
  toon(s.bediening, true);
  kies_paneel(nr);
}
inline bool gebouwd() { return s.klaar != nullptr; }
inline bool in_rust() { return s.rust == nullptr || !lv_obj_is_hidden(s.rust); }
inline bool homey_open() { return gebouwd() && !in_rust() && s.actief == HOMEY && !s.instOpen; }
inline bool instellingen_open() { return s.instOpen; }

inline void melding(const char *titel, uint32_t kleur, const char *uitleg, bool metKnop) {
  zet(s.klaarTitel, titel);
  lv_obj_set_style_text_color(s.klaarTitel, lv_color_hex(kleur), 0);
  zet(s.klaarLijst, uitleg);
  toon(s.klaarKnop, metKnop);
  toon(s.klaar, true);
  lv_obj_move_foreground(s.klaar);
  s.klaarZichtbaar = true;
  s.klaarSinds = esphome::millis();
}

inline void zet_licht(bool aan) {
  s.lichtAan = aan;
  uint32_t k = aan ? C_ZON : C_TEKST;
  rand(s.kLicht, aan ? C_ZON : C_RAND, 2);
  lv_obj_set_style_text_color(s.kLichtIcoon, lv_color_hex(k), 0);
  lv_obj_set_style_text_color(s.kLichtTekst, lv_color_hex(k), 0);
  zet(s.kLichtIcoon, aan ? "\U000F06E9" : "\U000F0336");
}

/* ---------- aanrakingen ---------- */
inline void cb_rust(lv_event_t *) {
  ESP_LOGI(TAG, "tik op de klok (inst %d)", (int) s.instOpen);
  if (s.instOpen) return;
  if (tik_mag()) naar_bediening(OVERZICHT);
}
inline void cb_klok(lv_event_t *) { if (tik_mag()) naar_klok(); }
inline void cb_energie(lv_event_t *) { if (tik_mag()) kies_paneel(s.actief == ENERGIE ? OVERZICHT : ENERGIE); }
inline void cb_weer(lv_event_t *) { if (tik_mag()) kies_paneel(s.actief == WEER ? OVERZICHT : WEER); }
inline void cb_licht(lv_event_t *) {
  if (!tik_mag()) return;
  if (bij_actie) bij_actie(s.lichtAan ? "licht_uit" : "licht_aan");
}
inline void cb_uit(lv_event_t *) {
  if (!tik_mag()) return;
  if (bij_actie) bij_actie("alles_uit");
}
inline void cb_ongedaan(lv_event_t *) {
  if (!tik_mag()) return;
  if (bij_actie) bij_actie("ongedaan");
}
inline void cb_klaar(lv_event_t *) { if (tik_mag()) naar_klok(); }

/* ---------- opbouwen ---------- */
inline lv_obj_t *navknop(lv_obj_t *ouder, int nr, const char *icoon, const char *naam, lv_event_cb_t cb,
                         uint32_t kleur, lv_obj_t **icoonUit = nullptr, lv_obj_t **tekstUit = nullptr) {
  const int b = 238, tussen = (INHOUD_B - 5 * b) / 4;
  lv_obj_t *k = knop(ouder, INHOUD_X + nr * (b + tussen), 660, b, 120, cb);
  lv_obj_t *i = tekst(k, s.f.icoon, kleur, icoon);
  lv_obj_align(i, LV_ALIGN_LEFT_MID, 22, 0);
  lv_obj_t *t = tekst(k, s.f.b30, kleur, naam);
  lv_obj_set_style_text_line_space(t, -4, 0);
  lv_obj_align(t, LV_ALIGN_LEFT_MID, 88, 0);
  if (icoonUit) *icoonUit = i;
  if (tekstUit) *tekstUit = t;
  return k;
}

inline void bouw_rust(lv_obj_t *scherm) {
  s.rust = vlak(scherm, 0, 0, SCHERM_B, SCHERM_H);
  vul(s.rust, C_ZWART);
  lv_obj_set_clickable(s.rust, true);
  lv_obj_add_event_cb(s.rust, cb_rust, LV_EVENT_CLICKED, nullptr);

  s.rustKlok = tekst(s.rust, s.f.klok, C_TEKST, "--:--");
  lv_obj_align(s.rustKlok, LV_ALIGN_TOP_MID, 0, 10);

  static const char *const naam[3] = {"binnen", "buiten", "verbruik"};
  for (int i = 0; i < 3; i++) {
    int x = 50 + i * 393;
    s.rustW[i] = regel(s.rust, s.f.w84, C_TEKST, x, 548, 393, LV_TEXT_ALIGN_CENTER, "-");
    s.rustC[i] = regel(s.rust, s.f.t30, C_ZACHT, x, 652, 393, LV_TEXT_ALIGN_CENTER, naam[i]);
  }
}

inline void bouw_overzicht(lv_obj_t *p) {
  s.kopTijd = tekst(p, s.f.tijd, C_TEKST, "--:--");
  lv_obj_set_pos(s.kopTijd, 0, -34);
  s.kopDatum = regel(p, s.f.t30, C_ZACHT, 4, 122, 560, LV_TEXT_ALIGN_LEFT, "");

  static const char *const naam[3] = {"binnen", "buiten", "verbruik"};
  for (int i = 0; i < 3; i++) {
    // Rechts uitgelijnde kolommen; de laatste is breder voor "12,34 kW"
    static const int rechts[3] = {INHOUD_B - 500, INHOUD_B - 290, INHOUD_B};
    static const int breed[3] = {190, 190, 270};
    int x = rechts[i] - breed[i];
    s.kopW[i] = regel(p, s.f.w52, C_TEKST, x, 28, breed[i], LV_TEXT_ALIGN_RIGHT, "-");
    regel(p, s.f.t25, C_ZACHT, x, 96, breed[i], LV_TEXT_ALIGN_RIGHT, naam[i]);
  }

  static const char *const titel[6] = {"Stroomprijs", "Zon", "Accu's", "Auto", "Regen", "Gas"};
  const int b = 405, h = 217, boven = 180;
  for (int i = 0; i < 6; i++) {
    lv_obj_t *t = tegel(p, (i % 3) * (b + 12) + (i % 3 == 2 ? 1 : 0), boven + (i / 3) * (h + 12), b, h);
    regel(t, s.f.t25, C_ZACHT, 22, 36, b - 44, LV_TEXT_ALIGN_LEFT, titel[i]);
    s.infoGroot[i] = regel(t, s.f.w52, C_TEKST, 22, 70, b - 44, LV_TEXT_ALIGN_LEFT, "-");
    s.infoKlein[i] = regel(t, s.f.t25, C_ZACHT, 22, 142, b - 44, LV_TEXT_ALIGN_LEFT, "");
  }
}

inline void bouw_energie(lv_obj_t *p) {
  const int b = 405, h = 158;
  for (int i = 0; i < 6; i++) {
    lv_obj_t *t = tegel(p, (i % 3) * (b + 12) + (i % 3 == 2 ? 1 : 0), (i / 3) * (h + 12), b, h, C_RAND, 3);
    s.eTegel[i] = t;
    s.eTitel[i] = regel(t, s.f.t25, C_ZACHT, 10, 8, b - 26, LV_TEXT_ALIGN_CENTER, "");
    lv_obj_set_style_text_letter_space(s.eTitel[i], 2, 0);
    s.eW[i] = regel(t, s.f.w52, C_TEKST, 10, 34, b - 26, LV_TEXT_ALIGN_CENTER, "-");
    s.eS[i] = regel(t, s.f.t25, C_ZACHT, 10, 98, b - 26, LV_TEXT_ALIGN_CENTER, "");
    const int baanB = 290;
    s.eBaan[i] = vlak(t, (b - 6 - baanB) / 2, 134, baanB, 10);
    vul(s.eBaan[i], C_DRUK);
    lv_obj_set_style_radius(s.eBaan[i], 5, 0);
    s.eVul[i] = vlak(s.eBaan[i], 0, 0, 0, 10);
    vul(s.eVul[i], C_ACCU);
    lv_obj_set_style_radius(s.eVul[i], 5, 0);
    toon(s.eBaan[i], false);
  }
  const int py = 2 * h + 24, ph = INHOUD_H - py;
  lv_obj_t *prijs = tegel(p, 0, py, INHOUD_B, ph);
  regel(prijs, s.f.t25, C_ZACHT, 20, 10, 200, LV_TEXT_ALIGN_LEFT, "Stroomprijs");
  s.prijsRegel = regel(prijs, s.f.t25, C_TEKST, 230, 10, INHOUD_B - 254, LV_TEXT_ALIGN_RIGHT, "");
  s.balken = vlak(prijs, 20, 52, INHOUD_B - 44, ph - 52 - 44);
  s.tijdas = vlak(prijs, 20, ph - 42, INHOUD_B - 44, 34);
}

inline void bouw_weer(lv_obj_t *p) {
  const int links = 664;
  s.weerTitel = tekst(p, s.f.t42, C_TEKST, "Weerbericht laden...");
  lv_obj_set_pos(s.weerTitel, 0, 0);
  lv_obj_set_width(s.weerTitel, links);
  lv_label_set_long_mode(s.weerTitel, LV_LABEL_LONG_MODE_WRAP);
  lv_obj_set_style_text_line_space(s.weerTitel, -4, 0);
  s.weerRegen = regel(p, s.f.b30, C_HUIS, 0, 60, links, LV_TEXT_ALIGN_LEFT, "");
  s.weerTekst = tekst(p, s.f.t30, C_TEKST, "");
  lv_obj_set_pos(s.weerTekst, 0, 110);
  lv_obj_set_size(s.weerTekst, links, 300);
  lv_label_set_long_mode(s.weerTekst, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_line_space(s.weerTekst, 4, 0);

  const int dh = 172, db = (links - 4 * 8) / 5;
  s.dagVak = vlak(p, 0, INHOUD_H - dh, links, dh);
  for (int i = 0; i < 5; i++) {
    lv_obj_t *t = tegel(s.dagVak, i * (db + 8), 0, db, dh);
    lv_obj_set_style_radius(t, 14, 0);
    s.dag[i][0] = regel(t, s.f.t25, C_TEKST, 0, 6, db - 4, LV_TEXT_ALIGN_CENTER, "");
    s.dag[i][1] = regel(t, s.f.icoon, C_TEKST, 0, 36, db - 4, LV_TEXT_ALIGN_CENTER, "");
    s.dag[i][2] = regel(t, s.f.b30, C_TEKST, 0, 94, db - 4, LV_TEXT_ALIGN_CENTER, "");
    s.dag[i][3] = regel(t, s.f.t25, C_ZACHT, 0, 132, db - 4, LV_TEXT_ALIGN_CENTER, "");
  }

  s.radarVak = vlak(p, links + 16, 0, INHOUD_B - links - 16, INHOUD_H);
  vul(s.radarVak, C_ZWART);
  lv_obj_set_style_radius(s.radarVak, 14, 0);
  lv_obj_set_style_clip_corner(s.radarVak, true, 0);
  if (s.radar != nullptr) {
    lv_obj_set_parent(s.radar, s.radarVak);
    lv_obj_set_hidden(s.radar, false);
    lv_obj_set_style_image_opa(s.radar, 120, 0);   // minder fel
    lv_obj_center(s.radar);
  }
}

inline void bouw_bediening(lv_obj_t *scherm) {
  s.bediening = vlak(scherm, 0, 0, SCHERM_B, SCHERM_H);
  vul(s.bediening, C_ZWART);
  for (int i = 0; i < 4; i++) s.paneel[i] = vlak(s.bediening, INHOUD_X, INHOUD_Y, INHOUD_B, INHOUD_H);
  bouw_overzicht(s.paneel[OVERZICHT]);
  bouw_energie(s.paneel[ENERGIE]);
  bouw_weer(s.paneel[WEER]);
  bouw_homey(s.paneel[HOMEY]);

  navknop(s.bediening, 0, "\U000F0150", "Klok", cb_klok, C_TEKST);
  s.kLicht = navknop(s.bediening, 1, "\U000F0336", "Licht\nbeneden", cb_licht, C_TEKST, &s.kLichtIcoon, &s.kLichtTekst);
  lv_obj_t *uit = navknop(s.bediening, 2, "\U000F0425", "Alles\nuit", cb_uit, C_NET_IN);
  rand(uit, C_UIT_RAND, 2);
  s.kEnergie = navknop(s.bediening, 3, "\U000F140C", "Energie", cb_energie, C_TEKST);
  s.kWeer = navknop(s.bediening, 4, "\U000F0F33", "Weer", cb_weer, C_TEKST);
}

inline void bouw_klaar(lv_obj_t *scherm) {
  s.klaar = vlak(scherm, 0, 0, SCHERM_B, SCHERM_H);
  vul(s.klaar, C_ZWART);
  lv_obj_set_clickable(s.klaar, true);
  lv_obj_add_event_cb(s.klaar, cb_klaar, LV_EVENT_CLICKED, nullptr);
  s.klaarTitel = regel(s.klaar, s.f.reuze, C_NET_UIT, 20, 170, SCHERM_B - 40, LV_TEXT_ALIGN_CENTER, "");
  s.klaarLijst = tekst(s.klaar, s.f.t30, C_TEKST, "");
  lv_obj_set_pos(s.klaarLijst, 90, 340);
  lv_obj_set_size(s.klaarLijst, SCHERM_B - 180, 170);
  lv_label_set_long_mode(s.klaarLijst, LV_LABEL_LONG_MODE_DOTS);
  lv_obj_set_style_text_align(s.klaarLijst, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_line_space(s.klaarLijst, 6, 0);
  s.klaarKnop = knop(s.klaar, (SCHERM_B - 460) / 2, 560, 460, 110, cb_ongedaan);
  lv_obj_t *t = tekst(s.klaarKnop, s.f.b30, C_TEKST, "Ongedaan maken");
  lv_obj_center(t);
}

/* ---------- instellingen (naar beneden swipen) ---------- */
// Schuif 0..1000 <-> helderheid 0,5..100 %, logaritmisch: lage standen zijn zo goed in te stellen.
inline float schuif_naar_pct(int v) {
  float p = 0.5f * powf(200.0f, v / 1000.0f);
  return roundf(p * 2.0f) / 2.0f;
}
inline int pct_naar_schuif(float p) {
  if (!(p > 0.5f)) return 0;
  if (p >= 100.0f) return 1000;
  return (int) (1000.0f * logf(p / 0.5f) / logf(200.0f));
}
inline void pct_tekst(char *b, size_t n, float p) {
  if (p < 10.0f && fmodf(p, 1.0f) != 0.0f) snprintf(b, n, "%.1f%%", p);
  else snprintf(b, n, "%.0f%%", p);
  for (char *c = b; *c; c++) if (*c == '.') *c = ',';
}
inline void cb_schuif(lv_event_t *e) {
  int i = (int) (intptr_t) lv_event_get_user_data(e);
  lv_event_code_t c = lv_event_get_code(e);
  float p = schuif_naar_pct(lv_slider_get_value(s.slider[i]));
  char b[16];
  pct_tekst(b, sizeof(b), p);
  zet(s.sliderW[i], b);
  if (c == LV_EVENT_VALUE_CHANGED && bij_voorbeeld) bij_voorbeeld(p);
  if (c == LV_EVENT_RELEASED && bij_helderheid) bij_helderheid(i, p);
}
inline lv_obj_t *kaart(lv_obj_t *ouder, int x, int y, int b, int h, const char *titel) {
  lv_obj_t *k = tegel(ouder, x, y, b, h);
  regel(k, s.f.b30, C_TEKST, 24, 14, b - 48, LV_TEXT_ALIGN_LEFT, titel);
  return k;
}
// Een regel "naam ......... waarde" in een kaart; geeft het waardelabel terug.
inline lv_obj_t *info_regel(lv_obj_t *k, int y, const char *naam) {
  regel(k, s.f.t25, C_ZACHT, 24, y + 4, 240, LV_TEXT_ALIGN_LEFT, naam);
  return regel(k, s.f.b30, C_TEKST, 260, y, 306, LV_TEXT_ALIGN_RIGHT, "-");
}
inline void cb_inst_dicht(lv_event_t *) { if (tik_mag()) instellingen_dicht(); }

inline void bouw_instellingen(lv_obj_t *scherm) {
  s.inst = vlak(scherm, 0, -SCHERM_H, SCHERM_B, SCHERM_H);
  vul(s.inst, C_ZWART);
  lv_obj_set_clickable(s.inst, true);  // tikken gaan niet door naar het scherm eronder
  toon(s.inst, false);
  regel(s.inst, s.f.t42, C_TEKST, 40, 26, 500, LV_TEXT_ALIGN_LEFT, "Instellingen");
  regel(s.inst, s.f.t25, C_ZACHT, 640, 40, 600, LV_TEXT_ALIGN_RIGHT, "veeg omhoog om te sluiten");

  // Helderheid
  lv_obj_t *a = kaart(s.inst, 40, 100, 590, 330, "Helderheid");
  static const char *const naam[3] = {"Dag", "Avond", "Nacht"};
  for (int i = 0; i < 3; i++) {
    int y = 64 + i * 86;
    regel(a, s.f.t25, C_ZACHT, 24, y + 4, 200, LV_TEXT_ALIGN_LEFT, naam[i]);
    s.sliderW[i] = regel(a, s.f.b30, C_TEKST, 366, y, 200, LV_TEXT_ALIGN_RIGHT, "-");
    lv_obj_t *sl = lv_slider_create(a);
    lv_obj_set_pos(sl, 34, y + 50);
    lv_obj_set_size(sl, 522, 12);
    lv_slider_set_range(sl, 0, 1000);
    lv_obj_set_style_bg_color(sl, lv_color_hex(C_DRUK), LV_PART_MAIN);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_MAIN);
    lv_obj_set_style_radius(sl, 6, LV_PART_MAIN);
    lv_obj_set_style_bg_color(sl, lv_color_hex(C_ZACHT), LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_INDICATOR);
    lv_obj_set_style_radius(sl, 6, LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(sl, lv_color_hex(C_TEKST), LV_PART_KNOB);
    lv_obj_set_style_bg_opa(sl, LV_OPA_COVER, LV_PART_KNOB);
    lv_obj_set_style_pad_all(sl, 12, LV_PART_KNOB);
    lv_obj_set_style_radius(sl, LV_RADIUS_CIRCLE, LV_PART_KNOB);
    lv_obj_set_ext_click_area(sl, 24);
    lv_obj_remove_flag(sl, LV_OBJ_FLAG_GESTURE_BUBBLE);  // schuiven is geen swipe
    lv_obj_add_event_cb(sl, cb_schuif, LV_EVENT_VALUE_CHANGED, (void *) (intptr_t) i);
    lv_obj_add_event_cb(sl, cb_schuif, LV_EVENT_RELEASED, (void *) (intptr_t) i);
    s.slider[i] = sl;
  }

  lv_obj_t *b = kaart(s.inst, 650, 100, 590, 330, "Dit scherm");
  static const char *const scherm_naam[5] = {"Wifi", "IP-adres", "Aan sinds", "Geheugen vrij", "PSRAM vrij"};
  for (int i = 0; i < 5; i++) s.infoW[i] = info_regel(b, 64 + i * 52, scherm_naam[i]);

  lv_obj_t *c = kaart(s.inst, 40, 450, 590, 290, "Thuis nu");
  static const char *const thuis_naam[4] = {"Verbruik huis", "Zon", "Net", "Accu's"};
  for (int i = 0; i < 4; i++) s.infoW[5 + i] = info_regel(c, 64 + i * 52, thuis_naam[i]);

  lv_obj_t *d = kaart(s.inst, 650, 450, 590, 290, "Netwerk");
  static const char *const net_naam[4] = {"Apparaten online", "Internet binnen", "Internet uit", "Homey-apparaten"};
  for (int i = 0; i < 4; i++) s.infoW[9 + i] = info_regel(d, 64 + i * 52, net_naam[i]);

  // greep onderaan: tikken sluit ook
  lv_obj_t *greep = vlak(s.inst, 0, SCHERM_H - 52, SCHERM_B, 52);
  lv_obj_set_clickable(greep, true);
  lv_obj_add_event_cb(greep, cb_inst_dicht, LV_EVENT_CLICKED, nullptr);
  lv_obj_t *pil = vlak(greep, (SCHERM_B - 140) / 2, 22, 140, 8);
  vul(pil, C_RAND);
  lv_obj_set_style_radius(pil, 4, 0);
}

inline void schuif_inst(int van, int naar, bool dicht) {
  lv_anim_t a;
  lv_anim_init(&a);
  lv_anim_set_var(&a, s.inst);
  lv_anim_set_exec_cb(&a, [](void *o, int32_t v) { lv_obj_set_y((lv_obj_t *) o, v); });
  lv_anim_set_values(&a, van, naar);
  lv_anim_set_duration(&a, 280);
  lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
  if (dicht) lv_anim_set_completed_cb(&a, [](lv_anim_t *) {
    toon(s.inst, false);
    if (s.instVanKlok) toon(s.rust, true);
    s.instVanKlok = false;
  });
  lv_anim_start(&a);
}
inline void open_instellingen() {
  ESP_LOGI(TAG, "instellingen openen: begin");
  if (s.instOpen || s.inst == nullptr) return;
  for (int i = 0; i < 3; i++) {
    float p = lees_helderheid ? lees_helderheid(i) : 40.0f;
    lv_slider_set_value(s.slider[i], pct_naar_schuif(p), LV_ANIM_OFF);
    char b[16];
    pct_tekst(b, sizeof(b), p);
    zet(s.sliderW[i], b);
  }
  s.instOpen = true;
  toon(s.inst, true);
  lv_obj_move_foreground(s.inst);
  // De klok eerst verbergen: de schuivende pagina tekenen boven de klok (lettertype van 452 px)
  // liet het scherm vastlopen (30 nov 2026). Bij het sluiten komt de klok terug.
  s.instVanKlok = !lv_obj_is_hidden(s.rust);
  if (s.instVanKlok) toon(s.rust, false);
  ESP_LOGI(TAG, "instellingen openen: animatie start (van klok %d)", (int) s.instVanKlok);
  schuif_inst(-SCHERM_H, 0, false);
  ESP_LOGI(TAG, "instellingen openen: klaar");
}
inline void instellingen_dicht(bool meteen) {
  if (!s.instOpen || s.inst == nullptr) return;
  s.instOpen = false;
  lv_anim_delete(s.inst, nullptr);
  if (meteen) {
    lv_obj_set_y(s.inst, -SCHERM_H);
    toon(s.inst, false);
    if (s.instVanKlok) toon(s.rust, true);
    s.instVanKlok = false;
  } else {
    schuif_inst(lv_obj_get_y(s.inst), -SCHERM_H, true);
  }
}
// Elke paar seconden aanroepen zolang de instellingen open zijn.
inline void instellingen_info(float rssi, const char *ip) {
  if (!s.instOpen) return;
  char b[64];
  if (std::isnan(rssi)) {
    zet(s.infoW[0], "geen verbinding");
  } else {
    const char *oordeel = rssi >= -55 ? "uitstekend" : rssi >= -67 ? "goed" : rssi >= -75 ? "matig" : "zwak";
    snprintf(b, sizeof(b), "%.0f dBm, %s", rssi, oordeel);
    zet(s.infoW[0], b);
  }
  zet(s.infoW[1], ip && *ip ? ip : "-");
  uint32_t sec = esphome::millis() / 1000;
  if (sec < 3600) snprintf(b, sizeof(b), "%u min", (unsigned) (sec / 60));
  else if (sec < 86400) snprintf(b, sizeof(b), "%u u %u min", (unsigned) (sec / 3600), (unsigned) (sec % 3600 / 60));
  else snprintf(b, sizeof(b), "%u d %u u", (unsigned) (sec / 86400), (unsigned) (sec % 86400 / 3600));
  zet(s.infoW[2], b);
  size_t vrij = heap_caps_get_free_size(MALLOC_CAP_INTERNAL), tot = heap_caps_get_total_size(MALLOC_CAP_INTERNAL);
  snprintf(b, sizeof(b), "%u van %u kB", (unsigned) (vrij / 1024), (unsigned) (tot / 1024));
  zet(s.infoW[3], b);
  vrij = heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
  tot = heap_caps_get_total_size(MALLOC_CAP_SPIRAM);
  snprintf(b, sizeof(b), "%.1f van %.1f MB", vrij / 1048576.0f, tot / 1048576.0f);
  for (char *c = b; *c; c++) if (*c == '.') *c = ',';
  zet(s.infoW[4], b);
}
// Uit muur.json: {"thuis": {"huis","zon","net","accu"}, "netwerk": {"apparaten","binnen","uit"}, "homey": n}
inline void vul_thuis(JsonObject r) {
  JsonObject t = r["thuis"];
  zet(s.infoW[5], t["huis"] | "-");
  zet(s.infoW[6], t["zon"] | "-");
  zet(s.infoW[7], t["net"] | "-");
  zet(s.infoW[8], t["accu"] | "-");
  JsonObject n = r["netwerk"];
  zet(s.infoW[9], n["apparaten"] | "-");
  zet(s.infoW[10], n["binnen"] | "-");
  zet(s.infoW[11], n["uit"] | "-");
  char b[16];
  int h = r["homey"] | -1;
  if (h >= 0) snprintf(b, sizeof(b), "%d", h);
  else snprintf(b, sizeof(b), "-");
  zet(s.infoW[12], b);
}

/* ---------- swipen ---------- */
inline void cb_gebaar(lv_event_t *) {
  lv_indev_t *in = lv_indev_active();
  if (in == nullptr) return;
  lv_dir_t d = lv_indev_get_gesture_dir(in);
  ESP_LOGI(TAG, "veeg %d (rust %d, inst %d, klaar %d)", (int) d, (int) in_rust(), (int) s.instOpen, (int) s.klaarZichtbaar);
  // De rest van deze aanraking negeren tot loslaten. Anders telt het loslaten als tik op het
  // vlak eronder (de klok opent dan de knoppen, midden in het openen van de instellingen).
  lv_indev_wait_release(in);
  if (s.instOpen) {
    if (d == LV_DIR_TOP) lv_async_call([](void *) { instellingen_dicht(); }, nullptr);
    return;
  }
  if (s.klaarZichtbaar) return;
  if (s.camOpen) {
    // Terugvegen sluit het camerabeeld; Weer staat er nog onder.
    if (d == LV_DIR_RIGHT) lv_async_call([](void *) { camera_dicht(); }, nullptr);
    return;
  }
  if (d == LV_DIR_BOTTOM) {
    // Pas openen als de aanraking helemaal verwerkt is
    lv_async_call([](void *) { open_instellingen(); }, nullptr);
    return;
  }
  if (in_rust()) return;
  int i = 0;
  while (i < 4 && VOLGORDE[i] != s.actief) i++;
  if (d == LV_DIR_LEFT && i < 3) kies_paneel(VOLGORDE[i + 1]);
  else if (d == LV_DIR_LEFT && i == 3) lv_async_call([](void *) { open_camera(); }, nullptr);
  if (d == LV_DIR_RIGHT && i > 0) kies_paneel(VOLGORDE[i - 1]);
}

/* ---------- Homey-pagina ---------- */
static const int H_KOLOM = 5, H_B = 236, H_H = 156, H_TUSSEN = 14, H_KOP = 54;

inline const char *homey_icoon(const char *k, bool aan) {
  if (!strcmp(k, "lamp")) return aan ? "\U000F06E9" : "\U000F0336";
  if (!strcmp(k, "stekker")) return "\U000F06A5";
  if (!strcmp(k, "speaker")) return "\U000F04C3";
  if (!strcmp(k, "thermostaat")) return "\U000F0393";
  if (!strcmp(k, "temperatuur")) return "\U000F050F";
  if (!strcmp(k, "rook")) return "\U000F0392";
  if (!strcmp(k, "beweging")) return "\U000F0D91";
  if (!strcmp(k, "auto")) return "\U000F010B";
  if (!strcmp(k, "laadpaal")) return "\U000F05F1";
  if (!strcmp(k, "accu")) return "\U000F0079";
  if (!strcmp(k, "zon")) return "\U000F0A72";
  if (!strcmp(k, "camera")) return "\U000F0100";
  if (!strcmp(k, "meter")) return "\U000F029A";
  return "\U000F07D0";
}
inline void homey_stijl(size_t i, bool aan, bool bereikbaar) {
  lv_obj_t *t = s.hTegel[i];
  vul(t, aan ? C_DRUK : C_VLAK);
  rand(t, aan ? C_ZON : C_RAND, aan ? 3 : 2);
  lv_obj_set_style_text_color(s.hIcoon[i], lv_color_hex(aan ? C_ZON : bereikbaar ? C_TEKST : C_GEM), 0);
  lv_obj_set_style_text_color(s.hNaam[i], lv_color_hex(bereikbaar ? C_TEKST : C_GEM), 0);
  lv_obj_set_style_text_color(s.hWaarde[i], lv_color_hex(aan ? C_ZON : C_ZACHT), 0);
}
inline void cb_homey_tegel(lv_event_t *e) {
  size_t i = (size_t) (intptr_t) lv_event_get_user_data(e);
  if (i >= s.homeyId.size() || !s.hSchakel[i] || !tik_mag()) return;
  bool aan = !s.hAan[i];
  s.hAan[i] = aan;
  homey_stijl(i, aan, true);
  zet(s.hWaarde[i], aan ? "aan..." : "uit...");
  s.homeyTijd = esphome::millis();
  if (bij_schakel) bij_schakel(s.homeyId[i].c_str());
}
inline void bouw_homey(lv_obj_t *p) {
  lv_obj_t *l = lv_obj_create(p);
  lv_obj_remove_style_all(l);
  lv_obj_set_pos(l, 0, 0);
  lv_obj_set_size(l, INHOUD_B, INHOUD_H);
  lv_obj_set_scroll_dir(l, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(l, LV_SCROLLBAR_MODE_ACTIVE);
  lv_obj_set_style_bg_color(l, lv_color_hex(C_RAND), LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(l, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_width(l, 6, LV_PART_SCROLLBAR);
  lv_obj_add_flag(l, LV_OBJ_FLAG_GESTURE_BUBBLE);
  s.homeyLijst = l;
  s.homeyMelding = regel(p, s.f.t30, C_ZACHT, 0, 260, INHOUD_B, LV_TEXT_ALIGN_CENTER, "Apparaten uit Homey laden...");
}
// Antwoord van GET /apparaten: {"groepen":[{"t":"Lampen","a":[{"id","n","i","on","w","s","ok"}]}]}
inline void apparaten(const std::string &body) {
  if (!gebouwd()) return;
  bool ok = esphome::json::parse_json(body, [](JsonObject r) -> bool {
    JsonArray groepen = r["groepen"];
    if (groepen.isNull()) return false;
    std::string sleutel;
    for (JsonObject g : groepen) {
      sleutel += (const char *) (g["t"] | "");
      sleutel += '|';
      for (JsonObject a : g["a"].as<JsonArray>()) {
        sleutel += (const char *) (a["id"] | "");
        sleutel += (const char *) (a["n"] | "");
        sleutel += ',';
      }
    }
    if (sleutel != s.homeySleutel) {
      s.homeySleutel = sleutel;
      lv_obj_clean(s.homeyLijst);
      s.homeyId.clear(); s.hTegel.clear(); s.hIcoon.clear(); s.hNaam.clear(); s.hWaarde.clear();
      s.hAan.clear(); s.hSchakel.clear();
      int y = 0;
      for (JsonObject g : groepen) {
        regel(s.homeyLijst, s.f.b30, C_ZACHT, 4, y + 8, 800, LV_TEXT_ALIGN_LEFT, g["t"] | "");
        y += H_KOP;
        int n = 0;
        for (JsonObject a : g["a"].as<JsonArray>()) {
          int x = (n % H_KOLOM) * (H_B + H_TUSSEN), ty = y + (n / H_KOLOM) * (H_H + H_TUSSEN);
          size_t i = s.homeyId.size();
          lv_obj_t *t = tegel(s.homeyLijst, x, ty, H_B, H_H);
          lv_obj_set_clickable(t, true);
          lv_obj_add_event_cb(t, cb_homey_tegel, LV_EVENT_CLICKED, (void *) (intptr_t) i);
          lv_obj_t *ic = tekst(t, s.f.icoon, C_TEKST, "");
          lv_obj_set_pos(ic, 16, 10);
          lv_obj_t *w = regel(t, s.f.b30, C_ZACHT, 84, 22, H_B - 104, LV_TEXT_ALIGN_RIGHT, "");
          lv_obj_t *nm = tekst(t, s.f.t25, C_TEKST, a["n"] | "");
          lv_obj_set_pos(nm, 16, 80);
          lv_obj_set_size(nm, H_B - 32, 2 * lv_font_get_line_height(s.f.t25));
          lv_label_set_long_mode(nm, LV_LABEL_LONG_MODE_DOTS);
          lv_obj_set_style_text_line_space(nm, -2, 0);
          s.homeyId.push_back((const char *) (a["id"] | ""));
          s.hTegel.push_back(t); s.hIcoon.push_back(ic); s.hNaam.push_back(nm); s.hWaarde.push_back(w);
          s.hAan.push_back(false); s.hSchakel.push_back((a["s"] | 0) != 0);
          n++;
        }
        y += ((n + H_KOLOM - 1) / H_KOLOM) * (H_H + H_TUSSEN) + 6;
      }
      toon(s.homeyMelding, false);
    }
    // Vlak na een tik niet terugzetten: Homey heeft de nieuwe stand dan soms nog niet.
    bool vers_getikt = esphome::millis() - s.homeyTijd < 2500;
    size_t i = 0;
    for (JsonObject g : groepen) {
      for (JsonObject a : g["a"].as<JsonArray>()) {
        if (i >= s.homeyId.size()) break;
        if (!(vers_getikt && s.hSchakel[i])) {
          int on = a["on"] | -1;
          bool aan = on == 1, bereikbaar = (a["ok"] | 1) != 0;
          s.hAan[i] = aan;
          homey_stijl(i, aan, bereikbaar);
          zet(s.hIcoon[i], homey_icoon(a["i"] | "", aan));
          zet(s.hWaarde[i], a["w"] | "");
        }
        i++;
      }
    }
    return true;
  });
  if (!ok) ESP_LOGW(TAG, "apparatenlijst niet te lezen (%u bytes)", (unsigned) body.size());
}
inline void homey_fout() {
  if (s.homeyId.empty()) zet(s.homeyMelding, "Homey-apparaten niet bereikbaar. De dienst op de NAS antwoordt niet.");
}

inline void bouw(const Lettertypen &f, lv_obj_t *radarBeeld) {
  s.f = f;
  s.radar = radarBeeld;
  lv_obj_t *scherm = lv_screen_active();
  lv_obj_set_scrollable(scherm, false);
  lv_obj_set_style_bg_color(scherm, lv_color_hex(C_ZWART), 0);
  lv_obj_set_style_bg_opa(scherm, LV_OPA_COVER, 0);
  bouw_rust(scherm);
  bouw_bediening(scherm);
  bouw_klaar(scherm);
  bouw_instellingen(scherm);
  bouw_camera(scherm);
  lv_obj_add_event_cb(scherm, cb_gebaar, LV_EVENT_GESTURE, nullptr);
  naar_klok();
  ESP_LOGI(TAG, "Schermen opgebouwd");
}

/* ---------- klok en rust ---------- */
inline void zet_nacht(bool nacht) {
  if (!gebouwd() || nacht == s.nacht) return;
  s.nacht = nacht;
  uint32_t k = nacht ? C_NACHT : C_TEKST;
  lv_obj_set_style_text_color(s.rustKlok, lv_color_hex(k), 0);
  for (int i = 0; i < 3; i++) {
    lv_obj_set_style_text_color(s.rustW[i], lv_color_hex(k), 0);
    lv_obj_set_style_text_color(s.rustC[i], lv_color_hex(nacht ? C_NACHT : C_ZACHT), 0);
  }
}

inline void leeg_rust() {
  for (int i = 0; i < 3; i++) {
    zet(s.rustW[i], "-");
    zet(s.kopW[i], "-");
  }
}

// Elke seconde aanroepen.
inline void tik(bool geldig, int uur, int minuut, int weekdag, int dag, int maand) {
  if (!gebouwd()) return;
  if (s.instOpen) ESP_LOGI(TAG, "seconde: instellingen open, y=%d, rust %d", (int) lv_obj_get_y(s.inst), (int) in_rust());
  if (!geldig) {
    zet(s.rustKlok, "--:--");
    zet(s.kopTijd, "--:--");
  } else if (minuut != s.minuut || strcmp(lv_label_get_text(s.rustKlok), "--:--") == 0) {
    static const char *const DAG[7] = {"zondag", "maandag", "dinsdag", "woensdag", "donderdag", "vrijdag", "zaterdag"};
    static const char *const MAAND[12] = {"januari", "februari", "maart", "april", "mei", "juni",
                                          "juli", "augustus", "september", "oktober", "november", "december"};
    char b[48];
    snprintf(b, sizeof(b), "%02d:%02d", uur, minuut);
    zet(s.rustKlok, b);
    zet(s.kopTijd, b);
    snprintf(b, sizeof(b), "%s %d %s", DAG[(weekdag + 6) % 7], dag, MAAND[(maand + 11) % 12]);
    zet(s.kopDatum, b);
    s.minuut = minuut;
  }
  uint32_t nu = esphome::millis();
  if (s.klaarZichtbaar && nu - s.klaarSinds > MELDING_MS) naar_klok();
  if (!in_rust() && lv_display_get_inactive_time(nullptr) > (s.camOpen ? CAMERA_MS : TERUG_NA_MS)) naar_klok();
  if (s.ooitData && nu - s.laatsteData > DATA_OUD_MS) {
    s.ooitData = false;
    leeg_rust();
    ESP_LOGW(TAG, "Al %u s geen gegevens", (unsigned) (DATA_OUD_MS / 1000));
  }
}

/* ---------- gegevens verwerken ---------- */
inline void vul_balken(JsonObject p) {
  JsonArray b = p["balken"];
  int n = b.size();
  if (n < 2) return;
  std::string sleutel;
  sleutel.reserve(n + 16);
  for (JsonVariant v : b) sleutel.push_back((char) (1 + (v.as<int>() & 0x7F)));
  sleutel += (const char *) (p["laagOm"] | "");
  if (sleutel == s.balkenSleutel) return;
  s.balkenSleutel = sleutel;

  lv_obj_clean(s.balken);
  lv_obj_clean(s.tijdas);
  lv_obj_update_layout(s.balken);
  const int B = lv_obj_get_width(s.balken), H = lv_obj_get_height(s.balken);
  int laag = p["laagIndex"] | -1;
  for (int i = 0; i < n; i++) {
    int x0 = (int) ((int64_t) i * B / n), x1 = (int) ((int64_t) (i + 1) * B / n);
    int h = b[i].as<int>() * H / 100;
    if (h < 2) h = 2;
    lv_obj_t *o = vlak(s.balken, x0, H - h, x1 - x0 - 2 > 1 ? x1 - x0 - 2 : 1, h);
    vul(o, i == 0 ? C_TEKST : i == laag ? C_NET_UIT : C_BALK);
  }
  int gem = p["gemPct"] | 0;
  lv_obj_t *lijn = vlak(s.balken, 0, H - gem * H / 100, B, 2);
  vul(lijn, C_GEM);
  for (JsonObject a : p["as"].as<JsonArray>()) {
    int i = a["i"] | 0;
    int midden = (int) ((i + 0.5f) * B / n);
    int x = midden - 50;
    if (x < 0) x = 0;
    if (x > B - 100) x = B - 100;
    regel(s.tijdas, s.f.t25, C_ZACHT, x, 0, 100,
          x == 0 ? LV_TEXT_ALIGN_LEFT : x == B - 100 ? LV_TEXT_ALIGN_RIGHT : LV_TEXT_ALIGN_CENTER, a["t"] | "");
  }
}

inline void plaats_weer() {
  lv_obj_update_layout(s.weerTitel);
  int y = lv_obj_get_height(s.weerTitel) + 8;
  lv_obj_set_y(s.weerRegen, y);
  y += lv_font_get_line_height(s.f.b30) + 10;
  lv_obj_set_y(s.weerTekst, y);
  int h = lv_obj_get_y(s.dagVak) - y - 12;
  int rij = lv_font_get_line_height(s.f.t30) + 4;
  if (h > rij) lv_obj_set_height(s.weerTekst, (h / rij) * rij);
}

inline bool verwerk(const std::string &body, long nu_epoch) {
  if (!gebouwd()) return false;
  bool ok = esphome::json::parse_json(body, [nu_epoch](JsonObject r) -> bool {
    if (r["rust"].isNull()) return false;
    long ts = r["ts"] | 0L;
    bool oud = r["oud"] | false;
    if (nu_epoch > 1700000000L && ts > 0 && nu_epoch - ts > (long) (DATA_OUD_MS / 1000)) oud = true;

    JsonObject rust = r["rust"];
    const char *w[3] = {rust["binnen"] | "-", rust["buiten"] | "-", rust["huis"] | "-"};
    for (int i = 0; i < 3; i++) {
      zet(s.rustW[i], oud ? "-" : w[i]);
      zet(s.kopW[i], oud ? "-" : w[i]);
    }

    JsonObject o = r["overzicht"];
    static const char *const veld[6][2] = {{"prijs", "prijs2"}, {"zon", "zon2"},     {"accu", "accu2"},
                                           {"auto", "auto2"},   {"regen", "regen2"}, {"gas", "gas2"}};
    for (int i = 0; i < 6; i++) {
      zet(s.infoGroot[i], o[veld[i][0]] | "-");
      zet(s.infoKlein[i], o[veld[i][1]] | "");
    }

    int i = 0;
    for (JsonObject t : r["energie"].as<JsonArray>()) {
      if (i >= 6) break;
      zet(s.eTitel[i], t["t"] | "");
      zet(s.eW[i], t["w"] | "-");
      zet(s.eS[i], t["s"] | "");
      rand(s.eTegel[i], kleur_van(t["k"] | ""), 3);
      int n = t["n"] | -1;
      toon(s.eBaan[i], n >= 0);
      if (n >= 0) {
        if (n > 100) n = 100;
        lv_obj_set_width(s.eVul[i], 290 * n / 100);
        vul(s.eVul[i], kleur_van(t["nk"] | "accu"));
      }
      i++;
    }

    JsonObject p = r["prijs"];
    if (!p.isNull()) {
      char b[160];
      snprintf(b, sizeof(b), "nu %s  ·  goedkoopst %s om %s  ·  gem. %s", (const char *) (p["nu"] | "-"),
               (const char *) (p["laag"] | "-"), (const char *) (p["laagOm"] | "-"), (const char *) (p["gem"] | "-"));
      zet(s.prijsRegel, b);
      vul_balken(p);
    }

    JsonObject weer = r["weer"];
    if (!weer.isNull()) {
      const char *titel = weer["titel"] | "";
      if (strcmp(lv_label_get_text(s.weerTitel), titel) != 0) {
        lv_label_set_text(s.weerTitel, titel);
        plaats_weer();
      }
      zet(s.weerRegen, weer["regen"] | "");
      zet(s.weerTekst, weer["tekst"] | "");
      int d = 0;
      for (JsonObject x : weer["dagen"].as<JsonArray>()) {
        if (d >= 5) break;
        zet(s.dag[d][0], x["d"] | "");
        zet(s.dag[d][1], x["i"] | "");
        zet(s.dag[d][2], x["max"] | "");
        zet(s.dag[d][3], x["min"] | "");
        d++;
      }
    }

    vul_thuis(r);
    s.allesUit = (const char *) (r["allesUit"] | "");
    if (!r["licht"].isNull()) zet_licht(r["licht"]["aan"] | false);
    return true;
  });
  if (ok) {
    s.laatsteData = esphome::millis();
    s.ooitData = true;
  } else {
    ESP_LOGW(TAG, "muur.json niet te lezen (%u bytes)", (unsigned) body.size());
  }
  return ok;
}

// Antwoord van de dienst op een knop: {ok, titel, tekst, licht, ongedaan, melding}
inline void antwoord(const std::string &body, int status) {
  bool gelezen = esphome::json::parse_json(body, [](JsonObject r) -> bool {
    if (r["titel"].isNull()) return false;
    bool ok = r["ok"] | false;
    if (!r["licht"].isNull()) zet_licht(r["licht"] | false);
    if (r["melding"] | true) {
      melding(r["titel"] | "", ok ? C_NET_UIT : C_NET_IN, r["tekst"] | "", r["ongedaan"] | false);
    } else if (s.klaarZichtbaar) {
      s.klaarZichtbaar = false;
      toon(s.klaar, false);
    }
    return true;
  });
  if (!gelezen) {
    ESP_LOGW(TAG, "Onleesbaar antwoord van de dienst (HTTP %d)", status);
    melding("Niet gelukt", C_NET_IN, "De dienst gaf een onleesbaar antwoord. Kijk of alles nog aan staat.", false);
  }
}

}  // namespace muur
