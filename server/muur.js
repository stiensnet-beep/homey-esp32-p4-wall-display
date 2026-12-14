'use strict';
/**
 * muur.js — maakt muur.json, het kleine gegevensbestand voor het muurdisplay.
 *
 * Het display toont alleen kant-en-klare teksten. Alle opmaak (komma's,
 * eenheden, Nederlandse woorden) gebeurt hier, zodat de firmware eenvoudig
 * blijft en een andere tekst geen nieuwe firmware vraagt.
 *
 * Twee manieren van gebruik:
 *
 *   1. Los, als eigen proces:
 *        node muur.js --data https://voorbeeld.nl/energy/data.json --out ./uit
 *        node muur.js --data ./data.json --out ./uit --once
 *
 *   2. Vanuit de energie-collector, na elke meting:
 *        const muur = require('./muur').maak({ outDir, lat, lon });
 *        muur.update(payload);        // payload = de inhoud van data.json
 *
 * Bronnen: data.json van de energie-collector (Homey), het weerbericht en de
 * vijfdaagse van Buienradar (data.buienradar.nl) en de regenverwachting per
 * 5 minuten (gpsgadget.buienradar.nl).
 */
const fs = require('fs');
const path = require('path');
const http = require('http');
const https = require('https');

const STANDAARD = {
  outDir: '.',
  bestand: 'muur.json',
  lat: 52.1,
  lon: 5.18,
  tijdzone: 'Europe/Amsterdam',
  binnen: 'beneden',          // deel van de naam van de binnensensor in climate[]
  weerSeconden: 600,
  regenSeconden: 300,
  // Verbruikers die bij "alles uit" blijven aanstaan (voor de lijst op het scherm)
  nietUit: 'koelkast|^cv$|wallbox',
};

// Material Design Icons: de codepunten staan ook in de firmware (font f_icoon).
const ICOON = {
  zon: '\u{F0599}', halfbewolkt: '\u{F0595}', bewolkt: '\u{F0590}', mist: '\u{F0591}',
  zonregen: '\u{F0F33}', regen: '\u{F0597}', zwareregen: '\u{F0596}',
  onweer: '\u{F067E}', zononweer: '\u{F0F32}', sneeuw: '\u{F0598}', natsneeuw: '\u{F067F}',
};
// Buienradar-iconcode (de letter in de bestandsnaam) naar een eigen icoon.
const BUIENRADAR_ICOON = {
  a: 'zon', b: 'halfbewolkt', j: 'halfbewolkt', o: 'halfbewolkt', r: 'halfbewolkt',
  c: 'bewolkt', p: 'bewolkt', d: 'mist', n: 'mist',
  f: 'zonregen', h: 'zonregen', k: 'zonregen', l: 'regen', m: 'regen', q: 'zwareregen',
  g: 'zononweer', s: 'onweer', i: 'sneeuw', t: 'sneeuw', u: 'sneeuw', v: 'sneeuw', w: 'natsneeuw',
};

/* ---------- opmaak ---------- */
function getal(v, d) {
  const n = Number(v);
  if (!isFinite(n)) return '-';
  return n.toFixed(d).replace('.', ',');
}
function graden(v) { return typeof v === 'number' ? getal(v, 1) + '°' : '-'; }
function vermogen(w) {
  if (typeof w !== 'number' || !isFinite(w)) return '-';
  const a = Math.abs(w), teken = w < 0 ? '-' : '';
  return a >= 1000 ? teken + getal(a / 1000, 2) + ' kW' : teken + Math.round(a) + ' W';
}
function eur(v) { return '€ ' + getal(v, 3); }
function pct(v) { return v == null ? '-' : Math.round(v) + '%'; }

