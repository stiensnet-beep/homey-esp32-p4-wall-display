# Herkomst

Overgenomen op 11 dec 2026 uit https://github.com/sullb/esphome-p4-csi-camera
(commit 461aa9b, MIT-licentie, zie LICENSE). Experimenteel, getest door de maker
op de Guition JC8012P4A1C_I_W_Y met OV02C10-camera.

Eigen wijziging: esp_video, esp_cam_sensor en esp_ipa vastgezet op
esp-video-components commit 76da506 (11 dec 2026) in plaats van "master". De versie
van juli (67bdb9b) werkt niet met ESP-IDF 5.5.6 op chiprev v3: "failed to configure
format conversion" in de CSI-brug (in master opgelost voor IDF >= 5.5.6).

Eigen wijziging 2: in p4_csi_camera.cpp een verwijzing naar ov02c10_detect,
zodat de linker de OV02C10-driver meeneemt. Zonder die verwijzing ontbrak de
driver in de firmware en bleef /dev/video0 weg ("VIDIOC_G_FMT failed").

Eigen wijziging 3 (11 dec 2026, belichting): de driver had geen werkende
belichtingsregeling (de code schreef OV5647-registers). Toegevoegd in
ov02c10_sensor.c: belichting in lijnen (0x3501/02), versterking analoog 1-15,5x
en digitaal tot 62x (0x3508..0x350c) als tabel, lijntijd en standaardwaarden in
isp_info, en een verlengd beeld (VTS x4, ongeveer 7,7 beelden/s) voor weinig licht.
De OV5647-registers (0x3a0f e.d.) worden niet meer geschreven.

Eigen wijziging 4: map ov02c10_ipa/ = klein IDF-onderdeel met de afstelling
van de beeldregeling esp_ipa voor deze sensor (ov02c10_default.json: automatische
belichting, witbalans, zwartniveau, gamma, kleurmatrix, ruisfilter). De waarden
zijn overgenomen van de SC2336 en ruim gezet; niet gekalibreerd voor de OV02C10.
De software-witbalans in p4_csi_camera.cpp is weggehaald.

Eigen wijziging 5 (11 dec 2026, camera naast het scherm): optie i2c_id. Daarmee
gebruikt esp_video de I2C-bus van ESPHome (gedeeld met de touch op GPIO7/8) in
plaats van zelf een bus te openen. Staat esp_ldo: in de YAML, dan vraagt esp_video
de voeding van de MIPI-PHY niet zelf aan (dont_init_ldo). Is mipi_dsi geladen, dan
wordt CONFIG_CAM_CTLR_MIPI_CSI_ISR_CACHE_SAFE gezet. Voorbeeld: camera-scherm.yaml.

Eigen wijziging 6: een losse foto-aanvraag wordt direct bediend (tempo van
max_framerate) in plaats van op idle_framerate te wachten.

Eigen wijziging 7 (11 dec 2026, live beeld op het scherm):
- De beeldstroom staat alleen aan zolang iemand beelden wil (live beeld, foto of
  stroom via de API) en gaat 5 s daarna uit (VIDIOC_STREAMOFF). Opnieuw starten:
  alle buffers weer aanbieden (QBUF) en VIDIOC_STREAMON. idle_framerate doet niets meer.
- VIDIOC_DQBUF wacht niet meer (VIDIOC_S_DQBUF_TIMEOUT op 0). Per ronde worden alle
  klaarstaande beelden opgehaald en alleen het nieuwste gebruikt.
- set_preview(true/false) en set_preview_callback(): het nieuwste beeld (ruwe RGB565)
  wordt vastgehouden en gemeld, zodat LVGL het zonder kopie kan tekenen. De callback
  met nullptr betekent dat het beeld niet meer geldig is. Gebruik: muur.yaml en muur.h.
- Een foto wacht na het starten 0,8 s, zodat de belichting is ingeregeld.

Let op in de YAML: CONFIG_LOG_DYNAMIC_LEVEL_CONTROL aanzetten (zie camera.yaml).
Zonder dat filter schrijft esp_ipa bij elk beeld debugregels en herstart het bord.
