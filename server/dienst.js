'use strict';
/**
 * dienst.js — de dienst achter het muurdisplay. Draait continu, bijvoorbeeld
 * in een Docker-container op de NAS.
 *
 * Doet twee dingen:
 *
 *   1. Elke paar seconden muur.json schrijven (zie muur.js): energie, weer en
 *      of het licht beneden aan is.
 *   2. De knoppen van het display uitvoeren via de lokale Web API van Homey:
 *        licht_aan / licht_uit   de lampen van "Licht beneden"
 *        alles_uit               alles uit de lijst uit, thermostaat lager
 *        ongedaan                terug naar de toestand van vóór "alles uit"
 *        schakel (met "id")      één Homey-apparaat aan/uit (Homey-pagina)
 *
 * GET /apparaten (met X-Sleutel) geeft alle Homey-apparaten, gegroepeerd,
 * met een korte stand per apparaat, voor de Homey-pagina van het display.
 * Optioneel leest de dienst de UniFi-router (aantal apparaten, internetverkeer)
 * voor de instellingenpagina; zie "unifi" in dienst.voorbeeld.json.
 *
 * Na "alles uit" en "ongedaan" kan de dienst een zin laten horen op Google-
 * speakers (instelling "spraak"): Homey speelt dan een mp3 af die deze dienst
 * zelf aanbiedt op /geluid/<naam>.mp3. Dat vraagt een Homey-sleutel die ook
 * flows mag gebruiken (homey.flow).
 *
 * Het display stuurt een knop als POST /actie met {"actie": "alles_uit"} en
 * de kopregel X-Sleutel. Het antwoord is de tekst die het display toont.
 *
 * Gebruik:
 *   node dienst.js --config dienst.json            gewoon draaien
 *   node dienst.js --config dienst.json --droog    niets schakelen, alleen loggen
 *
 * Instellingen: zie dienst.voorbeeld.json. Apparaten staan er met hun naam in
 * Homey in; een onbekende naam wordt bij het starten gemeld.
 */
const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');
const { maak } = require('./muur');

const arg = (vlag, anders) => { const i = process.argv.indexOf(vlag); return i === -1 ? anders : process.argv[i + 1]; };
const DROOG = process.argv.includes('--droog');
const log = (m) => console.log(new Date().toISOString() + ' ' + m);
const wacht = (ms) => new Promise((r) => setTimeout(r, ms));

const configPad = path.resolve(arg('--config', 'dienst.json'));
const cfg = JSON.parse(fs.readFileSync(configPad, 'utf8'));
const basis = path.dirname(configPad);
const pad = (p) => (path.isAbsolute(p) ? p : path.join(basis, p));