/** Tekst beperken tot tekens die het lettertype op het display heeft. */
function schoon(tekst) {
  return String(tekst == null ? '' : tekst)
    .replace(/<[^>]*>/g, ' ')
    .replace(/&nbsp;/g, ' ').replace(/&amp;/g, '&').replace(/&quot;/g, '"')
    .replace(/&#39;|&apos;/g, "'").replace(/&lt;/g, '<').replace(/&gt;/g, '>')
    .replace(/[‘’‚]/g, "'").replace(/[“”„]/g, '"')
    .replace(/…/g, '...').replace(/[–—−]/g, '-')
    .replace(/[   ]/g, ' ')
    .replace(/\s+/g, ' ').trim();
}

function maakTijd(tijdzone) {
  const uurMin = new Intl.DateTimeFormat('en-GB', { timeZone: tijdzone, hour: '2-digit', minute: '2-digit', hour12: false });
  const dagNaam = new Intl.DateTimeFormat('en-US', { timeZone: tijdzone, weekday: 'short' });
  const KORT = { Mon: 'ma', Tue: 'di', Wed: 'wo', Thu: 'do', Fri: 'vr', Sat: 'za', Sun: 'zo' };
  return {
    klok(iso) { return uurMin.format(new Date(iso)).replace(/^24/, '00'); },
    delen(iso) { const p = this.klok(iso).split(':'); return { uur: +p[0], min: +p[1] }; },
    dag(iso) { return KORT[dagNaam.format(new Date(iso))] || ''; },
  };
}

/* ---------- ophalen ---------- */
function haal(url, timeout = 15000) {
  return new Promise((resolve, reject) => {
    const lib = url.startsWith('https:') ? https : http;
    const req = lib.get(url, { timeout, headers: { 'User-Agent': 'muurdisplay/1.0' } }, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
        res.resume();
        haal(new URL(res.headers.location, url).href, timeout).then(resolve, reject);
        return;
      }
      if (res.statusCode !== 200) { res.resume(); reject(new Error('HTTP ' + res.statusCode + ' van ' + url)); return; }
      const stukken = [];
      res.on('data', (c) => stukken.push(c));
      res.on('end', () => resolve(Buffer.concat(stukken).toString('utf8')));
    });
    req.on('timeout', () => req.destroy(new Error('timeout bij ' + url)));
    req.on('error', reject);
  });
}

/* ---------- onderdelen ---------- */
function bouwPrijs(price, tijd) {
  const a = price && price.ahead;
  if (!a || a.length < 2) return null;
  const v = a.map((p) => p.eurKwh);
  const max = Math.max(...v), lo = Math.min(...v, 0), bereik = (max - lo) || 1;
  const gem = v.reduce((x, y) => x + y, 0) / v.length;
  const laag = v.indexOf(Math.min(...v));
  const stap = a.length > 60 ? 6 : 3;
  const as = [];
  a.forEach((p, i) => {
    const t = tijd.delen(p.from);
    if (t.min === 0 && t.uur % stap === 0) as.push({ i, t: tijd.klok(p.from) });
  });
  return {
    nu: eur(v[0]),
    laag: eur(v[laag]),
    laagOm: tijd.klok(a[laag].from),
    gem: eur(gem),
    balken: v.map((x) => Math.max(1, Math.round((x - lo) / bereik * 100))),
    laagIndex: laag,
    gemPct: Math.round((gem - lo) / bereik * 100),
    as,
  };
}

function accuTegel(b, nr) {
  const st = b.state === 'charging' ? 'laadt' : b.state === 'discharging' ? 'levert' : b.state === 'offline' ? 'offline' : 'rust';
  return {
    t: 'ACCU ' + nr, w: vermogen(Math.abs(b.power || 0)), k: 'accu',
    s: pct(b.soc) + ' · ' + getal(b.storedKwh || 0, 2) + ' kWh · ' + st,
    n: b.soc == null ? -1 : Math.max(0, Math.min(100, Math.round(b.soc))),
    nk: b.soc < 30 ? 'zon' : 'accu',
  };
}

function bouwEnergie(d) {
  const g = d.grid || {}, s = d.solar || {}, c = d.car || {}, wb = d.wallbox || {};
  const tegels = [];
  tegels.push({ t: 'ZON', w: vermogen(s.nowW), k: 'zon', s: 'vandaag ' + getal(s.todayKwh || 0, 2) + ' kWh', n: -1 });
  tegels.push({
    t: 'NET', w: vermogen(g.nowW), k: g.nowW > 0 ? 'net-in' : 'net-uit',
    s: 'af ' + getal(g.importedToday || 0, 2) + ' · terug ' + getal(g.exportedToday || 0, 2) + ' kWh', n: -1,
  });
  tegels.push({ t: 'HUIS', w: vermogen(d.house && d.house.nowW), k: 'huis', s: 'actueel verbruik', n: -1 });
  const accus = (d.batteries || []).slice(0, 2);
  accus.forEach((b, i) => tegels.push(accuTegel(b, i + 1)));
  while (tegels.length < 5) tegels.push({ t: 'ACCU', w: '-', k: 'accu', s: '', n: -1 });
  tegels.push({
    t: 'LAADPAAL', w: vermogen(wb.powerW || 0), k: 'laad', s: 'Auto ' + pct(c.batteryPct),
    n: c.batteryPct == null ? -1 : Math.max(0, Math.min(100, Math.round(c.batteryPct))), nk: 'laad',
  });
  return tegels;
}