/* ---------- Homey ---------- */
function token(bestand) {
  const ruw = fs.readFileSync(pad(bestand || cfg.homey.tokenBestand), 'utf8').trim();
  return ruw.charAt(0) === '{' ? String(JSON.parse(ruw).token) : ruw.replace(/^["']|["']$/g, '');
}
function homey(methode, urlPad, inhoud, tokenBestand) {
  return new Promise((resolve, reject) => {
    const body = inhoud === undefined ? null : JSON.stringify(inhoud);
    const headers = { Authorization: 'Bearer ' + token(tokenBestand) };
    if (body) { headers['Content-Type'] = 'application/json'; headers['Content-Length'] = Buffer.byteLength(body); }
    const req = http.request({ host: cfg.homey.ip, port: 80, path: urlPad, method: methode, headers, timeout: 10000 }, (res) => {
      let b = '';
      res.setEncoding('utf8');
      res.on('data', (c) => { b += c; });
      res.on('end', () => {
        if (res.statusCode < 200 || res.statusCode >= 300) { reject(new Error('Homey HTTP ' + res.statusCode + ' op ' + urlPad)); return; }
        try { resolve(b ? JSON.parse(b) : null); } catch (e) { resolve(null); }
      });
    });
    req.on('timeout', () => req.destroy(new Error('Homey antwoordt niet')));
    req.on('error', reject);
    if (body) req.write(body);
    req.end();
  });
}

let apparaten = {};       // naam -> apparaat uit Homey
let apparatenOpId = {};   // id -> apparaat
let apparatenTijd = 0;
async function leesApparaten() {
  const alle = await homey('GET', '/api/manager/devices/device');
  const opNaam = {};
  const opId = {};
  Object.values(alle).forEach((d) => { opNaam[d.name] = d; opId[d.id] = d; });
  apparaten = opNaam;
  apparatenOpId = opId;
  apparatenTijd = Date.now();
  return opNaam;
}
function waarde(naam, capability) {
  const d = apparaten[naam];
  const c = d && d.capabilitiesObj && d.capabilitiesObj[capability];
  return c ? c.value : undefined;
}
async function zet(naam, capability, nieuw) {
  const d = apparaten[naam];
  if (!d) throw new Error('onbekend in Homey: ' + naam);
  if (!(d.capabilitiesObj && capability in d.capabilitiesObj)) throw new Error(naam + ' heeft geen ' + capability);
  if (DROOG) { log('[droog] ' + naam + ' ' + capability + ' -> ' + nieuw); return; }
  await homey('PUT', '/api/manager/devices/device/' + d.id + '/capability/' + capability, { value: nieuw });
  if (d.capabilitiesObj[capability]) d.capabilitiesObj[capability].value = nieuw;
}

/* ---------- acties ---------- */
const lichtNamen = (cfg.lichtBeneden || []);
const uitNamen = ((cfg.allesUit && cfg.allesUit.uit) || []);
const zetLijst = ((cfg.allesUit && cfg.allesUit.zet) || []);
const tussenMs = cfg.tussenMs == null ? 120 : cfg.tussenMs;
const ongedaanBestand = pad(cfg.ongedaanBestand || 'ongedaan.json');

function lichtAan() { return lichtNamen.some((n) => waarde(n, 'onoff') === true); }

/** Voert een rij stappen na elkaar uit; een fout stopt de rest niet. */
async function voerUit(stappen) {
  const fouten = [];
  for (const s of stappen) {
    try { await zet(s.naam, s.capability, s.waarde); } catch (e) { fouten.push(s.naam); log('fout: ' + e.message); }
    if (tussenMs) await wacht(tussenMs);
  }
  return fouten;
}
function resultaat(fouten, titel, tekst, extra) {
  if (fouten.length) {
    return Object.assign({ ok: false, titel: 'Niet alles gelukt', tekst: 'Niet gelukt: ' + fouten.join(', ') + '.' }, extra || {});
  }
  return Object.assign({ ok: true, titel, tekst }, extra || {});
}

async function actieLicht(aan) {
  await leesApparaten();
  const fouten = await voerUit(lichtNamen.map((n) => ({ naam: n, capability: 'onoff', waarde: aan })));
  return resultaat(fouten, aan ? 'Licht aan' : 'Licht uit', '', { licht: lichtAan(), melding: fouten.length > 0 });
}

async function actieAllesUit() {
  await leesApparaten();
  // Alleen onthouden wat echt verandert, zodat "ongedaan" niets aanzet wat al uit was.
  const terug = [];
  const stappen = [];
  uitNamen.forEach((n) => {
    const nu = waarde(n, 'onoff');
    if (nu === true) terug.push({ naam: n, capability: 'onoff', waarde: true });
    if (nu !== false) stappen.push({ naam: n, capability: 'onoff', waarde: false });
  });
  zetLijst.forEach((z) => {
    const nu = waarde(z.naam, z.capability);
    if (typeof nu === 'number' && nu > z.waarde) {
      terug.push({ naam: z.naam, capability: z.capability, waarde: nu });
      stappen.push({ naam: z.naam, capability: z.capability, waarde: z.waarde });
    } else if (nu === undefined) {
      stappen.push({ naam: z.naam, capability: z.capability, waarde: z.waarde });
    }
  });
  if (!DROOG) fs.writeFileSync(ongedaanBestand, JSON.stringify({ tijd: new Date().toISOString(), terug }, null, 1));
  else log('[droog] ongedaan zou onthouden: ' + JSON.stringify(terug));
  const fouten = await voerUit(stappen);
  log('alles_uit: ' + stappen.length + ' geschakeld, ' + fouten.length + ' fout(en)');
  const tekst = stappen.length ? 'Uitgezet: ' + stappen.map((s) => s.naam).join(', ') + '.' : 'Alles stond al uit.';
  return resultaat(fouten, 'Alles is uit', tekst, { licht: lichtAan(), ongedaan: terug.length > 0, melding: true });
}

async function actieSchakel(id) {
  if (Date.now() - apparatenTijd > 3000) await leesApparaten();
  const d = apparatenOpId[id];
  if (!d) return { ok: false, titel: 'Onbekend apparaat', tekst: String(id), melding: false };
  if (alleenLezen(d)) return { ok: false, titel: d.name + ' schakel je niet vanaf het scherm', tekst: '', melding: false };
  const nu = waarde(d.name, 'onoff');
  if (nu === undefined) return { ok: false, titel: d.name + ' kan niet aan/uit', tekst: '', melding: false };
  await zet(d.name, 'onoff', !nu);
  log('schakel: ' + d.name + ' -> ' + (!nu ? 'aan' : 'uit'));
  return { ok: true, titel: d.name, aan: !nu, melding: false };
}

async function actieOngedaan() {
  let bewaard;
  try { bewaard = JSON.parse(fs.readFileSync(ongedaanBestand, 'utf8')); } catch (e) { bewaard = null; }
  if (!bewaard || !bewaard.terug || !bewaard.terug.length) {
    return { ok: true, titel: 'Niets terug te zetten', tekst: '', licht: lichtAan(), melding: true };
  }
  await leesApparaten();
  const fouten = await voerUit(bewaard.terug);
  if (!DROOG && !fouten.length) fs.writeFileSync(ongedaanBestand, JSON.stringify({ tijd: new Date().toISOString(), terug: [] }));
  log('ongedaan: ' + bewaard.terug.length + ' teruggezet, ' + fouten.length + ' fout(en)');
  return resultaat(fouten, 'Weer aangezet', 'Teruggezet: ' + bewaard.terug.map((s) => s.naam).join(', ') + '.', { licht: lichtAan(), melding: true });
}

/* ---------- spraak ---------- */
const spraak = cfg.spraak || {};
const geluidMap = pad(spraak.map || 'geluid');
/** Speelt geluid/<naam>.mp3 af op de ingestelde speakers. Wacht er niet op. */
function spreek(naam) {
  const speakers = spraak.luidsprekers || [];
  if (!speakers.length || !spraak.basisUrl) return;
  if (!fs.existsSync(path.join(geluidMap, naam + '.mp3'))) { log('spraak: geen geluid voor ' + naam); return; }
  const url = spraak.basisUrl.replace(/\/$/, '') + '/geluid/' + naam + '.mp3';
  speakers.forEach((speaker) => {
    const d = apparaten[speaker];
    if (!d || d.class !== 'speaker') { log('spraak: geen speaker "' + speaker + '" in Homey'); return; }
    if (DROOG) { log('[droog] ' + speaker + ' zou afspelen: ' + url); return; }
    const uri = 'homey:device:' + d.id;
    homey('POST', '/api/manager/flow/flowcardaction/' + uri + '/' + uri + ':castAudio/run', { args: { url } }, spraak.tokenBestand)
      .then(() => log('gesproken op ' + speaker + ': ' + naam))
      .catch((e) => log('spraak op ' + speaker + ' mislukt: ' + e.message));
  });
}

// Eén actie tegelijk
let rij = Promise.resolve();
function doe(naam, inhoud) {
  const taak = () => {
    if (naam === 'schakel') return actieSchakel(inhoud && inhoud.id);
    log('actie: ' + naam + (DROOG ? ' (droog)' : ''));
    if (naam === 'licht_aan') return actieLicht(true);
    if (naam === 'licht_uit') return actieLicht(false);
    if (naam === 'alles_uit') return actieAllesUit();
    if (naam === 'ongedaan') return actieOngedaan();
    return Promise.resolve({ ok: false, titel: 'Onbekende knop', tekst: String(naam), melding: true });
  };
  const uit = rij.then(taak).then((r) => {
    if (r && r.ok && (naam === 'alles_uit' || naam === 'ongedaan') && r.titel !== 'Niets terug te zetten') spreek(naam);
    return r;
  }).catch((e) => {
    log('actie ' + naam + ' mislukt: ' + e.message);
    return { ok: false, titel: 'Niet gelukt', tekst: 'Homey is niet bereikbaar.', melding: true };
  });
  rij = uit.then(() => {}, () => {});
  return uit;
}

/* ---------- muur.json ---------- */
const muur = maak({
  outDir: pad(cfg.uitvoerMap || '.'),
  lat: cfg.lat, lon: cfg.lon,
  binnen: cfg.binnen || 'beneden',
  log,
});
function leesData() {
  const bron = cfg.data;
  if (/^https?:/.test(bron)) {
    return new Promise((resolve, reject) => {
      const lib = bron.startsWith('https:') ? https : http;
      lib.get(bron + (bron.includes('?') ? '&' : '?') + Date.now(), { timeout: 10000 }, (res) => {
        let b = ''; res.setEncoding('utf8');
        res.on('data', (c) => { b += c; });
        res.on('end', () => (res.statusCode === 200 ? resolve(b) : reject(new Error('HTTP ' + res.statusCode))));
      }).on('error', reject).on('timeout', function () { this.destroy(new Error('timeout')); });
    });
  }
  return Promise.resolve(fs.readFileSync(pad(bron), 'utf8'));
}
function allesUitTekst() {
  const delen = uitNamen.slice();
  zetLijst.forEach((z) => delen.push(z.naam + ' naar ' + z.waarde + (z.capability === 'target_temperature' ? '°' : '')));
  return delen.join(', ');
}
async function ronde() {
  try {
    const payload = JSON.parse(await leesData());
    if (Date.now() - apparatenTijd > (cfg.homeySeconden || 10) * 1000) {
      try { await leesApparaten(); } catch (e) { log('Homey lezen mislukt: ' + e.message); }
    }
    const uit = muur.bouw(payload);
    uit.licht = { aan: lichtAan() };
    uit.allesUit = allesUitTekst();
    await leesUnifi();
    uit.thuis = thuisNu(uit);
    uit.netwerk = netwerk;
    uit.homey = Object.keys(apparatenOpId).length;
    const tmp = muur.doel + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(uit));
    fs.renameSync(tmp, muur.doel);
    muur.ververs();
  } catch (e) {
    log('ronde mislukt: ' + e.message);
  }
}

/* ---------- Homey-pagina: alle apparaten ---------- */
const getal = (x, n) => Number(x).toFixed(n).replace('.', ',');
const vermogen = (w) => (w == null || isNaN(w) ? '-' : Math.abs(w) >= 1000 ? getal(w / 1000, 2) + ' kW' : Math.round(w) + ' W');
const GROEPEN = ['Lampen', 'Stekkers en schakelaars', 'Klimaat en sensoren', 'Energie en auto', 'Speakers', 'Overig'];

function soort(d) {
  const c = d.class, caps = d.capabilitiesObj || {};
  if (c === 'light') return ['Lampen', 'lamp'];
  if (c === 'socket') return /lamp|licht|ledstrip/i.test(d.name) ? ['Lampen', 'lamp'] : ['Stekkers en schakelaars', 'stekker'];
  if (c === 'thermostat') return ['Klimaat en sensoren', 'thermostaat'];
  if (c === 'sensor') {
    if (caps.alarm_smoke) return ['Klimaat en sensoren', 'rook'];
    if (caps.alarm_motion) return ['Klimaat en sensoren', 'beweging'];
    if (caps.measure_temperature) return ['Klimaat en sensoren', 'temperatuur'];
    return ['Energie en auto', 'meter'];
  }
  if (c === 'solarpanel') return ['Energie en auto', 'zon'];
  if (c === 'battery') return ['Energie en auto', 'accu'];
  if (c === 'evcharger') return ['Energie en auto', 'laadpaal'];
  if (c === 'car') return ['Energie en auto', 'auto'];
  if (c === 'speaker') return ['Speakers', 'speaker'];
  if (c === 'camera') return ['Overig', 'camera'];
  return ['Overig', 'overig'];
}
function stand(d, icoon) {
  const caps = d.capabilitiesObj || {};
  const v = (c) => (caps[c] ? caps[c].value : undefined);
  if (d.available === false) return 'offline';
  if (v('onoff') !== undefined) {
    if (!v('onoff')) return 'uit';
    if (v('dim') != null) return Math.round(v('dim') * 100) + '%';
    if (v('measure_power') > 1) return vermogen(v('measure_power'));
    return 'aan';
  }
  if (icoon === 'rook') return v('alarm_smoke') ? 'ROOK!' : 'ok';
  if (icoon === 'beweging') return v('alarm_motion') ? 'beweging' : 'rust';
  if (icoon === 'thermostaat' || icoon === 'temperatuur') return v('measure_temperature') != null ? getal(v('measure_temperature'), 1) + '°' : '';
  if (icoon === 'accu' || icoon === 'auto') return v('measure_battery') != null ? Math.round(v('measure_battery')) + '%' : '';
  if (icoon === 'speaker') return v('speaker_playing') ? 'speelt' : '';
  if (v('measure_power') != null) return vermogen(v('measure_power'));
  return '';
}
// Niet met één tik op het scherm te schakelen (instelling "nietSchakelen", een reguliere expressie op de naam)
const NIET_SCHAKELEN = new RegExp(cfg.nietSchakelen || 'koelkast|^cv$|wallbox|nas', 'i');
const alleenLezen = (d) => NIET_SCHAKELEN.test(d.name) || ['battery', 'evcharger', 'car', 'thermostat'].includes(d.class);
function apparatenVoorScherm() {
  const groepen = {};
  Object.values(apparatenOpId).forEach((d) => {
    if (d.hidden) return;
    const [groep, icoon] = soort(d);
    const onoff = d.capabilitiesObj && d.capabilitiesObj.onoff;
    (groepen[groep] = groepen[groep] || []).push({
      id: d.id, n: d.name, i: icoon,
      on: onoff ? (onoff.value ? 1 : 0) : -1,
      w: stand(d, icoon),
      s: onoff && d.available !== false && !alleenLezen(d) ? 1 : 0,
      ok: d.available === false ? 0 : 1,
    });
  });
  return {
    groepen: GROEPEN.filter((g) => groepen[g]).map((g) => ({
      t: g, a: groepen[g].sort((a, b) => a.n.localeCompare(b.n, 'nl')),
    })),
  };
}

/* ---------- UniFi (optioneel) ---------- */
const unifi = cfg.unifi || null;
let netwerk = { apparaten: unifi ? '-' : 'geen koppeling', binnen: '-', uit: '-' };
let unifiTijd = 0, unifiSite = null, unifiGateway = null, unifiFoutTijd = 0;
function unifiGet(p) {
  return new Promise((resolve, reject) => {
    const sleutel = unifi.sleutelBestand ? fs.readFileSync(pad(unifi.sleutelBestand), 'utf8').trim() : unifi.sleutel;
    https.get({
      host: unifi.host, path: '/proxy/network/integration/v1' + p, timeout: 8000,
      headers: { 'X-API-KEY': sleutel, Accept: 'application/json' }, rejectUnauthorized: false,
    }, (res) => {
      let b = ''; res.setEncoding('utf8');
      res.on('data', (c) => { b += c; });
      res.on('end', () => {
        if (res.statusCode !== 200) { reject(new Error('UniFi HTTP ' + res.statusCode + ' op ' + p)); return; }
        try { resolve(JSON.parse(b)); } catch (e) { reject(e); }
      });
    }).on('error', reject).on('timeout', function () { this.destroy(new Error('UniFi antwoordt niet')); });
  });
}
const mbit = (bps) => (bps == null || isNaN(bps) ? '-' : getal(bps / 1e6, bps < 1e7 ? 1 : 0) + ' Mbit/s');
async function leesUnifi() {
  if (!unifi || Date.now() - unifiTijd < (unifi.seconden || 20) * 1000) return;
  unifiTijd = Date.now();
  try {
    if (!unifiSite) unifiSite = (await unifiGet('/sites')).data[0].id;
    const clients = await unifiGet('/sites/' + unifiSite + '/clients?limit=1');
    if (!unifiGateway) {
      const lijst = (await unifiGet('/sites/' + unifiSite + '/devices?limit=100')).data || [];
      const gw = lijst.find((x) => /gateway|ucg|udm|uxg|udr|ucg/i.test([x.model, x.name, (x.features || []).join(' ')].join(' '))) || lijst[0];
      unifiGateway = gw && gw.id;
    }
    let up = {};
    if (unifiGateway) up = ((await unifiGet('/sites/' + unifiSite + '/devices/' + unifiGateway + '/statistics/latest')).uplink) || {};
    netwerk = { apparaten: String(clients.totalCount != null ? clients.totalCount : '-'), binnen: mbit(up.rxRateBps), uit: mbit(up.txRateBps) };
  } catch (e) {
    if (Date.now() - unifiFoutTijd > 300000) { log('UniFi lezen mislukt: ' + e.message); unifiFoutTijd = Date.now(); }
    netwerk = { apparaten: 'niet bereikbaar', binnen: '-', uit: '-' };
    unifiSite = null; unifiGateway = null;
  }
}
function thuisNu(uit) {
  const tegel = (t) => (uit.energie || []).find((x) => x.t === t) || {};
  const net = tegel('NET');
  return {
    huis: tegel('HUIS').w || '-',
    zon: tegel('ZON').w || '-',
    net: net.w ? net.w + (net.k === 'net-uit' ? ' terug' : ' af') : '-',
    accu: (uit.overzicht && uit.overzicht.accu) || '-',
  };
}

/* ---------- webserver voor de knoppen ---------- */
function antwoord(res, code, obj) {
  const b = JSON.stringify(obj);
  res.writeHead(code, { 'Content-Type': 'application/json; charset=utf-8', 'Content-Length': Buffer.byteLength(b) });
  res.end(b);
}
const server = http.createServer((req, res) => {
  if (req.method === 'GET' && req.url === '/status') {
    antwoord(res, 200, { ok: true, droog: DROOG, apparaten: Object.keys(apparaten).length, licht: lichtAan() });
    return;
  }
  // Alleen lezen, dus zonder sleutel: ook voor een testpagina in de browser.
  // De poort is alleen op het thuisnetwerk bereikbaar. Schakelen (POST /actie) vraagt wel de sleutel.
  if (req.method === 'GET' && req.url.split('?')[0] === '/apparaten') {
    const klaar = () => antwoord(res, 200, apparatenVoorScherm());
    if (Date.now() - apparatenTijd > 3000) leesApparaten().then(klaar, () => (apparatenTijd ? klaar() : antwoord(res, 502, { ok: false })));
    else klaar();
    return;
  }
  // De mp3's voor de speakers. Homey controleert het adres eerst met HEAD.
  const geluid = /^\/geluid\/([a-z0-9_]+)\.mp3$/.exec(req.url.split('?')[0]);
  if (geluid && (req.method === 'GET' || req.method === 'HEAD')) {
    let inhoud;
    try { inhoud = fs.readFileSync(path.join(geluidMap, geluid[1] + '.mp3')); } catch (e) { antwoord(res, 404, { ok: false }); return; }
    res.writeHead(200, { 'Content-Type': 'audio/mpeg', 'Content-Length': inhoud.length });
    res.end(req.method === 'HEAD' ? undefined : inhoud);
    return;
  }
  if (req.method !== 'POST' || req.url.split('?')[0] !== '/actie') { antwoord(res, 404, { ok: false }); return; }
  if (cfg.sleutel && req.headers['x-sleutel'] !== cfg.sleutel) {
    log('actie geweigerd: verkeerde sleutel van ' + req.socket.remoteAddress);
    antwoord(res, 403, { ok: false, titel: 'Niet toegestaan', tekst: '', melding: true });
    return;
  }
  let b = '';
  req.setEncoding('utf8');
  req.on('data', (c) => { b += c; if (b.length > 2000) req.destroy(); });
  req.on('end', () => {
    let inhoud = {};
    try { inhoud = JSON.parse(b) || {}; } catch (e) { inhoud = {}; }
    doe(inhoud.actie || '', inhoud).then((r) => { antwoord(res, 200, r); if (inhoud.actie !== 'schakel') ronde(); });
  });
});

/* ---------- starten ---------- */
(async () => {
  try {
    await leesApparaten();
    const gevraagd = lichtNamen.concat(uitNamen, zetLijst.map((z) => z.naam));
    const onbekend = [...new Set(gevraagd)].filter((n) => !apparaten[n]);
    if (onbekend.length) log('LET OP, niet gevonden in Homey: ' + onbekend.join(', '));
    else log('alle ' + new Set(gevraagd).size + ' apparaten gevonden in Homey');
  } catch (e) {
    log('Homey bij het starten niet bereikbaar: ' + e.message);
  }
  server.listen(cfg.poort || 8765, () => log('dienst luistert op poort ' + (cfg.poort || 8765) + (DROOG ? ' (droog: er wordt niets geschakeld)' : '')));
  ronde();
  setInterval(ronde, (cfg.seconden || 10) * 1000);
})();