function bouwOverzicht(d, prijs, regen) {
  const p = d.price || {}, bat = d.batteries || [], c = d.car || {}, s = d.solar || {}, g = d.grid || {};
  return {
    prijs: typeof p.nowEurKwh === 'number' ? eur(p.nowEurKwh) : (prijs ? prijs.nu : '-'),
    prijs2: prijs ? 'goedkoopst ' + prijs.laagOm : '',
    zon: vermogen(s.nowW),
    zon2: 'vandaag ' + getal(s.todayKwh || 0, 2) + ' kWh',
    accu: bat.length ? bat.map((b) => pct(b.soc)).join(' · ') : '-',
    accu2: bat.length ? 'samen ' + getal((d.totals && d.totals.batteryStoredKwh) || 0, 2) + ' kWh' : '',
    auto: pct(c.batteryPct),
    auto2: c.batteryPct == null ? '' : (c.chargingState === 'plugged_out' ? 'niet aan de laadpaal' : 'aan de laadpaal'),
    regen: regen ? regen.kop : '-',
    regen2: regen ? regen.sub : 'niet bereikbaar',
    gas: typeof g.gasToday === 'number' ? getal(g.gasToday, 1) + ' m³' : '-',
    gas2: 'vandaag',
  };
}

function bouwRegen(tekst) {
  const rijen = tekst.trim().split(/\r?\n/).map((l) => {
    const p = l.split('|'), v = parseInt(p[0], 10);
    return { mm: v > 0 ? Math.pow(10, (v - 109) / 32) : 0, tijd: (p[1] || '').trim() };
  }).filter((r) => r.tijd);
  if (!rijen.length) return null;
  const nat = rijen.filter((x) => x.mm >= 0.1);
  if (!nat.length) return { kop: 'Droog', sub: 'komende 2 uur' };
  if (rijen[0].mm >= 0.1) {
    const droog = rijen.filter((x) => x.mm < 0.1)[0];
    return { kop: 'Nu regen', sub: droog ? 'droog om ' + droog.tijd : 'blijft 2 uur nat' };
  }
  return { kop: 'Regen', sub: 'vanaf ' + nat[0].tijd };
}

function bouwWeer(feed, tijd) {
  const f = feed && feed.forecast;
  if (!f || !f.weatherreport) return null;
  const rep = f.weatherreport;
  const dagen = (f.fivedayforecast || []).slice(0, 5).map((x) => {
    const m = /\/([a-z]{1,2})\.png/i.exec(x.iconurl || '');
    const letter = m ? m[1].toLowerCase().charAt(0) : '';
    return {
      d: tijd.dag(x.day.length <= 19 ? x.day + '+01:00' : x.day),
      i: ICOON[BUIENRADAR_ICOON[letter] || 'bewolkt'],
      max: x.maxtemperature + '°',
      min: x.mintemperature + '° · ' + x.rainChance + '%',
    };
  });
  return { titel: schoon(rep.title), tekst: schoon(rep.summary), dagen };
}

/* ---------- het geheel ---------- */
function maak(opties) {
  const cfg = Object.assign({}, STANDAARD, opties || {});
  const tijd = maakTijd(cfg.tijdzone);
  const binnenRe = new RegExp(cfg.binnen, 'i');
  const nietUitRe = new RegExp(cfg.nietUit, 'i');
  const doel = path.join(cfg.outDir, cfg.bestand);
  const log = cfg.log || (() => {});
  let weer = null, regen = null, weerTijd = 0, regenTijd = 0, bezigWeer = false, bezigRegen = false;

  function ververs() {
    const nu = Date.now();
    if (!bezigWeer && nu - weerTijd > cfg.weerSeconden * 1000) {
      bezigWeer = true; weerTijd = nu;
      haal('https://data.buienradar.nl/2.0/feed/json')
        .then((t) => { const w = bouwWeer(JSON.parse(t), tijd); if (w) weer = w; })
        .catch((e) => { log('muur: weerbericht mislukt: ' + e.message); weerTijd = nu - cfg.weerSeconden * 1000 + 60000; })
        .then(() => { bezigWeer = false; });
    }
    if (!bezigRegen && nu - regenTijd > cfg.regenSeconden * 1000) {
      bezigRegen = true; regenTijd = nu;
      haal('https://gpsgadget.buienradar.nl/data/raintext?lat=' + cfg.lat + '&lon=' + cfg.lon)
        .then((t) => { regen = bouwRegen(t); })
        .catch((e) => { log('muur: regen mislukt: ' + e.message); regen = null; regenTijd = nu - cfg.regenSeconden * 1000 + 60000; })
        .then(() => { bezigRegen = false; });
    }
  }

  function bouw(d) {
    const prijs = bouwPrijs(d.price, tijd);
    const beneden = (d.climate || []).filter((x) => binnenRe.test(x.name))[0];
    const uit = (d.consumers || []).filter((c) => !nietUitRe.test(c.name)).map((c) => c.name);
    const gemaakt = Date.parse(d.generated) || Date.now();
    return {
      versie: 1,
      ts: Math.round(gemaakt / 1000),
      oud: !!d.stale,
      rust: {
        binnen: graden(beneden && beneden.temperature),
        buiten: graden(d.sun && d.sun.temperatureC),
        huis: vermogen(d.house && d.house.nowW),
      },
      overzicht: bouwOverzicht(d, prijs, regen),
      energie: bouwEnergie(d),
      prijs,
      weer: {
        titel: weer ? weer.titel : 'Weerbericht niet bereikbaar',
        tekst: weer ? weer.tekst : '',
        regen: regen ? regen.kop + ' ' + regen.sub : '',
        dagen: weer ? weer.dagen : [],
      },
      allesUit: 'Lampen' + (uit.length ? ', ' + uit.join(', ') : '') + ' · verwarming naar 17°',
    };
  }

  function update(payload) {
    ververs();
    const uit = bouw(payload);
    const tmp = doel + '.tmp';
    fs.writeFileSync(tmp, JSON.stringify(uit));
    fs.renameSync(tmp, doel);
    return uit;
  }

  return { update, bouw, ververs, doel };
}

module.exports = { maak, schoon, bouwRegen, bouwPrijs };

/* ---------- los draaien ---------- */
if (require.main === module) {
  const arg = (vlag, anders) => { const i = process.argv.indexOf(vlag); return i === -1 ? anders : process.argv[i + 1]; };
  const bron = arg('--data');
  if (!bron) { console.error('Gebruik: node muur.js --data <url of bestand> --out <map> [--lat 53.2 --lon 5.7] [--seconden 10] [--once]'); process.exit(1); }
  const eenmaal = process.argv.includes('--once');
  const seconden = Number(arg('--seconden', 10));
  const muur = maak({
    outDir: arg('--out', '.'),
    lat: Number(arg('--lat', STANDAARD.lat)),
    lon: Number(arg('--lon', STANDAARD.lon)),
    log: (m) => console.log(new Date().toISOString() + ' ' + m),
  });
  const lees = () => (/^https?:/.test(bron) ? haal(bron + (bron.includes('?') ? '&' : '?') + Date.now()) : Promise.resolve(fs.readFileSync(bron, 'utf8')));
  const ronde = () => lees().then((t) => muur.update(JSON.parse(t)))
    .catch((e) => console.log(new Date().toISOString() + ' muur: ' + e.message));
  if (eenmaal) {
    // Eerst het weer laten binnenkomen, dan één keer schrijven.
    muur.ververs();
    setTimeout(() => ronde().then(() => { console.log('geschreven: ' + muur.doel); process.exit(0); }), 4000);
  } else {
    console.log('muur.js draait: ' + bron + ' -> ' + muur.doel + ' (elke ' + seconden + ' s)');
    ronde();
    setInterval(ronde, seconden * 1000);
  }
}
