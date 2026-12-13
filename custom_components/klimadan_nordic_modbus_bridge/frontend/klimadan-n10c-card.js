/* Klimadan Nordic Modbus Bridge: Lovelace cards, served and registered by the integration
 * (__init__.py async_setup), so no manual resource is needed.
 *
 *   klimadan-n10c-card           drawn like the display's "Diagram" page (hot water tank,
 *                                outdoor, demand/output/COP/SCOP; heating and brine
 *                                pipes that flow at their pump's speed)
 *   klimadan-n10c-heating-card   central heating: on/off, temperatures, heating curve
 *   klimadan-n10c-hotwater-card  hot water: on/off, tank, start/stop temperature
 *   klimadan-n10c-alarm-card     active alarms (reset) and the alarm history
 *   klimadan-n10c-usage-card     electricity use, cost and heat per day/week/year/range (statistics)
 *   klimadan-n10c-graph-card     a few values over the last hours, big values and legend,
 *                                and the switches/settings under the graph
 *
 * Every card writes only through the integration's own entities (switch, number,
 * button services), so each change is the bridge's checked quiet-window job.
 *
 *   type: custom:klimadan-n10c-card
 *   device: <device id>        # optional, when there is more than one bridge
 *   title: Varmepumpe          # optional, default the device name
 *   shower_light: light.bathroom  # optional: someone showers only while it is on
 *   entities:                  # optional, overrides per value
 *     varme_frem: sensor.my_supply
 *
 * Entities are found by the integration's translation keys (entity.py: the /api/state
 * value names, setting_<index>, alarm_aktiv ...), so renamed entity ids keep working. */
const DOMAIN = "klimadan_nordic_modbus_bridge";
const DIAGRAM_KEYS = ["vv", "vv_top", "vv_bund", "ude", "varme_frem", "varme_retur",
  "oensket_fremloeb", "setting_68", "brine_frem", "brine_retur", "behov", "varmeeffekt",
  "cop", "scop", "status", "el_power", "kompressor_hastighed", "alarm_aktiv",
  "koldpumpe_hastighed", "varmepumpe_hastighed"];

/* The brine and central heating pipes always show their flow, at their pump's speed:
 * 50 % is a turn of the dashes a second, 100 % twice that, 0 % stands still; without
 * the pump's speed they move at 50 %'s pace. */
/* the brine pipes from deep blue at -5 °C to sea green at +10 °C (null: unknown) */
function brineColor(t) {
  if (t === null) return null;
  const f = Math.max(0, Math.min(1, (t + 5) / 15));
  const a = [52, 48, 190], b = [64, 186, 160];
  return "rgb(" + a.map((x, i) => Math.round(x + (b[i] - x) * f)).join(",") + ")";
}

/* a pipe in a temperature's colour; without one it keeps its drawn colour */
function tintPipe(n, color) {
  if (!n) return;
  if (color === null || color === "#9aa0a6") n.style.removeProperty("stroke");
  else if (n.style.stroke !== color) n.style.stroke = color;
}

function paceFlow(nodes, pct) {
  const t = pct === null ? 1 : pct > 0 ? Math.max(0.3, Math.min(5, 50 / pct)) : 0;
  const d = (t || 1).toFixed(2) + "s";
  nodes.forEach(n => {
    n.classList.add("on");
    n.classList.toggle("still", t === 0);
    if (n.style.getPropertyValue("--flow-t") !== d) n.style.setProperty("--flow-t", d);
  });
}


/* A New Year firework shell for the drawing: a rocket climbs to (x, y), then a
 * flash and a burst of `n` randomly coloured streaks with a spark at each tip and an inner
 * ring of glitter, which spreads, droops and fades (see .xfirework in the CSS). */
/* the rain over the garden: `n` streaks across it, each a fixed share of the way
 * through its fall (--d), so the drops are spread out from the first frame */
function rainDrops(n) {
  let out = "";
  for (let i = 0; i < n; i++) {
    const j = Math.sin(i * 78.233 + 3.1) * 43758.5453, f = j - Math.floor(j);
    const k = Math.sin(i * 12.9898 + 1.7) * 24634.6345, g = k - Math.floor(k);
    const x = (626 + (i + f * 0.8) * (180 / n)).toFixed(1);
    out += `<path d="M${x} 146v9" style="--d:${g.toFixed(2)}"/>`;
  }
  return out;
}

/* sun rays: thin wedges from the sun at (x, y), `len` long, at these angles
 * (degrees, 0 = to the right, positive downwards) */
function sunRays(x, y, r0, len, angles) {
  return angles.map((a, i) => {
    const w = i % 2 ? 1.4 : 2.4;
    const p = (d, r) => {
      const t = (a + d) * Math.PI / 180;
      return (x + Math.cos(t) * r).toFixed(1) + " " + (y + Math.sin(t) * r).toFixed(1);
    };
    return `<path d="M${p(-w / 3, r0)}L${p(-w, len)}L${p(w, len)}L${p(w / 3, r0)}Z"/>`;
  }).join("");
}

/* little splashes where the rain meets the ground */
function splashes() {
  let out = "";
  [658, 684, 703, 731, 770].forEach((x, i) => {
    out += `<path d="M${x - 3} 304q3-4 6 0" style="--d:${(i * 0.23 % 1).toFixed(2)}"/>`;
  });
  return out;
}

/* the bather's censor mosaic: a grid of `cols` x `rows` squares of `px` in mixed
 * skin tones, the same pattern on every load */
function mosaic(x, y, cols, rows, px) {
  const tones = ["#f1c7a0", "#e8b48c", "#f6d5b5", "#dba27a", "#c98f6a", "#f9dfc4"];
  let out = `<g class="mosaic">`;
  for (let r = 0; r < rows; r++) {
    for (let c = 0; c < cols; c++) {
      const j = Math.sin((r * 31 + c * 17 + 7) * 12.9898) * 43758.5453;
      const t = tones[Math.floor((j - Math.floor(j)) * tones.length)];
      out += `<rect x="${x + c * px}" y="${y + r * px}" width="${px}" height="${px}" fill="${t}"/>`;
    }
  }
  return out + `</g>`;
}

/* the sections of the column radiator, `n` of them `w` wide every `step` */
function radSections(x, y, n, w, step, h) {
  let out = "";
  for (let i = 0; i < n; i++) {
    const sx = (x + i * step).toFixed(1);
    out += `<rect class="rad" x="${sx}" y="${y}" width="${w}" height="${h}" rx="${w / 2}"/>` +
      `<rect class="fin" x="${(x + i * step + 2.2).toFixed(1)}" y="${y + 6}" width="2.4" ` +
      `height="${h - 12}" rx="1.2"/>`;
  }
  return out;
}

/* a random bright colour, so every streak (and every load of the card) differs */
const fwColour = () => `hsl(${Math.floor(Math.random() * 360)},95%,${60 + Math.floor(Math.random() * 12)}%)`;

function firework(x, y, r, n, cls) {
  let streaks = "", sparks = "", glitter = "";
  for (let i = 0; i < n; i++) {
    /* a fixed wobble per streak, so the burst is not a perfect wheel */
    const j = Math.sin(i * 12.9898 + x) * 43758.5453, w = j - Math.floor(j);
    const a = ((i + (w - 0.5) * 0.5) / n) * Math.PI * 2, c = Math.cos(a), s = Math.sin(a);
    const out = i % 2 ? 0.8 + w * 0.12 : 0.95 + w * 0.1, inn = out - 0.42 - w * 0.12;
    const p = (k) => (x + c * r * k).toFixed(1) + " " + (y + s * r * k).toFixed(1);
    const col = fwColour();
    streaks += `<path class="streak" stroke="${col}" d="M${p(inn)}L${p(out)}"/>`;
    sparks += `<circle fill="${col}" cx="${(x + c * r * (out + 0.1)).toFixed(1)}" ` +
      `cy="${(y + s * r * (out + 0.1)).toFixed(1)}" r="${i % 2 ? ".8" : "1.1"}"/>`;
    const b = a + Math.PI / n;
    glitter += `<circle cx="${(x + Math.cos(b) * r * 0.6).toFixed(1)}" ` +
      `cy="${(y + Math.sin(b) * r * 0.6).toFixed(1)}" r=".7"/>`;
  }
  return `<g class="fw ${cls}">` +
    `<path class="rocket" d="M${x} ${y + 2}v7"/>` +
    `<circle class="flash" cx="${x}" cy="${y}" r="${(r * 0.3).toFixed(1)}"/>` +
    `<g class="burst" style="transform-origin:${x}px ${y}px">` +
    streaks +
    `<g class="spark">${sparks}</g>` +
    `<g class="glitter">${glitter}</g></g></g>`;
}

const SVG = `
<svg class="dg" viewBox="0 0 800 440" role="img">
  <defs><linearGradient id="kGCab" x1="0" x2="1">
    <stop offset="0" stop-color="#c9ccd4"/><stop offset=".45" stop-color="#eef0f4"/>
    <stop offset="1" stop-color="#b7bbc5"/></linearGradient>
    <linearGradient id="kGTank" x1="0" x2="0" y1="0" y2="1">
      <stop offset="0" class="ct" stop-color="#9aa0a6"/>
      <stop offset="1" class="cb" stop-color="#9aa0a6"/></linearGradient>
    <linearGradient id="kGRad" x1="0" x2="0" y1="52" y2="158" gradientUnits="userSpaceOnUse">
      <stop offset="0" class="rt" stop-color="#9aa0a6"/>
      <stop offset="1" class="rb" stop-color="#9aa0a6"/></linearGradient>
    <pattern id="kGndSoil" width="48" height="48" patternUnits="userSpaceOnUse">
      <circle class="soil-a" cx="6" cy="9" r="1.8"/><circle class="soil-b" cx="21" cy="5" r="1"/>
      <circle class="soil-a" cx="36" cy="13" r="1.3"/><circle class="soil-b" cx="44" cy="27" r="1.6"/>
      <circle class="soil-a" cx="15" cy="22" r="1.1"/><circle class="soil-a" cx="29" cy="31" r="1.7"/>
      <circle class="soil-b" cx="8" cy="37" r="1.2"/><circle class="soil-a" cx="41" cy="41" r="1.4"/>
      <circle class="soil-b" cx="24" cy="44" r=".9"/><circle class="soil-a" cx="3" cy="25" r=".8"/>
    </pattern>
    <linearGradient id="kGndDeep" x1="0" y1="0" x2="0" y2="1">
      <stop offset="0" stop-color="#000" stop-opacity="0"/>
      <stop offset="1" stop-color="#000" stop-opacity=".3"/></linearGradient>
    <radialGradient id="kSunGlow" cx="610" cy="226" r="80" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffd970" stop-opacity=".4"/>
      <stop offset=".5" stop-color="#ffd970" stop-opacity=".12"/>
      <stop offset="1" stop-color="#ffd970" stop-opacity="0"/></radialGradient>
    <radialGradient id="kFlash" cx="712" cy="200" r="120" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#fff" stop-opacity=".5"/>
      <stop offset=".5" stop-color="#fff" stop-opacity=".18"/>
      <stop offset="1" stop-color="#fff" stop-opacity="0"/></radialGradient>
    <radialGradient id="kTrafoGlow" cx="653.5" cy="222" r="26" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffd25a" stop-opacity=".85"/>
      <stop offset=".45" stop-color="#ffc93c" stop-opacity=".35"/>
      <stop offset="1" stop-color="#ffc93c" stop-opacity="0"/></radialGradient>
    <radialGradient id="kSunRay" cx="610" cy="226" r="185" gradientUnits="userSpaceOnUse">
      <stop offset="0" stop-color="#ffd970" stop-opacity=".55"/>
      <stop offset=".55" stop-color="#ffd970" stop-opacity=".18"/>
      <stop offset="1" stop-color="#ffd970" stop-opacity="0"/></radialGradient>
    <filter id="kFogBlur" x="-30%" y="-80%" width="160%" height="260%">
      <feGaussianBlur stdDeviation="5"/></filter>
    <clipPath id="kGarden"><rect x="648" y="162" width="140" height="142"/></clipPath>
    <clipPath id="kWinGlass2"><rect x="760.7" y="274.7" width="8.6" height="9.6"/></clipPath>
    <clipPath id="kMoleHole"><rect x="655" y="280" width="26" height="24.5"/></clipPath>
    <clipPath id="kWinGlass"><rect x="726.7" y="274.7" width="8.6" height="9.6"/></clipPath></defs>
  <!-- a sunny day: a warm glow and rays from the sun, behind the pole, the fir and the house -->
  <g class="sunfx">
    <circle class="sunglow" cx="610" cy="226" r="80"/>
    <g class="sunrays">${sunRays(610, 226, 18, 185, [-12, -1, 9, 18, 27])}</g>
  </g>
  <g class="supply">
    <circle class="halo" cx="653.5" cy="222" r="26"/>
    <rect class="pole" x="652" y="196" width="5" height="108"/>
    <rect class="arm" x="645" y="199" width="20" height="3.5" rx="1"/>
    <rect class="drum" x="646" y="212" width="15" height="20" rx="3"/>
    <rect class="drum-lit" x="646" y="212" width="15" height="20" rx="3"/>
    <path class="drum-line" d="M646 219h15M646 226h15"/>
    <path class="cable" d="M655 197 Q706 216 757 244"/>
    <path class="cable-flow" d="M655 197 Q706 216 757 244"/>
    <!-- a bird on the cable: it flies off above 2 kW, and bristles when stared at -->
    <g class="bird"><g class="bfly">
      <path class="btail" d="M702.6 212.4l-3.4-1.6.8 2.8z"/>
      <ellipse class="bbody" cx="706" cy="212.6" rx="4" ry="3"/>
      <ellipse class="bbelly" cx="706.8" cy="213.6" rx="2.4" ry="1.6"/>
      <path class="bwing" d="M703.2 211.6q2.6-2 5.2 0q-2.6 2-5.2 0z"/>
      <circle class="bhead" cx="709.4" cy="209.8" r="2.2"/>
      <path class="bbeak" d="M711.4 209.5l2.1.5-2.1.8z"/>
      <circle class="beye" cx="710.1" cy="209.3" r=".42"/>
      <g class="bshock"><path class="bspike" d="M707.7 208.3l-1.3-1.9M708.9 207.6l-.4-2.3M710.3 207.6l.6-2.2M711.4 208.3l1.4-1.6M703.2 210.4l-1.1-1.9M705.3 209.7l-.3-2.1M707.4 209.9l.3-2"/>
        <circle class="beyew" cx="710.1" cy="209.3" r=".95"/><circle class="beye" cx="710.3" cy="209.3" r=".4"/></g>
      <path class="blegs" d="M705.2 215.4v1.2M707 215.5v1.2"/>
    </g></g>
    <text class="t watt" x="655" y="188" text-anchor="middle" data-k="el_power">\u2013</text>
  </g>
  <g class="wx" transform="translate(610,226)">
    <g class="w w-moon" transform="translate(-29.28,-29.28) scale(2.44)"><path d="M12 3a6 6 0 0 0 9 9 9 9 0 1 1-9-9Z"/>
      <circle class="meye" cx="7.6" cy="11.4" r=".9"/><path class="mmouth" d="M6.4 15.4q1.9 1.5 3.8 0"/></g>
    <g class="w w-sun" transform="translate(-14.6,-14.6) scale(1.22)"><circle cx="12" cy="12" r="4.2"/>
      <path class="rays" d="M12 2.4v2.2M12 19.4v2.2M4.6 4.6l1.6 1.6M17.8 17.8l1.6 1.6M2.4 12h2.2M19.4 12h2.2M4.6 19.4l1.6-1.6M17.8 6.2l1.6-1.6"/></g>
    <g class="w w-partly" transform="translate(-14.6,-14.6) scale(1.22)"><circle cx="8.6" cy="7.6" r="3"/>
      <path class="rays" d="M8.6 1.4v1.7M8.6 12.1v1.7M2.4 7.6H4M13.2 7.6h1.6M4.2 3.2l1.2 1.2M11.8 10.8l1.2 1.2M4.2 12l1.2-1.2M11.8 4.4l1.2-1.2"/>
      <path class="cloud" d="M17.8 20.6h-7.3a5 5 0 1 1 4.9-6h1.6a3.2 3.2 0 1 1 .8 6.3Z"/></g>
    <g class="w w-cloud" transform="translate(-14.6,-14.6) scale(1.22)">
      <path class="cloud" d="M17.5 19H9a6 6 0 1 1 5.9-8h2.1a4 4 0 1 1 .5 8Z"/></g>
    <g class="w w-rain" transform="translate(-14.6,-14.6) scale(1.22)">
      <path class="cloud" d="M17.5 15.6H9a5.6 5.6 0 1 1 5.5-7.5h2a3.8 3.8 0 1 1 .5 7.5Z"/>
      <path class="drops" d="M9.4 18.2 8.4 21.4M13.6 18.2 12.6 21.4M17.8 18.2 16.8 21.4"/></g>
    <g class="w w-snow" transform="translate(-14.6,-14.6) scale(1.22)">
      <path class="cloud" d="M17.5 15.6H9a5.6 5.6 0 1 1 5.5-7.5h2a3.8 3.8 0 1 1 .5 7.5Z"/>
      <circle class="flakes" cx="9.2" cy="19.4" r="1.1"/><circle class="flakes" cx="13.4" cy="21" r="1.1"/>
      <circle class="flakes" cx="17.6" cy="19.4" r="1.1"/></g>
  </g>
  <text x="790" y="224" text-anchor="end" class="t v" data-k="ude">\u2013</text>
  <text x="718" y="18" text-anchor="middle" class="t cap" data-l="want"></text>
  <text x="718" y="42" text-anchor="middle" class="t v want" data-k="oensket_fremloeb">\u2013</text>
  <g class="hpbody">
  <g class="cab">
    <rect x="330" y="24" width="124" height="404" fill="url(#kGCab)"/>
    <rect x="458" y="24" width="66" height="404" fill="url(#kGCab)"/>
    <rect x="454" y="24" width="4" height="404" class="gap"/>
    <rect x="470" y="86" width="42" height="26" class="scr"/>
    <rect x="486" y="340" width="10" height="40" class="logo"/>
  </g>
  <!-- a fan under the display, turning with the compressor's speed -->
  <g class="spinner" transform="translate(491,140)" data-k="kompressor_hastighed">
    <title data-l="rpm"></title>
    <circle class="fring" r="17"/>
    <g class="fan">
      <path class="blade" d="M0-3.2C5.6-5.6 9.4-11.9 3.8-15C0-13.1-1.9-7.5 0-3.2Z"/>
      <path class="blade" d="M0-3.2C5.6-5.6 9.4-11.9 3.8-15C0-13.1-1.9-7.5 0-3.2Z" transform="rotate(72)"/>
      <path class="blade" d="M0-3.2C5.6-5.6 9.4-11.9 3.8-15C0-13.1-1.9-7.5 0-3.2Z" transform="rotate(144)"/>
      <path class="blade" d="M0-3.2C5.6-5.6 9.4-11.9 3.8-15C0-13.1-1.9-7.5 0-3.2Z" transform="rotate(216)"/>
      <path class="blade" d="M0-3.2C5.6-5.6 9.4-11.9 3.8-15C0-13.1-1.9-7.5 0-3.2Z" transform="rotate(288)"/>
    </g>
    <circle class="fhub" r="3.6"/>
    <text class="rpm" y="35" text-anchor="middle">\u2013</text>
  </g>
  <!-- the display's face: happy at a good COP, worried around 2.5, sweating below 2,
       asleep while the compressor stands still -->
  <g class="mood">
    <g class="mf m-happy-f"><circle cx="484" cy="96.5" r="1.7"/><circle cx="498" cy="96.5" r="1.7"/>
      <path d="M483.5 102.5q7.5 6 15 0"/></g>
    <g class="mf m-worry-f"><circle cx="484" cy="97" r="1.6"/><circle cx="498" cy="97" r="1.6"/>
      <path d="M481 93.6l4.4-1.1M501 93.6l-4.4-1.1M483.6 105q2.3-2 4.6 0t4.6 0t4.6 0"/></g>
    <g class="mf m-sweat-f"><circle cx="484" cy="97.4" r="1.6"/><circle cx="498" cy="97.4" r="1.6"/>
      <path d="M480.8 94.2l4.6-1.6M501.2 94.2l-4.6-1.6M484 107q7-5.5 14 0"/>
      <path class="sweat" d="M507.6 89.6q2.2 3.2 0 4.6q-2.2-1.4 0-4.6z"/></g>
    <g class="mf m-sleep-f"><path d="M482.2 97q1.8 1.5 3.6 0M496.2 97q1.8 1.5 3.6 0M489 104.4h4"/></g>
  </g>
  <!-- the alarm: a siren on top of the heat pump -->
  <g class="siren" data-k="alarm_aktiv"><title data-l="alarm"></title>
    <path class="beam bl" d="M392 10L330 0V22Z"/><path class="beam br" d="M392 10L454 0V22Z"/>
    <rect class="sbase" x="377" y="17" width="30" height="7" rx="2"/>
    <path class="sdome" d="M381 17.5a11 11 0 0 1 22 0z"/>
    <ellipse class="shine" cx="387.6" cy="11.4" rx="2" ry="3"/>
  </g>
  </g>
  <!-- hot water tank: charge flow runs while the heat pump makes hot water -->
  <path d="M330 116 H262" class="pipe sup" data-k="vv"><title data-l="vv"></title></path>
  <path d="M330 320 H262" class="pipe ret" data-k="vv"/>
  <path d="M330 116 H262" class="flow hw"/>
  <path d="M330 320 H262" class="flow hw back"/>
  <g class="tankx" data-k="vv">
    <rect class="foot" x="184" y="370" width="10" height="16" rx="2"/>
    <rect class="foot" x="238" y="370" width="10" height="16" rx="2"/>
    <rect class="outlet" x="211" y="60" width="10" height="18" rx="2"/>
    <rect class="valve" x="205" y="58" width="22" height="7" rx="2"/>
    <rect x="170" y="76" width="92" height="300" rx="22" class="tank"/>
    <rect x="182" y="90" width="12" height="260" rx="6" class="tankhi"/>
    <rect class="band" x="170" y="146" width="92" height="3"/>
    <rect class="band" x="170" y="304" width="92" height="3"/>
    <rect class="flange" x="258" y="107" width="8" height="18" rx="1.5"/>
    <rect class="flange" x="258" y="311" width="8" height="18" rx="1.5"/>
    <!-- a dial on the front whose needle shows the tank's temperature -->
    <g transform="translate(222,200)">
      <circle class="dial" r="13"/>
      <path class="tick" d="M-9.5 5.5l2.6-1.5M0-11v3M9.5 5.5l-2.6-1.5M-5.5-9.5l1.5 2.6M5.5-9.5l-1.5 2.6"/>
      <path class="needle" d="M0 0L0-9"/>
      <circle class="pin" r="1.8"/>
    </g>
    <rect class="plate" x="202" y="250" width="40" height="24" rx="2.5"/>
    <path class="plate-ln" d="M207 257h30M207 263h22M207 269h26"/>
  </g>
  <text x="296" y="96" text-anchor="middle" class="t v" data-k="vv_top">\u2013</text>
  <text x="296" y="364" text-anchor="middle" class="t v" data-k="vv_bund">\u2013</text>
  <!-- someone in the shower under the hot water's temperature; steam rises from
       the shower while the heat pump makes hot water -->
  <text x="88" y="156" text-anchor="middle" class="t v" data-k="vv">\u2013</text>
  <g class="shower" data-k="vv"><title data-l="vv"></title>
    <!-- the hot water from the top of the tank to the shower -->
    <path class="hose" d="M216 58V46Q216 36 206 36H144Q134 36 134 46V174"/>
    <path class="hose-flow" d="M216 58V46Q216 36 206 36H144Q134 36 134 46V174"/>
    <path class="riser" d="M134 334V174H96v6"/>
    <path class="head-sh" d="M80 188h32l-6-9h-20z"/>
    <rect class="tray" x="44" y="330" width="96" height="7" rx="2.5"/>
    <!-- a rubber duck on the tray: it bobs when zoomed in on -->
    <g class="duck"><g class="dbob">
      <ellipse class="dbody" cx="120.6" cy="327" rx="5.6" ry="3.2"/>
      <circle class="dbody" cx="124.2" cy="322.6" r="2.6"/>
      <path class="dbeak" d="M126.6 322.4l2.3.5-2.3.9z"/>
      <circle class="deye" cx="124.9" cy="322" r=".45"/>
      <path class="dwing" d="M117.6 326.2q2.4 1.8 4.8 0"/>
    </g></g>
    <g class="bather">
      <path class="skin leg" d="M76.5 298H88.2L87.4 312.5Q87.9 315.5 86.9 318.5L86 328H80.6L79.9 318.5Q78.4 315.5 78.7 312.5Z"/>
      <path class="skin leg" d="M101.5 298H89.8L90.6 312.5Q90.1 315.5 91.1 318.5L92 328H97.4L98.1 318.5Q99.6 315.5 99.3 312.5Z"/>
      <path class="skin leg" d="M86.2 326.6Q86.6 331.6 82.6 331.6H76.6Q74.4 331.6 75.2 329.6Q76.4 327.6 80.6 326.6Z"/>
      <path class="skin leg" d="M91.8 326.6Q91.4 331.6 95.4 331.6H101.4Q103.6 331.6 102.8 329.6Q101.6 327.6 97.4 326.6Z"/>
      <rect class="skin" x="76" y="282" width="26" height="22" rx="4"/>
      <rect class="skin" x="84.5" y="224" width="9" height="12" rx="3"/>
      <path class="skin leg" d="M84.5 230.5H93.5Q101.5 231 104.2 236.5Q105.6 240 104.4 246L102.2 256Q100.4 263 100.6 270L102.4 288H75.6L77.4 270Q77.6 263 75.8 256L73.6 246Q72.4 240 73.8 236.5Q76.5 231 84.5 230.5Z"/>
      <path class="body-ln" d="M80.5 251.5Q84.5 255 88.4 252.5M89.6 252.5Q93.5 255 97.5 251.5M85.5 262.5Q89 264 92.5 262.5"/>
      <circle class="navel" cx="89" cy="273" r=".9"/>
      ${mosaic(73, 280, 8, 6, 4)}
      <g class="arm al"><path d="M76.5 238L63 224L76 206"/></g>
      <g class="arm ar"><path d="M101.5 238L115 224L102 206"/></g>
      <g class="arm crossed">
        <path class="edge" d="M77 239L82 257L100 252"/><path d="M77 239L82 257L100 252"/>
        <path class="edge" d="M101 239L96 259L78 255"/><path d="M101 239L96 259L78 255"/></g>
      <g class="hd">
        <circle class="skin face-bg" cx="89" cy="218" r="11"/>
        <path class="face happy" d="M84.5 218.5q1.5-1.8 3 0M90.5 218.5q1.5-1.8 3 0"/>
        <path class="face happy hm" d="M85.5 223.5q3.5 3 7 0"/>
        <ellipse class="yawn" cx="89" cy="224.2" rx="2.2" ry="2.8"/>
        <path class="icicle" d="M88.1 221.2l.9 5.6.9-5.6z"/>
        <g class="mad">
          <path class="face" d="M83.5 214.5l4.5 2M94.5 214.5l-4.5 2M85.5 225q3.5-3 7 0"/>
          <circle class="eye" cx="86" cy="218.6" r="1.1"/><circle class="eye" cx="92" cy="218.6" r="1.1"/>
          <path class="vein" d="M101 199.5q1.8 1.8 0 3.6M104.6 199.5q-1.8 1.8 0 3.6M101 207q1.8-1.8 3.6 0M101 210.6q1.8-1.8 3.6 0" transform="translate(5 -3)"/>
        </g>
        <circle class="foam" cx="82" cy="207" r="4.5"/><circle class="foam" cx="89" cy="204" r="5.5"/>
        <circle class="foam f-off" cx="96" cy="207" r="4.5"/><circle class="foam f-off" cx="99" cy="200" r="2"/>
      </g>
    </g>
    <g class="drops">
      <path d="M84 192v6"/><path d="M90 192v6"/><path d="M96 192v6"/><path d="M102 192v6"/>
      <path d="M87 192v6"/><path d="M99 192v6"/><path d="M93 192v6"/><path d="M106 192v6"/>
    </g>
    <g class="steam">
      <path d="M66 236q-6-8 0-16t0-16"/><path d="M118 236q-6-8 0-16t0-16"/>
      <path d="M56 270q-6-8 0-16t0-16"/>
    </g>
    <!-- tap him five times and the curtain whips shut -->
    <g class="curtain">
      <path class="crail" d="M40 177H132"/>
      <path class="cloth" d="M40 178H132V326q-4 3 -8 0t-8 0t-8 0t-8 0t-8 0t-8 0t-8 0t-8 0t-8 0t-8 0t-8 0H40Z"/>
      <path class="cfold" d="M52 180V322M64 180V322M76 180V322M88 180V322M100 180V322M112 180V322M124 180V322"/>
      <text class="hey" x="86" y="236" text-anchor="middle">Hey!</text>
    </g>
  </g>
  <path d="M524 84 H648" class="pipe sup" data-k="varme_frem"><title data-l="frem"></title></path>
  <path d="M524 132 H648" class="pipe ret" data-k="varme_retur"><title data-l="retur"></title></path>
  <path d="M524 84 H648" class="flow heat"/>
  <path d="M524 132 H648" class="flow heat back"/>
  <text x="560" y="70" class="t v" data-k="varme_frem">\u2013</text>
  <text x="560" y="160" class="t v" data-k="varme_retur">\u2013</text>
  <g class="xfirework">
    ${firework(727, 214, 10, 14, "f1")}
    ${firework(706, 184, 17, 24, "f2")}
    ${firework(772, 178, 12, 18, "f3")}
  </g>
  <!-- a column radiator: sections on a top and bottom header, a thermostatic valve
       on the supply, a lockshield on the return and a bleed screw; the colour is
       the supply/return temperature (kGRad) -->
  <g class="radiator">
    <rect class="hdr" x="650" y="62" width="136" height="11" rx="3"/>
    <rect class="hdr" x="650" y="137" width="136" height="11" rx="3"/>
    ${radSections(652, 52, 10, 11, 13.4, 106)}
    <rect class="bleed" x="786" y="64" width="5" height="7" rx="1.2"/>
    <rect class="stub" x="640" y="78" width="12" height="12" rx="1.5"/>
    <rect class="stub" x="640" y="126" width="12" height="12" rx="1.5"/>
    <rect class="trv" x="637" y="58" width="12" height="20" rx="3"/>
    <path class="trv-rib" d="M639.5 62v12M643 62v12M646.5 62v12"/>
    <rect class="lock" x="642" y="117" width="8" height="9" rx="1.5"/>
  </g>
  <!-- a cat asleep on the radiator; it stalks off when the radiator goes cold -->
  <g class="cat"><g class="cbreathe">
    <path class="ctail" d="M779.6 50.4q8-1.6 4.4-9.2"/>
    <ellipse class="cfur" cx="769" cy="46.6" rx="12" ry="5.8"/>
    <path class="cstripe" d="M764 41.6q1.1 3 0 5.2M769 41.1q1.1 3 0 5.4M774 41.7q1.1 3 0 5"/>
    <path class="cfur" d="M752.9 43.4l-.7-4.6 3.4 2.6zM757.4 41.8l1.5-4.1 1.4 3.9z"/>
    <circle class="cfur" cx="756.5" cy="46" r="4.6"/>
    <path class="ceye" d="M753.6 46q1 .8 2 0M756.8 45.6q1 .8 2 0"/>
    <circle class="cnose" cx="753.7" cy="47.6" r=".55"/>
  </g></g>
  <rect x="648" y="304" width="140" height="124" class="gnd"/>
  <rect x="648" y="304" width="140" height="124" fill="url(#kGndSoil)"/>
  <rect x="648" y="304" width="140" height="124" fill="url(#kGndDeep)"/>
  <g class="stones">
    <ellipse cx="674" cy="360" rx="8" ry="4.4" transform="rotate(-12 674 360)"/>
    <ellipse cx="712" cy="372" rx="5.4" ry="3.2" transform="rotate(9 712 372)"/>
    <ellipse cx="742" cy="354" rx="6.4" ry="3.6" transform="rotate(-6 742 354)"/>
    <ellipse cx="690" cy="388" rx="4" ry="2.6"/>
    <ellipse cx="752" cy="384" rx="3.2" ry="2.2"/>
    <circle cx="700" cy="350" r="2"/><circle cx="728" cy="388" r="2.4"/>
  </g>
  <rect x="648" y="304" width="140" height="7" class="soil-top"/>
  <path class="xsnowcap" d="M648 318 V305 q34 -9 70 0 t70 0 V318 Z"/>
  <!-- a whole skeleton lying on its back in the soil, head to the left -->
  <g class="xskeleton" transform="translate(664,366) rotate(-90) scale(.92)">
    <path class="bn" d="M0 10V48"/>
    <path class="rib" d="M-1 17q-10 0-10 6M1 17q10 0 10 6M-1 23q-10 0-9.5 6M1 23q10 0 9.5 6
      M-1 29q-9 0-8.5 5.5M1 29q9 0 8.5 5.5M-1 35q-7 0-7 4.5M1 35q7 0 7 4.5"/>
    <path class="bn" d="M-11 13H11"/>
    <path class="bn" d="M-11 13L-15 31L-13 47M11 13L15 31L13 47"/>
    <path class="bn thin" d="M-15 31L-11 46.5M15 31L11 46.5"/>
    <circle class="jt" cx="-13" cy="49.5" r="2.3"/><circle class="jt" cx="13" cy="49.5" r="2.3"/>
    <path class="pelvis" d="M-9 47q9-4 18 0l-1.6 7.5q-3.4-2-7.4 0q-4-2-7.4 0Z"/>
    <path class="bn" d="M-5 54L-6.5 73L-6 91M5 54L6.5 73L6 91"/>
    <circle class="jt" cx="-6.5" cy="73" r="2"/><circle class="jt" cx="6.5" cy="73" r="2"/>
    <path class="bn" d="M-6 91l-4.5 2M6 91l4.5 2"/>
    <path class="skull" d="M0-9.5a8.6 8.6 0 0 1 8.6 8.6c0 3.2-1.6 5-3.6 6v3.4h-10v-3.4
      c-2-1-3.6-2.8-3.6-6a8.6 8.6 0 0 1 8.6-8.6Z"/>
    <circle class="socket" cx="-3.3" cy="-1.2" r="2.3"/>
    <circle class="socket" cx="3.3" cy="-1.2" r="2.3"/>
    <path class="socket" d="M0 2.2l-1.2 2.4h2.4Z"/>
    <path class="teeth" d="M-3 5.6v2.8M-1 5.6v2.8M1 5.6v2.8M3 5.6v2.8"/>
  </g>
  <!-- short shadows on a sunny day, cast away from the sun on the left -->
  <g class="sunshade">
    <ellipse cx="701" cy="305" rx="15" ry="2.6"/>
    <ellipse cx="764" cy="305" rx="28" ry="2.8"/>
  </g>
  <!-- a couple of trees on the ground above the loop -->
  <g class="trees">
    <g class="tree t1">
      <rect class="trunk" x="687" y="288" width="6" height="16" rx="2"/>
      <path class="leaf" d="M690 232 L705 268 H675 Z"/>
      <path class="leaf" d="M690 252 L712 298 H668 Z"/>
      <path class="xstar" d="M690 216l2.1 5.2 5.6 0-4.4 3.7 1.6 5.5-4.9-3.2-4.9 3.2 1.6-5.5-4.4-3.7 5.6 0z"/>
      <g class="xpumpkin">
        <rect class="pstem" x="688" y="215" width="4" height="10" rx="1.5"/>
        <ellipse class="pbody" cx="690" cy="230" rx="9.5" ry="7.5"/>
        <path class="peye" d="M684.6 228.6q1.9-2.6 3.8 0M691.6 228.6q1.9-2.6 3.8 0"/>
        <g class="pmouth"><path class="pface" d="M684 230.6H696Q695.6 235.6 690 235.6Q684.4 235.6 684 230.6Z"/>
          <path class="ptooth" d="M686.8 230.6h2.2v1.5h-2.2ZM691 230.6h2.2v1.5h-2.2Z"/></g>
      </g>
      <g class="xbauble">
        <circle class="b1" cx="681" cy="266" r="2.4"/>
        <circle class="b2" cx="699" cy="262" r="2.2"/>
        <circle class="b3" cx="688" cy="280" r="2.4"/>
        <circle class="b2" cx="703" cy="288" r="2.2"/>
        <circle class="b1" cx="676" cy="288" r="2.2"/>
        <circle class="b3" cx="694" cy="294" r="2"/>
      </g>
    </g>
    <g class="house">
      <rect class="chimney" x="756" y="236" width="10" height="22"/>
      <!-- Christmas: Santa stuck head first in the chimney, kicking -->
      <g class="xsanta">
        <g class="sleg sl1"><rect class="trouser" x="757.4" y="229.6" width="3" height="6.6"/>
          <rect class="cuff" x="757" y="228.2" width="3.8" height="1.6"/>
          <path class="boot" d="M760.4 228.4v-3q0-.6-.6-.6h-2.2q-1.6 0-2.4 1v2.6z"/></g>
        <g class="sleg sl2"><rect class="trouser" x="761.6" y="229.6" width="3" height="6.6"/>
          <rect class="cuff" x="761.2" y="228.2" width="3.8" height="1.6"/>
          <path class="boot" d="M761.6 228.4v-3q0-.6.6-.6h2.2q1.6 0 2.4 1v2.6z"/></g>
      </g>
      <rect class="wall" x="722" y="266" width="52" height="34"/>
      <path class="roof" d="M748 232 L784 266 H712 Z"/>
      <path class="eave" d="M712 266 H784"/>
      <path class="xroofsnow" d="M708 266 L748 226 L788 266 H780 L748 238 L716 266 Z"/>
      <g class="xicicle">
        <path d="M712 266l1.6 14 1.6-14z"/><path d="M716.5 266l1.4 9 1.4-9z"/>
        <path d="M721 266l1.3 5 1.3-5z"/><path d="M740 266l1.6 11 1.6-11z"/>
        <path d="M744.5 266l1.3 6 1.3-6z"/><path d="M749 266l1.7 13 1.7-13z"/>
        <path d="M754 266l1.3 7 1.3-7z"/><path d="M771 266l1.3 5 1.3-5z"/>
        <path d="M775.5 266l1.6 10 1.6-10z"/><path d="M780 266l1.5 14 1.5-14z"/>
      </g>
      <rect class="plinth" x="718" y="298" width="60" height="6" rx="1"/>
      <rect class="win" x="726" y="274" width="10" height="11"/>
      <g class="waver" clip-path="url(#kWinGlass)"><g class="who">
        <g class="hand"><path d="M731.4 282.4L729.3 278.2"/><circle cx="729.1" cy="277.7" r=".75"/></g>
        <g class="hand2"><path d="M735.2 282.4L736.6 278.2"/><circle cx="736.8" cy="277.7" r=".75"/></g>
        <path class="shirt" d="M730.9 285v-2.4a2.4 2.4 0 0 1 4.8 0V285Z"/>
        <path class="blanket" d="M730.2 285v-2.1a3.1 3.1 0 0 1 6.2 0V285Z"/>
        <circle class="head" cx="733.3" cy="278.4" r="1.45"/>
        <path class="hair" d="M731.85 278.2a1.45 1.45 0 0 1 2.9 0Z"/>
        <g class="hat"><path d="M731.6 278.4a1.7 1.7 0 0 1 3.4 0Z"/><rect class="band" x="731.5" y="277.9" width="3.6" height=".7"/>
          <circle class="pom" cx="733.3" cy="276.4" r=".55"/></g>
      </g></g>
      <path class="mullion" d="M731 274v11M726 279.5h10"/>
      <rect class="win" x="760" y="274" width="10" height="11"/>
      <g class="xghost" clip-path="url(#kWinGlass2)"><g class="gbob">
        <path class="gbody" d="M762.6 285v-6.2a2.4 2.4 0 0 1 4.8 0V285l-.8-.8-.8.8-.8-.8-.8.8-.8-.8z"/>
        <circle class="geye" cx="764.2" cy="278.8" r=".45"/><circle class="geye" cx="765.8" cy="278.8" r=".45"/>
        <ellipse class="geye" cx="765" cy="280.8" rx=".5" ry=".7"/></g></g>
      <path class="mullion" d="M765 274v11M760 279.5h10"/>
      <rect class="door" x="741" y="284" width="14" height="16" rx="1"/>
      <circle class="knob" cx="751.6" cy="292.4" r=".9"/>
      <!-- asleep after midnight -->
      <g class="zzz"><text x="721" y="271">z</text><text x="715" y="262">z</text><text x="709" y="252">z</text></g>
    </g>
  </g>
  <!-- a mole pops up now and then; in a scarf and earmuffs when the brine is below -3 -->
  <g class="mole">
    <g clip-path="url(#kMoleHole)"><g class="mup">
      <ellipse class="mfur" cx="668" cy="301" rx="5" ry="5.6"/>
      <ellipse class="mpaw" cx="663.2" cy="303.4" rx="1.9" ry="1.2"/>
      <ellipse class="mpaw" cx="672.8" cy="303.4" rx="1.9" ry="1.2"/>
      <circle class="mey" cx="666.2" cy="298.6" r=".5"/><circle class="mey" cx="669.8" cy="298.6" r=".5"/>
      <ellipse class="mnose" cx="668" cy="300.8" rx="1.4" ry="1"/>
      <g class="mwarm"><path class="mband" d="M663.4 299a4.6 4.6 0 0 1 9.2 0"/>
        <circle class="mmuff" cx="663.3" cy="299.4" r="1.6"/><circle class="mmuff" cx="672.7" cy="299.4" r="1.6"/>
        <rect class="mscarf" x="663.2" y="302.4" width="9.6" height="2" rx=".8"/>
        <path class="mscarf" d="M670.2 303.6l1.4 3.4 1.6-.6-1-3.2z"/></g>
    </g></g>
    <path class="mound" d="M658 304.6q10-9.4 20 0z"/>
  </g>
  <path d="M524 336 H756 a20 20 0 0 1 20 20 v20 a20 20 0 0 1 -20 20 H648" class="pipe bout" data-k="brine_retur"><title data-l="bud"></title></path>
  <path d="M524 396 H648" class="pipe bin" data-k="brine_frem"><title data-l="bin"></title></path>
  <path d="M524 336 H756 a20 20 0 0 1 20 20 v20 a20 20 0 0 1 -20 20 H648" class="flow brine"/>
  <path d="M524 396 H648" class="flow brine back"/>
  <!-- the weather in the garden (weather: open_meteo): rain, a thunderstorm, fog
       and leaves in the wind; snow uses the Christmas snow below -->
  <g class="wxscene" clip-path="url(#kGarden)">
    <g class="rain">${rainDrops(40)}</g>
    <g class="splash">${splashes()}</g>
    <path class="bolt" d="M716 166l-9 24h7l-11 28 3-17h-7l7-35z"/>
    <g class="leaves">
      <ellipse class="lf1" cx="640" cy="250" rx="2.6" ry="1.3"/>
      <ellipse class="lf2" cx="640" cy="226" rx="2.2" ry="1.1"/>
      <ellipse class="lf3" cx="640" cy="276" rx="2.4" ry="1.2"/>
    </g>
  </g>
  <!-- the lightning's flash lights up the sky around the bolt, fading out -->
  <circle class="lflash" cx="712" cy="200" r="120"/>
  <!-- fog: soft banks over the garden, outside its clip so the blur fades out -->
  <g class="fogs" filter="url(#kFogBlur)">
    <ellipse class="fog f1" cx="694" cy="262" rx="40" ry="11"/>
    <ellipse class="fog f2" cx="748" cy="282" rx="38" ry="10"/>
    <ellipse class="fog f3" cx="716" cy="238" rx="34" ry="8"/>
    <ellipse class="fog f4" cx="718" cy="296" rx="52" ry="8"/>
  </g>
  <g class="xsnow">
    <circle cx="654" cy="196" r="2"/><circle cx="672" cy="232" r="1.7"/>
    <circle cx="692" cy="182" r="2.2"/><circle cx="712" cy="248" r="1.8"/>
    <circle cx="730" cy="204" r="2"/><circle cx="750" cy="240" r="1.7"/>
    <circle cx="766" cy="190" r="2.1"/><circle cx="782" cy="228" r="1.8"/>
  </g>
  <text x="560" y="322" class="t v" data-k="brine_retur">\u2013</text>
  <text x="560" y="424" class="t v" data-k="brine_frem">\u2013</text>
</svg>`;

const CSS = `
ha-card{overflow:hidden}
.hd{display:flex;color:var(--primary-text-color);justify-content:space-between;align-items:baseline;gap:12px;
  padding:12px 16px 0;font-size:var(--ha-card-header-font-size,20px)}
.hd .st{font-size:14px;color:var(--secondary-text-color);cursor:pointer}
.kpi{display:grid;gap:6px;padding:8px 16px 0;
  grid-template-columns:1.3fr .8fr .85fr 1.25fr}
.kpi .rd{padding:6px 8px}
.kpi .rd .l{font-size:11px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.kpi .v{font-size:17px;line-height:1.3}
.kpi .v small{font-size:11px;color:var(--secondary-text-color);margin-left:2px}
svg{display:block;width:100%;padding:4px 8px 8px;box-sizing:border-box}
svg.dg{touch-action:pan-y}
/* old data: a grey drawing that stands still */
:host([stale]) svg.dg,:host([stale]) .kpi{filter:grayscale(1);opacity:.55}
:host([stale]) svg.dg *{animation-play-state:paused!important}
:host([stale]) .hd .st{color:var(--error-color)}
svg.dg.zoomed{cursor:grab;touch-action:none}
svg.dg.zoomed:active{cursor:grabbing}
.hd .hx{display:flex;align-items:center;gap:10px}
.hd .zr{display:inline-flex;align-items:center;justify-content:center;visibility:hidden;
  width:22px;height:22px;border:0;border-radius:50%;padding:0;margin:0;background:none;
  line-height:0;color:var(--secondary-text-color);cursor:pointer}
.hd .zr svg{display:block;width:15px;height:15px;padding:0}
.hd .zr.on{visibility:visible}
.hd .zr:hover{background:var(--secondary-background-color);color:var(--primary-text-color)}
.t{fill:var(--primary-text-color);font-size:22px;font-variant-numeric:tabular-nums}
.cap{font-size:16px;fill:var(--secondary-text-color)}
.want{fill:var(--primary-color)}
.wx .w{display:none}
.wx.k-moon .w-moon,.wx.k-sun .w-sun,.wx.k-partly .w-partly,
.wx.k-cloud .w-cloud,.wx.k-rain .w-rain,.wx.k-snow .w-snow{display:inline}
.w-moon path{fill:#8fa0b8}
:host([dark]) .w-moon path{fill:#d3dced}
.w-sun circle,.w-partly circle{fill:#f2b41c}
.w-sun .rays,.w-partly .rays{fill:none;stroke:#f2b41c;stroke-width:2;stroke-linecap:round}
.wx .cloud{fill:#9aa0a6}
:host([dark]) .wx .cloud{fill:#a9b0b8}
.w-rain .drops{fill:none;stroke:#5b9bd5;stroke-width:2;stroke-linecap:round}
.w-snow .flakes{fill:#9fc4e8}
[data-k]{cursor:pointer}
.cab rect{stroke:#8d929c;stroke-width:1}
.cab .gap{fill:#3b3e44;stroke:none}
.cab .scr{fill:#f7f7f2;stroke:#6b6f78}
.cab .logo{fill:#1f3f7a;stroke:none}
.spinner{display:none}
.spinner.on{display:inline}
.spinner .fring{fill:#2b2e34;stroke:#6b6f78;stroke-width:1.5}
.spinner .blade{fill:#b7bbc5}
.spinner .fhub{fill:#e6e8ec;stroke:#5d6169;stroke-width:1}
.spinner .rpm{font-size:12px;fill:#3b3e44;font-variant-numeric:tabular-nums}
/* the fan turns at a speed set from the compressor's rpm (--fan, seconds a turn) */
.spinner .fan.spin{animation:kfan var(--fan,1s) linear infinite}
@keyframes kfan{to{transform:rotate(360deg)}}
@media (prefers-reduced-motion: reduce){.spinner .fan.spin{animation:none}}
.tank{fill:url(#kGTank);stroke:#6b6f78;stroke-width:3}
.tankhi{fill:rgba(255,255,255,.3);stroke:none;pointer-events:none}
.tankx .foot{fill:#6b6f78}
.tankx .outlet{fill:#b7bbc5;stroke:#7d828c;stroke-width:1}
.tankx .valve{fill:#c9a24a;stroke:#8a6d2a;stroke-width:1}
.tankx .band{fill:rgba(0,0,0,.18);pointer-events:none}
.tankx .flange{fill:#b7bbc5;stroke:#7d828c;stroke-width:1}
.tankx .dial{fill:#f4f2ed;stroke:#6b6f78;stroke-width:2}
.tankx .tick{stroke:#6b6f78;stroke-width:1.4;stroke-linecap:round}
.tankx .needle{stroke:#d6402b;stroke-width:2;stroke-linecap:round;transition:transform .6s}
.tankx .pin{fill:#3b3e44}
.tankx .plate{fill:rgba(255,255,255,.75);stroke:rgba(0,0,0,.25);stroke-width:1}
.tankx .plate-ln{stroke:rgba(0,0,0,.3);stroke-width:1.6}
/* the shower: the bather scrubs, the water falls, and steam rises while the heat
 * pump makes hot water */
.shower .riser{fill:none;stroke:#9aa0a6;stroke-width:4;stroke-linejoin:round}
.shower .hose{fill:none;stroke:#d6402b;stroke-width:4.5;stroke-linecap:round}
.shower .hose-flow{fill:none;stroke:rgba(255,255,255,.75);stroke-width:1.6;
  stroke-linecap:round;stroke-dasharray:4 10;animation:khose .7s linear infinite}
@keyframes khose{to{stroke-dashoffset:-14}}
.shower.empty .hose-flow{display:none}
.shower .head-sh{fill:#b7bbc5;stroke:#7d828c;stroke-width:1}
.shower .tray{fill:#c9ccd4}
.shower .skin{fill:#f1c7a0}
.shower .leg{stroke:#d9a77e;stroke-width:.9;stroke-linejoin:round}
.shower .body-ln{fill:none;stroke:#d9a77e;stroke-width:.9;stroke-linecap:round}
.shower .navel{fill:#c98f6a}
.shower .face{fill:none;stroke:#6b4a35;stroke-width:1.3;stroke-linecap:round}
/* zoom in on the bather and he gets cross: brows down, a frown, a red face, an
 * anger mark, arms folded and a little shaking */
.shower .mad,.shower .crossed{display:none}
.shower.empty .bather,.shower.empty .drops{display:none}
.shower .eye{fill:#6b4a35}
.shower .arm path.edge{stroke:#c98f6a;stroke-width:8}
.shower .vein{fill:none;stroke:#e0302a;stroke-width:1.6;stroke-linecap:round}
.dg.near-bath .shower .mad,.dg.near-bath .shower .crossed{display:inline}
.dg.near-bath .shower .happy,.dg.near-bath .shower .al,.dg.near-bath .shower .ar{display:none}
.dg.near-bath .shower .face-bg{fill:#f19a84}
.dg.near-bath .shower .bather{animation:kfume .18s linear infinite alternate}
@keyframes kfume{from{transform:translateX(-.8px)}to{transform:translateX(.8px)}}
.shower .foam{fill:#fbfbfb;stroke:#dfe3ea;stroke-width:.8}
.shower .arm path{fill:none;stroke:#f1c7a0;stroke-width:6;stroke-linecap:round;stroke-linejoin:round}
.shower .al{transform-origin:76.5px 238px;animation:kscrubl .55s ease-in-out infinite alternate}
.shower .ar{transform-origin:101.5px 238px;animation:kscrubr .55s ease-in-out infinite alternate-reverse}
.shower .hd{transform-box:fill-box;transform-origin:50% 100%;animation:kbob 1.1s ease-in-out infinite alternate}
@keyframes kscrubl{from{transform:rotate(-7deg)}to{transform:rotate(6deg)}}
@keyframes kscrubr{from{transform:rotate(7deg)}to{transform:rotate(-6deg)}}
@keyframes kbob{from{transform:rotate(-3deg)}to{transform:rotate(3deg)}}
.shower .drops path{stroke:#8cc4f0;stroke-width:1.6;stroke-linecap:round;opacity:0;
  animation:kshower .9s linear infinite}
.shower .drops path:nth-child(2){animation-delay:-.45s}
.shower .drops path:nth-child(3){animation-delay:-.2s}
.shower .drops path:nth-child(4){animation-delay:-.65s}
.shower .drops path:nth-child(5){animation-delay:-.75s}
.shower .drops path:nth-child(6){animation-delay:-.3s}
.shower .drops path:nth-child(7){animation-delay:-.55s}
.shower .drops path:nth-child(8){animation-delay:-.1s}
@keyframes kshower{0%{transform:translateY(0);opacity:0}10%{opacity:.9}
  85%{opacity:.9}100%{transform:translateY(134px);opacity:0}}
.shower .steam path{fill:none;stroke:var(--secondary-text-color);stroke-width:2;
  stroke-linecap:round;opacity:0}
.shower:is(.hot,.toasty) .steam path{animation:ksteam 2.4s ease-out infinite}
.shower:is(.hot,.toasty) .steam path:nth-child(2){animation-delay:-.8s}
.shower:is(.hot,.toasty) .steam path:nth-child(3){animation-delay:-1.6s}
@keyframes ksteam{0%{transform:translateY(8px);opacity:0}30%{opacity:.6}
  100%{transform:translateY(-22px);opacity:0}}
@media (prefers-reduced-motion: reduce){
  .dg.near-bath .shower .bather{animation:none}
  .shower .hose-flow{animation:none}
  .shower .al,.shower .ar,.shower .hd,.shower .drops path,.shower:is(.hot,.toasty) .steam path{animation:none}
  .shower .drops path{opacity:.8}
  .shower:is(.hot,.toasty) .steam path{opacity:.5}}
.pipe{fill:none;stroke-width:9}
.sup{stroke:#d6402b}.ret{stroke:#2a56d6}.bout{stroke:#3d3fc4}.bin{stroke:#4aa3df}
/* moving highlight on the active circuit instead of a spinning wheel */
.flow{fill:none;stroke:rgba(255,255,255,.85);stroke-width:3.5;stroke-linecap:round;
  stroke-dasharray:7 18;display:none;pointer-events:none}
.flow.on{display:inline;animation:kflow 1s linear infinite}
.flow.back{animation-direction:reverse}
@keyframes kflow{to{stroke-dashoffset:-25}}
/* the brine and heating pipes always flow, as fast as their pump runs (--flow-t) */
.flow.brine.on,.flow.heat.on{animation-duration:var(--flow-t,1s)}
.flow.still{animation-play-state:paused}
@media (prefers-reduced-motion: reduce){.flow.on{animation:none}}
.radiator .rad,.radiator .hdr{fill:url(#kGRad);stroke:#5d6169;stroke-width:1.4}
.radiator .fin{fill:rgba(255,255,255,.32)}
.radiator .stub,.radiator .lock,.radiator .bleed{fill:#b7bbc5;stroke:#7d828c;stroke-width:1}
.radiator .trv{fill:#eef0f4;stroke:#9aa0a6;stroke-width:1}
.radiator .trv-rib{stroke:#c3c7cf;stroke-width:1.2;stroke-linecap:round}
.gnd{fill:#c9a184}
:host([dark]) .gnd{fill:#6e5443}
.soil-a{fill:rgba(90,62,40,.32)}
.soil-b{fill:rgba(255,246,230,.22)}
:host([dark]) .soil-a{fill:rgba(28,16,8,.42)}
:host([dark]) .soil-b{fill:rgba(232,208,170,.10)}
.stones ellipse,.stones circle{fill:rgba(122,96,70,.55);stroke:rgba(58,38,22,.3);stroke-width:.8}
:host([dark]) .stones ellipse,:host([dark]) .stones circle{fill:rgba(186,164,136,.26);stroke:rgba(0,0,0,.4)}
.soil-top{fill:rgba(78,54,34,.28)}
:host([dark]) .soil-top{fill:rgba(18,10,4,.35)}
.supply{display:none}
.supply.on{display:inline}
.supply .watt{font-size:17px}
/* the transformer lights up with the power: --glow 0 at 0 W to 1 at 2 kW */
.supply .halo{fill:url(#kTrafoGlow);opacity:var(--glow,0);transition:opacity .8s;pointer-events:none}
.supply .drum-lit{fill:#ffd25a;opacity:calc(var(--glow,0) * .85);transition:opacity .8s;
  pointer-events:none}
.pole,.arm{fill:#8d929c}
.drum{fill:#a9b0b8;stroke:#5a6067;stroke-width:1.2}
.drum-line{stroke:#5a6067;stroke-width:1;fill:none}
.cable{fill:none;stroke:#767c85;stroke-width:3.2;stroke-linecap:round}
.cable-flow{fill:none;stroke:rgba(255,255,255,.92);stroke-width:1.6;stroke-dasharray:5 9;display:none}
.supply.flowing .cable-flow{display:inline;animation:kcable .55s linear infinite}
@keyframes kcable{to{stroke-dashoffset:-14}}
@media (prefers-reduced-motion: reduce){.supply.flowing .cable-flow{animation:none}}
.tree{transform-box:fill-box;transform-origin:50% 100%;
  animation:ksway var(--sway-t,3s) ease-in-out infinite alternate}
@keyframes ksway{from{transform:rotate(calc(-1 * var(--sway-a,4.5deg)))}
  to{transform:rotate(var(--sway-a,4.5deg))}}
@media (prefers-reduced-motion: reduce){.tree{animation:none}}
.trunk{fill:#6b5340}
.leaf{fill:#4c7a52}
.house .wall{fill:#e0dacd}
.house .roof{fill:#b24b3f}
.house .eave{stroke:#8f3a30;stroke-width:2.5}
.house .chimney{fill:#a85548}
.house .plinth{fill:#8a7a66}
.house .door{fill:#6b5340}
.house .knob{fill:#e6e0d2}
.house .win{fill:#5f9fd6;stroke:#f4f2ed;stroke-width:1.4}
.house .mullion{stroke:#f4f2ed;stroke-width:1.2}
/* someone waves from the left window, only once it is zoomed in on */
.house .waver{opacity:0;transition:opacity .3s;pointer-events:none}
.dg.near-win .house .waver{opacity:1}
.waver .shirt{fill:#c0392b}
.waver .head{fill:#f1c7a0}
.waver .hair{fill:#5a3b26}
.waver .hand path{fill:none;stroke:#f1c7a0;stroke-width:1.15;stroke-linecap:round}
.waver .hand circle{fill:#f1c7a0}
.waver .hand{
  transform-origin:731.4px 282.4px;animation:kwave 1.1s ease-in-out infinite}
@keyframes kwave{0%,100%{transform:rotate(-18deg)}50%{transform:rotate(14deg)}}
@media (prefers-reduced-motion: reduce){.waver .hand{animation:none}.house .waver{transition:none}}
:host([dark]) .house .wall{fill:#d6cfc0}
.xstar,.xbauble,.xsnowcap,.xroofsnow,.xsnow,.xicicle,
.xpumpkin,.xskeleton,.xfirework{display:none}
:host([xmas]) .xstar,:host([xmas]) .xbauble,:host([xmas]) .xsnowcap,
:host([xmas]) .xroofsnow,:host([xmas]) .xsnow,:host([xmas]) .xicicle,
:host([halloween]) .xpumpkin,:host([halloween]) .xskeleton,
:host([newyear]) .xfirework{display:inline}
.xpumpkin .pbody{fill:#e8802b}
.xpumpkin .pstem{fill:#4f7a3a}
.xpumpkin .pface{fill:#3a2410}
.xpumpkin .peye{fill:none;stroke:#3a2410;stroke-width:1.5;stroke-linecap:round}
.xpumpkin .ptooth{fill:#e8802b}
/* the pumpkin laughs: it bounces and its mouth opens wider, in fits */
.xpumpkin{transform-box:fill-box;transform-origin:50% 100%;animation:klaugh 1.6s ease-in-out infinite}
.xpumpkin .pmouth{transform-box:fill-box;transform-origin:50% 0;animation:kguffaw 1.6s ease-in-out infinite}
@keyframes klaugh{0%,48%,100%{transform:none}8%,24%,40%{transform:translateY(-1.6px) rotate(-5deg)}
  16%,32%{transform:translateY(-.4px) rotate(4deg)}}
@keyframes kguffaw{0%,48%,100%{transform:scaleY(.78)}8%,24%,40%{transform:scaleY(1.08)}16%,32%{transform:scaleY(.86)}}
@media (prefers-reduced-motion: reduce){.xpumpkin,.xpumpkin .pmouth{animation:none}}
.xskeleton .bn,.xskeleton .rib{fill:none;stroke:#e9e4d5;stroke-width:2.8;stroke-linecap:round;stroke-linejoin:round}
.xskeleton .rib{stroke-width:2.1}
.xskeleton .bn.thin{stroke-width:1.8}
.xskeleton .jt,.xskeleton .pelvis{fill:#e9e4d5}
.xskeleton .skull{fill:#efeade;stroke:#b9b3a3;stroke-width:.8}
.xskeleton .socket{fill:#2a2a2d}
.xskeleton .teeth{stroke:#8d8677;stroke-width:.8;fill:none}
/* each shell: the rocket climbs (0-22%), a flash, then the burst spreads fast,
 * slows, droops under gravity and fades while the glitter twinkles out */
.xfirework .fw *{animation-duration:3.3s;animation-iteration-count:infinite}
.xfirework .f2 *{animation-delay:-1.1s}
.xfirework .f3 *{animation-delay:-2.2s}
.xfirework .rocket{fill:none;stroke:#ffe9b0;stroke-width:1.4;stroke-linecap:round;opacity:0;
  animation-name:krocket;animation-timing-function:cubic-bezier(.3,.6,.5,1)}
.xfirework .flash{fill:#fff8e0;opacity:0;transform-box:fill-box;transform-origin:50% 50%;
  animation-name:kflash}
.xfirework .burst{opacity:0;animation-name:kburst}
.xfirework .streak{fill:none;stroke-width:1.3;stroke-linecap:round}
.xfirework .glitter circle{fill:#fff6da}
.xfirework .glitter{animation-name:ktwinkle;animation-timing-function:steps(1)}
@keyframes krocket{0%{transform:translateY(58px);opacity:0}3%{opacity:1}
  21%{transform:translateY(0);opacity:1}23%,100%{transform:translateY(0);opacity:0}}
@keyframes kflash{0%,21%{opacity:0;transform:scale(.3)}24%{opacity:.95;transform:scale(1)}
  32%,100%{opacity:0;transform:scale(1.6)}}
@keyframes kburst{0%,21%{opacity:0;transform:scale(.15)}
  23%{opacity:1;transform:scale(.3)}
  42%{opacity:1;transform:translateY(1px) scale(.9)}
  70%{opacity:.85;transform:translateY(4px) scale(1.02)}
  92%,100%{opacity:0;transform:translateY(9px) scale(1.08)}}
@keyframes ktwinkle{0%,40%{opacity:1}52%{opacity:.2}58%{opacity:1}66%{opacity:.15}
  72%{opacity:1}80%{opacity:.25}86%,100%{opacity:1}}
:host([halloween]) .house .win{fill:#f0a03a;stroke:#b9762a}
.xicicle path{fill:#a9d3ef;stroke:#dcf0fd;stroke-width:.8}
.xstar{fill:#f2b41c}
.xbauble .b1{fill:#d6402b}
.xbauble .b2{fill:#f0b429}
.xbauble .b3{fill:#4a90d9}
.xbauble circle{animation:kblink 2.6s ease-in-out infinite}
.xbauble circle:nth-child(2){animation-delay:-.45s}
.xbauble circle:nth-child(3){animation-delay:-.9s}
.xbauble circle:nth-child(4){animation-delay:-1.35s}
.xbauble circle:nth-child(5){animation-delay:-1.8s}
.xbauble circle:nth-child(6){animation-delay:-2.25s}
@keyframes kblink{0%,100%{opacity:.25}50%{opacity:1}}
.xsnowcap{fill:#eef4fb}
/* the weather in the garden: the svg carries wx-<kind> and the wind as --sway-a,
 * --sway-t (the fir) and --slant (rain and snow) */
.wxscene>*{display:none}
.wxscene .rain path{stroke:#9ccaf0;stroke-width:1.4;stroke-linecap:round;opacity:0;
  animation:krain var(--rain-t,.7s) linear infinite;
  animation-delay:calc(var(--d) * -1 * var(--rain-t,.7s))}
.wxscene .rain{transform:skewX(calc(-1 * var(--slant,0deg)));transform-origin:0 304px}
@keyframes krain{0%{transform:translateY(0);opacity:0}8%{opacity:.85}
  92%{opacity:.85}100%{transform:translateY(156px);opacity:0}}
.dg.wx-drizzle .rain,.dg.wx-rain .rain,.dg.wx-heavy .rain,.dg.wx-thunder .rain{display:inline}
.dg.wx-drizzle .rain{--rain-t:1.1s}
.dg.wx-drizzle .rain path{stroke-width:.9}
.dg.wx-drizzle .rain path:nth-child(2n){display:none}
.dg.wx-heavy .rain,.dg.wx-thunder .rain{--rain-t:.48s}
.dg.wx-heavy .rain path,.dg.wx-thunder .rain path{stroke-width:1.7}
.wxscene .splash path{fill:none;stroke:#9ccaf0;stroke-width:1.1;stroke-linecap:round;opacity:0;
  transform-box:fill-box;transform-origin:50% 100%;animation:ksplash .8s ease-out infinite;
  animation-delay:calc(var(--d) * -.8s)}
@keyframes ksplash{0%{transform:scale(.3);opacity:0}30%{opacity:.8}100%{transform:scale(1.4);opacity:0}}
.dg.wx-rain .splash,.dg.wx-heavy .splash,.dg.wx-thunder .splash{display:inline}
.wxscene .bolt{fill:#fff3b0;stroke:#f2d45c;stroke-width:1;opacity:0;animation:kbolt 6s linear infinite}
.lflash{display:none;fill:url(#kFlash);opacity:0;pointer-events:none;
  animation:kbolt 6s linear infinite}
.dg.wx-thunder .bolt,.dg.wx-thunder .lflash{display:inline}
@keyframes kbolt{0%,86%{opacity:0}87%{opacity:var(--peak,1)}88.5%{opacity:0}
  90%{opacity:var(--peak,1)}93%,100%{opacity:0}}
.fogs .fog{fill:#d5d9df;opacity:.55;animation:kfog 9s ease-in-out infinite alternate}
:host([dark]) .fogs .fog{fill:#aab0b8;opacity:.5}
.fogs .fog.f2{animation-duration:12s;animation-direction:alternate-reverse}
.fogs .fog.f3{animation-duration:7s;opacity:.4}
.fogs .fog.f4{animation-duration:14s;animation-direction:alternate-reverse}
@keyframes kfog{from{transform:translateX(-16px)}to{transform:translateX(16px)}}
.fogs{display:none;pointer-events:none}
.dg.wx-fog .fogs{display:inline}
.wxscene .leaves ellipse{fill:#7a9a3a;opacity:0;transform-box:fill-box;transform-origin:50% 50%;
  animation:kleaf 2.4s linear infinite}
.wxscene .leaves .lf2{fill:#b7862e;animation-delay:-.8s}
.wxscene .leaves .lf3{fill:#9a6a2a;animation-delay:-1.6s}
@keyframes kleaf{0%{transform:translate(0,0) rotate(0);opacity:0}10%{opacity:.95}
  50%{transform:translate(80px,-12px) rotate(320deg)}90%{opacity:.95}
  100%{transform:translate(165px,6px) rotate(640deg);opacity:0}}
.dg.wx-windy .leaves{display:inline}
/* a sunny day: rays from the sun, a warm glow and short shadows; weaker when it
 * is partly cloudy */
.sunfx,.sunfx>*{display:none;pointer-events:none}
.sunfx .sunglow{fill:url(#kSunGlow)}
.sunfx .sunrays path{fill:url(#kSunRay)}
.sunfx .sunrays{transform-origin:610px 226px;animation:krays 9s ease-in-out infinite alternate}
.sunfx .sunrays path:nth-child(2n){animation:kray 3.4s ease-in-out infinite alternate}
.sunfx .sunrays path:nth-child(3n){animation:kray 4.6s ease-in-out infinite alternate-reverse}
@keyframes krays{from{transform:rotate(-3deg)}to{transform:rotate(3deg)}}
@keyframes kray{from{opacity:.45}to{opacity:1}}
.dg.wx-sunny .sunfx,.dg.wx-partly .sunfx,.dg.wx-sunny .sunglow,.dg.wx-sunny .sunrays,
.dg.wx-partly .sunglow{display:inline}
.dg.wx-partly .sunglow{opacity:.4}
.sunshade{display:none;fill:rgba(40,25,10,.28);pointer-events:none}
.dg.wx-sunny .sunshade{display:inline}
.dg.wx-snow .xsnow,.dg.wx-snow .xsnowcap,.dg.wx-snow .xroofsnow{display:inline}
.dg.wx-snow .xsnow{transform:skewX(calc(-1 * var(--slant,0deg)));transform-origin:0 304px}
.xroofsnow{fill:#f4f7fc}
:host([xmas]) .house .win{fill:#f2b41c;stroke:#c98f14}
.xsnow circle{fill:#eef3fb;opacity:0;animation:kxfall 7s linear infinite}
.xsnow circle:nth-child(2){animation-delay:-.9s}
.xsnow circle:nth-child(3){animation-delay:-1.8s}
.xsnow circle:nth-child(4){animation-delay:-2.7s}
.xsnow circle:nth-child(5){animation-delay:-3.6s}
.xsnow circle:nth-child(6){animation-delay:-4.5s}
.xsnow circle:nth-child(7){animation-delay:-5.4s}
.xsnow circle:nth-child(8){animation-delay:-6.3s}
@keyframes kxfall{0%{transform:translateY(-16px);opacity:0}
  12%{opacity:.9}80%{opacity:.9}100%{transform:translateY(48px);opacity:0}}
/* ---- the jokes -------------------------------------------------------------------- */
/* the moon has a face, and winks when tapped */
.w-moon .meye{fill:#5a6478;transform-box:fill-box;transform-origin:50% 50%;transition:transform .12s}
.w-moon .mmouth{fill:none;stroke:#5a6478;stroke-width:.7;stroke-linecap:round}
.wx.wink .meye{transform:scaleY(.15)}
/* the bird on the cable */
.bird{transform-box:fill-box;transform-origin:50% 50%;transition:transform 1.6s ease-in,opacity 1.6s ease-in}
.supply.hi .bird{transform:translate(80px,-100px) rotate(-12deg);opacity:0}
.bird .bbody,.bird .bhead,.bird .btail{fill:#8a6a4a}
.bird .bbelly{fill:#e6d3b8}.bird .bwing{fill:#6b4f36}
.bird .bbeak{fill:#e0a43a}.bird .beye{fill:#1d1d1f}.bird .beyew{fill:#fff}
.bird .blegs{stroke:#c98f6a;stroke-width:.6;stroke-linecap:round}
.bird .bspike{fill:none;stroke:#6b4f36;stroke-width:.6;stroke-linecap:round}
.bird .bshock{display:none}
.dg.near-bird .bird .bshock{display:inline}
.supply.hi .bwing{transform-box:fill-box;transform-origin:50% 50%;animation:kflap .12s linear infinite alternate}
@keyframes kflap{from{transform:scaleY(1)}to{transform:scaleY(-1.4)}}
/* the heat pump shakes above 2000 rpm */
.dg.hard .hpbody{animation:kshake .09s linear infinite alternate}
@keyframes kshake{from{transform:translate(-.6px,.3px)}to{transform:translate(.6px,-.3px)}}
/* and its fan blows the foam off the bather's head */
.dg.hard .shower .f-off{animation:kfoamoff 1.6s ease-out infinite}
.dg.hard .shower .f-off:last-child{animation-delay:-.7s}
@keyframes kfoamoff{0%{transform:translate(0,0);opacity:1}70%{opacity:.8}
  100%{transform:translate(-44px,-26px);opacity:0}}
/* the display's face */
.mood .mf{display:none;fill:#3b3e44;stroke:none}
.mood .mf path{fill:none;stroke:#3b3e44;stroke-width:1.5;stroke-linecap:round}
.mood.m-happy .m-happy-f,.mood.m-worry .m-worry-f,.mood.m-sweat .m-sweat-f,
.mood.m-sleep .m-sleep-f{display:inline}
.mood .mf .sweat{fill:#5aa0e6;stroke:none;animation:kdrop 1.4s ease-in infinite}
@keyframes kdrop{0%{transform:translateY(0);opacity:0}15%{opacity:1}100%{transform:translateY(9px);opacity:0}}
/* the siren for an active alarm */
.siren{display:none}
.dg.alarm .siren{display:inline}
.siren .sbase{fill:#3b3e44}.siren .sdome{fill:#e0302a;animation:kblink .5s steps(1) infinite}
.siren .shine{fill:rgba(255,255,255,.7)}
.siren .beam{fill:rgba(255,64,48,.35);opacity:0;animation:kbeam .8s steps(1) infinite}
.siren .br{animation-delay:-.4s}
@keyframes kbeam{0%{opacity:1}50%,100%{opacity:0}}
/* the window person: waves both arms for an alarm, a hat in the cold, a blanket
 * when the house wants a lot of heat, and asleep after midnight */
.waver .hand2,.waver .hat,.waver .blanket{display:none}
.waver .blanket{fill:#3d7fc4;stroke:#2a5d94;stroke-width:.3}
.waver .hat path{fill:#d6402b}.waver .hat .band{fill:#a8301f}.waver .hat .pom{fill:#fbfbfb}
.dg.ude-cold .waver .hat,.dg.demand-hi .waver .blanket{display:inline}
.dg.night .house .waver{opacity:0}
.dg.alarm .house .waver{opacity:1}
.dg.alarm .waver .who{transform:translateX(-2px)}
.dg.alarm .waver .hand2{display:inline}
.waver .hand2 path{fill:none;stroke:#f1c7a0;stroke-width:1.15;stroke-linecap:round}
.waver .hand2 circle{fill:#f1c7a0}
.dg.alarm .waver .hand{animation-duration:.3s}
.waver .hand2{transform-origin:735.2px 282.4px;animation:kwave2 .3s ease-in-out infinite}
@keyframes kwave2{0%,100%{transform:rotate(18deg)}50%{transform:rotate(-14deg)}}
.zzz{display:none;pointer-events:none}
.dg.night .zzz{display:inline}
.zzz text{font-size:7px;font-weight:700;fill:#f4f2ed;stroke:#3b3e44;stroke-width:.4;paint-order:stroke;
  opacity:0;animation:kzzz 3s ease-out infinite}
.zzz text:nth-child(2){font-size:8.5px;animation-delay:-1s}
.zzz text:nth-child(3){font-size:10px;animation-delay:-2s}
@keyframes kzzz{0%{transform:translate(0,4px);opacity:0}30%{opacity:1}100%{transform:translate(-4px,-6px);opacity:0}}
.dg.night .house .win{fill:#2b2f3a}
/* the bather: shivers and goes blue below 38 degrees, pink and steaming from 48 */
.shower .icicle,.shower .yawn{display:none}
.shower .icicle{fill:#cfe8fb;stroke:#8cc4f0;stroke-width:.3}
.shower.cold .bather{filter:hue-rotate(190deg) saturate(.55) brightness(1.04)}
.shower.cold .icicle{display:inline}
.dg:not(.near-bath) .shower.cold .bather{animation:kshiver .08s linear infinite alternate}
@keyframes kshiver{from{transform:translateX(-.7px)}to{transform:translateX(.7px)}}
.shower.toasty .bather{filter:saturate(1.6) hue-rotate(-12deg)}
/* yawning at night */
.dg.night .shower .hm{display:none}
.shower .yawn{fill:#6b4a35;transform-box:fill-box;transform-origin:50% 0;animation:kyawn 5s ease-in-out infinite}
.dg.night .shower .yawn{display:inline}
.dg.near-bath .shower .yawn{display:none}
@keyframes kyawn{0%,40%,100%{transform:scaleY(.15)}55%,80%{transform:scaleY(1)}}
/* the rubber duck */
.duck .dbody{fill:#f2c81c}.duck .dbeak{fill:#e8802b}.duck .deye{fill:#1d1d1f}
.duck .dwing{fill:none;stroke:#c99d10;stroke-width:.8;stroke-linecap:round}
.duck .dbob{transform-box:fill-box;transform-origin:50% 100%}
.dg.near-duck .duck .dbob{animation:kduck 1.3s ease-in-out infinite}
@keyframes kduck{0%,100%{transform:rotate(-9deg)}50%{transform:rotate(9deg) translateY(-1px)}}
/* the shower curtain */
.curtain{transform:scaleX(0);transform-origin:40px 0;transition:transform .2s ease-out;pointer-events:none}
.shower.curtain-on .curtain{transform:scaleX(1)}
.curtain .crail{stroke:#9aa0a6;stroke-width:2;stroke-linecap:round}
.curtain .cloth{fill:#8cc4f0;stroke:#5aa0e6;stroke-width:1}
.curtain .cfold{fill:none;stroke:rgba(0,0,0,.12);stroke-width:1.4}
.curtain .hey{font-size:20px;font-weight:700;fill:#d6402b;opacity:0;transition:opacity .15s .2s}
.shower.curtain-on .hey{opacity:1}
/* the cat on the radiator */
.cat{transition:transform 2.6s ease-in,opacity 2.6s ease-in}
.cat.away{transform:translateX(70px);opacity:0}
.cat .cfur{fill:#e08a3c}.cat .ctail{fill:none;stroke:#e08a3c;stroke-width:2.6;stroke-linecap:round}
.cat .cstripe{fill:none;stroke:#b8652a;stroke-width:1.1;stroke-linecap:round}
.cat .ceye{fill:none;stroke:#5a3b26;stroke-width:.7;stroke-linecap:round}
.cat .cnose{fill:#e89a9a}
.cat .cbreathe{transform-box:fill-box;transform-origin:50% 100%;animation:kbreathe 3.2s ease-in-out infinite}
@keyframes kbreathe{0%,100%{transform:scaleY(1)}50%{transform:scaleY(1.06)}}
/* the mole */
.mole .mfur{fill:#4a4a52}.mole .mpaw,.mole .mnose{fill:#f2a5a5}.mole .mey{fill:#121214}
.mole .mound{fill:#a5795b}
:host([dark]) .mole .mound{fill:#5d4636}
.mole .mwarm{display:none}
.mole.cold .mwarm{display:inline}
.mole .mband{fill:none;stroke:#d6402b;stroke-width:1}
.mole .mmuff{fill:#d6402b}.mole .mscarf{fill:#3d7fc4}
.mole .mup{transform-box:fill-box;transform-origin:50% 100%;transform:translateY(12px);animation:kmole 11s ease-in-out infinite}
@keyframes kmole{0%,55%{transform:translateY(12px)}60%,82%{transform:translateY(-3.5px)}
  68%{transform:translateY(-3.5px) rotate(-6deg)}74%{transform:translateY(-3.5px) rotate(6deg)}88%,100%{transform:translateY(12px)}}
/* Santa and the ghost */
.xsanta,.xghost{display:none}
:host([xmas]) .xsanta,:host([halloween]) .xghost{display:inline}
.xsanta .trouser{fill:#d6402b}.xsanta .cuff{fill:#fbfbfb}.xsanta .boot{fill:#1d1d1f;stroke:#8d929c;stroke-width:.5}
.xsanta .sl1{transform-origin:758.9px 236px;animation:kkick .45s ease-in-out infinite alternate}
.xsanta .sl2{transform-origin:763.1px 236px;animation:kkick .45s ease-in-out infinite alternate-reverse}
@keyframes kkick{from{transform:rotate(-14deg)}to{transform:rotate(12deg)}}
.xghost .gbody{fill:#fbfbfb;opacity:.92}.xghost .geye{fill:#2a2a2d}
.xghost .gbob{animation:kghost 2.2s ease-in-out infinite alternate}
@keyframes kghost{from{transform:translateY(1px)}to{transform:translateY(-1.2px)}}
/* 1 April: everything flows backwards and the fan turns the wrong way */
.dg.april .flow.on{animation-direction:reverse}
.dg.april .flow.on.back{animation-direction:normal}
.dg.april .spinner .fan.spin,.dg.april .hose-flow,.dg.april .cable-flow{animation-direction:reverse}
@media (prefers-reduced-motion: reduce){
  .dg.hard .hpbody,.dg.hard .shower .f-off,.mood .mf .sweat,.siren .sdome,.siren .beam,
  .zzz text,.dg:not(.near-bath) .shower.cold .bather,.shower .yawn,.dg.near-duck .duck .dbob,
  .cat .cbreathe,.mole .mup,.xsanta .sl1,.xsanta .sl2,.xghost .gbob,.waver .hand2,
  .supply.hi .bwing{animation:none}
  .siren .bl,.zzz text,.mood .mf .sweat{opacity:1}
  .dg.night .shower .yawn{transform:scaleY(.6)}
  .mole .mup{transform:translateY(-3.5px)}
  .bird,.cat{transition:none}}
@media (prefers-reduced-motion: reduce){
  .xsnow circle{animation:none;opacity:.85}
  .wxscene .rain path{animation:none;opacity:.7;
    transform:translateY(calc(var(--d) * 150px))}
  .wxscene .splash path,.fogs .fog,.wxscene .leaves ellipse{animation:none}
  .sunfx .sunrays,.sunfx .sunrays path{animation:none}
  .wxscene .splash,.wxscene .bolt,.lflash,.wxscene .leaves{visibility:hidden}
  .xbauble circle{animation:none;opacity:1}
  .xfirework .fw *{animation:none}
  .xfirework .burst{opacity:1;transform:none}}
:host([dark]) .trunk{fill:#54402f}
:host([dark]) .leaf{fill:#3f6b47}
.warn{padding:0 16px 12px;color:var(--error-color)}`;

const TEXT = {
  da: {
    behov: "Varmebehov", eff: "Varmeeffekt", vv: "Brugsvand", ude: "Ude",
    zoom_reset: "Zoom ud (dobbeltklik)", alarm: "Alarm",
    stale_bridge: "Ingen forbindelse til broen", stale_bus: "Ingen nye data fra varmepumpen",
    rpm: "Kompressor hastighed",
    frem: "Freml\u00f8b", retur: "Retur", bin: "Brine ind", bud: "Brine ud",
    heating: "Centralvarme", hotwater: "Brugsvand", alarms: "Alarmer",
    want: "\u00d8nsket freml\u00f8b", pump: "Cirkulationspumpe", curve: "Varmekurve",
    s12: "Varmestop (ude over)", s13: "Freml\u00f8b maksimum", s14: "Freml\u00f8b ved 0 \u00b0C",
    s15: "Freml\u00f8b minimum", s22: "Forskydning af varmekurve",
    s67: "Start temperatur", s68: "Slut temperatur", top: "Top", bund: "Bund",
    on_heat: "Varmer", on_hw: "Varmer brugsvand", off: "Slukket",
    no_alarm: "Ingen aktive alarmer", active: "aktive", reset: "Nulstil alle",
    confirm_reset: "Nulstil alle aktive alarmer?",
    reset_note: "Varmepumpen afviser nulstilling i ca. to minutter efter en alarm.",
    log: "Alarmhistorik", fetch: "Hent", not_read: "Ikke hentet endnu", empty: "Ingen",
    clear: "Slet", confirm_clear: "Slet alarmhistorikken p\u00e5 varmepumpen?", reading: "L\u00e6ser\u2026",
    saving: "Gemmer\u2026", missing: "Ikke fundet",
    calendar: "Ugekalendere", cal_s1: "Blokering", cal_s2: "Stop brugsvand", cal_s3: "S\u00e6nkning",
    cal_use: "Benyt kalenderindstillinger", cal_save: "Gem", cal_undo: "Fortryd",
    cal_read: "L\u00e6s kalendere", cal_today: "I dag:", cal_none: "ingen timer",
    cal_not_read: "Ikke l\u00e6st fra varmepumpen endnu.",
    cal_off: "\u00abBenyt kalenderindstillinger\u00bb er sl\u00e5et fra, s\u00e5 kalenderen virker ikke.",
    cal_hint: "Klik eller tr\u00e6k hen over timerne; \u00e6ndrede timer er markeret, indtil de gemmes.",
    cal_changed: "{n} dage \u00e6ndret", cal_changed_one: "{n} dag \u00e6ndret",
    cal_saving: "Skriver dag {n} af {m}\u2026", cal_discard: "Kaste \u00e6ndringerne v\u00e6k?",
    cal_use_confirm: "Sl\u00e5 \u00abBenyt kalenderindstillinger\u00bb til? Varmepumpen f\u00f8lger dem derefter.",
    u_el: "Elforbrug", u_cost: "Omkostning", u_heat: "Varme leveret", u_cop: "Varme \u00f7 el {v}",
    u_split_note: "Fordelt efter elforbrug",
    u_noprice: "Ingen elpris valgt", u_now: "Nu", u_p_day: "Dag", u_p_week: "Uge", u_p_year: "\u00c5r", u_p_range: "Periode",
    u_prev_range: "De {n} dage f\u00f8r", u_ndays: "{n} dage",
    u_per_hour: "Pr. time", u_per_day: "Pr. dag", u_per_month: "Pr. m\u00e5ned", u_week: "Uge {n}",
    u_prev_day: "I g\u00e5r", u_prev_week: "Sidste uge", u_prev_year: "Sidste \u00e5r",
    g_empty: "Ingen data endnu", g_on: "T\u00e6nd", g_off: "Sluk",
    g_heating: "Centralvarme", g_hotwater: "Varmtvandsbeholder", g_brine: "Brine",
    g_liquid: "V\u00e6sker",
  },
  en: {
    behov: "Heat demand", eff: "Heat output", vv: "Hot water", ude: "Outdoor",
    zoom_reset: "Zoom out (double-click)", alarm: "Alarm",
    stale_bridge: "No connection to the bridge", stale_bus: "No new data from the heat pump",
    rpm: "Compressor speed",
    frem: "Supply", retur: "Return", bin: "Brine in", bud: "Brine out",
    heating: "Central heating", hotwater: "Hot water", alarms: "Alarms",
    want: "Desired supply", pump: "Circulation pump", curve: "Heating curve",
    s12: "Heating stop (outdoor above)", s13: "Supply maximum", s14: "Supply at 0 \u00b0C",
    s15: "Supply minimum", s22: "Heating curve shift",
    s67: "Start temperature", s68: "Stop temperature", top: "Top", bund: "Bottom",
    on_heat: "Heating", on_hw: "Heating hot water", off: "Off",
    no_alarm: "No active alarms", active: "active", reset: "Reset all",
    confirm_reset: "Reset all active alarms?",
    reset_note: "The heat pump refuses a reset for about two minutes after an alarm.",
    log: "Alarm history", fetch: "Read", not_read: "Not read yet", empty: "None",
    clear: "Clear", confirm_clear: "Clear the alarm history on the heat pump?", reading: "Reading\u2026",
    saving: "Saving\u2026", missing: "Not found",
    calendar: "Week calendars", cal_s1: "Block heating", cal_s2: "Stop hot water", cal_s3: "Lower the curve",
    cal_use: "Use calendar settings", cal_save: "Save", cal_undo: "Undo",
    cal_read: "Read calendars", cal_today: "Today:", cal_none: "no hours",
    cal_not_read: "Not read from the heat pump yet.",
    cal_off: "\"Use calendar settings\" is off, so the calendar does nothing.",
    cal_hint: "Click or drag across the hours; changed hours are outlined until saved.",
    cal_changed: "{n} days changed", cal_changed_one: "{n} day changed",
    cal_saving: "Writing day {n} of {m}\u2026", cal_discard: "Discard the changes?",
    cal_use_confirm: "Turn \"Use calendar settings\" on? The heat pump then follows them.",
    u_el: "Electricity", u_cost: "Cost", u_heat: "Heat delivered", u_cop: "Heat \u00f7 el {v}",
    u_split_note: "Split by electricity use",
    u_noprice: "No electricity price set", u_now: "Now", u_p_day: "Day", u_p_week: "Week", u_p_year: "Year", u_p_range: "Range",
    u_prev_range: "The {n} days before", u_ndays: "{n} days",
    u_per_hour: "Per hour", u_per_day: "Per day", u_per_month: "Per month", u_week: "Week {n}",
    u_prev_day: "Yesterday", u_prev_week: "Last week", u_prev_year: "Last year",
    g_empty: "No data yet", g_on: "Turn on", g_off: "Turn off",
    g_heating: "Central heating", g_hotwater: "Hot water tank", g_brine: "Brine",
    g_liquid: "Liquids",
  },
};

/* shared by every card: header, toggle, read-outs, steppers, buttons */
const BASE_CSS = `
.bars{touch-action:pan-y;user-select:none;-webkit-user-select:none;-webkit-touch-callout:none}
.btip.touch{top:auto;bottom:calc(100% + 4px);font-size:14px;text-align:center}
.btip.touch>b{font-size:20px}
ha-card{overflow:hidden;color:var(--primary-text-color)}
.hd{display:flex;justify-content:space-between;align-items:center;gap:12px;
  padding:12px 16px 0;font-size:var(--ha-card-header-font-size,20px)}
.hd .st{font-size:14px;color:var(--secondary-text-color);cursor:pointer}
.bd{padding:8px 16px 14px}
[data-k]{cursor:pointer}
.badge{display:inline-block;font-size:13px;padding:1px 9px;border-radius:10px;
  background:var(--state-active-color,var(--primary-color));color:var(--text-primary-color,#fff)}
.badge[hidden]{display:none}
/* the toggle: like HA's control switch in the tile toggle feature — a 36 px
 * track at 20 % opacity with a half-width knob that slides the full way; both
 * colours are the feature colour, i.e. the entity's state colour (gold while
 * on in HA's default theme), not --primary-color. 36 px rather than the
 * feature's 42 px so it lines up with the 36 px icon chips beside it. */
.tg{position:relative;height:36px;width:110px;border-radius:var(--feature-border-radius,
  var(--ha-card-features-border-radius,var(--ha-border-radius-lg,8px)));border:0;
  padding:0;box-sizing:border-box;cursor:pointer;flex:none;overflow:hidden;color:#fff;
  --control-switch-off-color:var(--state-inactive-color,#9e9e9e);
  --control-switch-on-color:var(--state-switch-on-color,var(--state-switch-active-color,
    var(--state-active-color,var(--primary-color))))}
.tg::before{content:"";position:absolute;inset:0;border-radius:inherit;
  background:var(--control-switch-off-color);
  opacity:var(--control-switch-background-opacity,.2);
  transition:background-color 180ms ease-in-out,opacity 180ms ease-in-out}
.tg .kn{position:absolute;top:0;left:0;bottom:0;width:50%;
  border-radius:inherit;
  background:var(--control-switch-off-color);
  display:flex;align-items:center;justify-content:center;
  transition:transform 180ms ease-in-out,background-color 180ms ease-in-out}
.tg .kn ha-icon{--mdc-icon-size:20px}
.tg.on::before{background:var(--control-switch-on-color)}
.tg.on .kn{transform:translateX(100%);background:var(--control-switch-on-color)}
.tg:disabled{opacity:.5;cursor:default}
.tg:disabled::before{pointer-events:none}
.reads{display:grid;grid-template-columns:repeat(auto-fit,minmax(96px,1fr));gap:8px;margin:6px 0 10px}
.rd{background:var(--secondary-background-color,rgba(127,127,127,.08));border-radius:8px;padding:6px 10px}
.rd .l{font-size:12px;color:var(--secondary-text-color)}
.rd .v{font-size:20px;font-variant-numeric:tabular-nums}
.row{display:flex;align-items:center;justify-content:space-between;gap:10px;padding:5px 0;
  border-top:1px solid var(--divider-color,rgba(127,127,127,.2))}
.row .l{flex:1;cursor:pointer}
/* the stepper: like HA's control number buttons — one flat rounded field, the
 * value in the middle, the -/+ at the ends */
.stp{position:relative;display:flex;align-items:center;justify-content:center;min-width:120px;height:36px;
  border-radius:var(--ha-border-radius-md,8px);flex:none;color:var(--primary-text-color);
  font-weight:var(--ha-font-weight-medium,500);overflow:hidden}
.stp::before{content:"";position:absolute;inset:0;border-radius:inherit;
  background:var(--control-number-buttons-background-color,var(--disabled-color,#9e9e9e));opacity:.2}
.stp button{position:absolute;top:0;bottom:0;width:35px;height:100%;border:0;background:none;
  color:inherit;cursor:pointer;font:inherit;font-size:18px;line-height:1;padding:0}
.stp button[data-act="down"]{left:0}
.stp button[data-act="up"]{right:0}
.stp button:disabled{opacity:.4;cursor:default}
.stp .v{position:relative;text-align:center;font-variant-numeric:tabular-nums;white-space:nowrap}
.stp .v.pend{color:var(--warning-color,#e0a43a)}
.stp .v.busy{opacity:.5}
.btn{padding:4px 12px;border:1px solid var(--divider-color,rgba(127,127,127,.35));background:none;
  color:var(--primary-text-color);border-radius:6px;cursor:pointer;font:inherit}
.btn.warn{color:var(--error-color);border-color:var(--error-color)}
.btn:disabled{opacity:.5;cursor:default}
h4{margin:12px 0 4px;font-size:14px;font-weight:500;color:var(--secondary-text-color)}
.err{color:var(--error-color);font-size:13px;margin-top:6px}
.err:empty{display:none}
.warnmiss{color:var(--error-color);font-size:12px;margin-top:6px}
.warnmiss:empty{display:none}`;

class KlimadanBase extends HTMLElement {
  /* subclasses: static KEYS, _body(L), _update(L), optional _css() */
  setConfig(config) {
    if (config.entities && typeof config.entities !== "object") {
      throw new Error("entities: a map from value name to entity id");
    }
    if (config.language !== undefined && config.language !== "da" && config.language !== "en") {
      throw new Error("language: da or en");
    }
    this._config = config;
    this._ids = null;
    this._built = false;
    if (this._hass) this._render();
  }

  set hass(hass) {
    this._hass = hass;
    if (this._config) this._render();
  }

  getCardSize() { return 5; }

  static getStubConfig(hass) {
    const e = Object.values(hass.entities || {}).find(x => x.platform === DOMAIN && x.device_id);
    return e ? { device: e.device_id } : {};
  }

  /* `language: da|en` overrides Home Assistant's language for the card's texts */
  _locale() {
    const forced = this._config && this._config.language;
    if (forced === "da" || forced === "en") return forced;
    const loc = this._hass && this._hass.locale;
    return (loc && loc.language) || (this._hass && this._hass.language) || "en";
  }

  _lang() {
    return String(this._locale()).startsWith("da") ? "da" : "en";
  }

  /* Home Assistant's home coordinates, or a card override */
  _lat() {
    const v = this._config.latitude !== undefined ? this._config.latitude :
      (this._hass && this._hass.config && this._hass.config.latitude);
    return typeof v === "number" && isFinite(v) ? v : null;
  }

  _lon() {
    const v = this._config.longitude !== undefined ? this._config.longitude :
      (this._hass && this._hass.config && this._hass.config.longitude);
    return typeof v === "number" && isFinite(v) ? v : null;
  }

  /* translation key -> entity id; the first bridge, or config.device */
  _resolve() {
    const ids = {}, want = this._config.device, keys = this.constructor.KEYS;
    for (const e of Object.values(this._hass.entities || {})) {
      if (e.platform !== DOMAIN || !keys.includes(e.translation_key)) continue;
      if (want && e.device_id !== want) continue;
      if (!ids[e.translation_key]) ids[e.translation_key] = e.entity_id;
      if (!this._device) this._device = e.device_id;
    }
    Object.assign(ids, this._config.entities || {});
    return ids;
  }

  _st(k) { const id = this._ids[k]; return id ? this._hass.states[id] : undefined; }

  _num(k) {
    const s = this._st(k);
    return !s || isNaN(parseFloat(s.state)) ? null : parseFloat(s.state);
  }

  _fmt(v, d) {
    const l = this._locale();
    return v.toLocaleString(l, { minimumFractionDigits: d, maximumFractionDigits: d });
  }

  _temp(k) { const v = this._num(k); return v === null ? "\u2013" : this._fmt(v, 1) + " \u00b0C"; }

  _deviceName() {
    const dev = this._device && this._hass.devices && this._hass.devices[this._device];
    return dev && (dev.name_by_user || dev.name);
  }

  _more(k) {
    const id = this._ids[k];
    if (!id) return;
    const e = new Event("hass-more-info", { bubbles: true, composed: true });
    e.detail = { entityId: id };
    this.dispatchEvent(e);
  }

  async _call(domain, service, k, data) {
    const id = this._ids[k];
    if (!id) return false;
    this._q(".err").textContent = "";
    try {
      await this._hass.callService(domain, service, Object.assign({ entity_id: id }, data || {}));
      return true;
    } catch (err) {
      this._q(".err").textContent = (err && err.message) || String(err);
      return false;
    }
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  /* The value box of the bar charts. A mouse shows it while it hovers. A tap shows
   * it and it stays until a tap elsewhere; a sideways drag moves along the bars
   * (up and down still scrolls the page, which cancels the pointer). */
  _barPointer(el, show, hide) {
    let away = null;
    el.addEventListener("pointerdown", ev => {
      show(ev);
      if (ev.pointerType === "mouse" || away) return;
      away = e => {
        if (e.composedPath().includes(el)) return;
        document.removeEventListener("pointerdown", away, true);
        away = null;
        hide();
      };
      document.addEventListener("pointerdown", away, true);
    });
    el.addEventListener("pointermove", show);
    el.addEventListener("pointercancel", hide);
    /* a lifted finger "leaves" too: only the mouse hides the box this way */
    el.addEventListener("pointerleave", ev => { if (ev.pointerType === "mouse") hide(); });
  }

  /* by x, not by the event's target: a dragging finger keeps its first target */
  _barAt(bars, x) {
    const i = Array.prototype.findIndex.call(bars.children, b => x < b.getBoundingClientRect().right + 1);
    return i < 0 ? bars.children.length - 1 : i;
  }

  /* centred on the bar but kept inside the chart; on touch above it, clear of the finger */
  _placeTip(tip, bar, ev) {
    tip.classList.toggle("touch", ev.pointerType !== "mouse");
    tip.hidden = false;
    const w = tip.parentElement.getBoundingClientRect(), b = bar.getBoundingClientRect();
    const half = tip.offsetWidth / 2;
    tip.style.left = Math.max(half, Math.min(w.width - half, b.left + b.width / 2 - w.left)) + "px";
  }

  _build(L) {
    const root = this.shadowRoot || this.attachShadow({ mode: "open" });
    root.innerHTML = `<style>${BASE_CSS}${this._css ? this._css() : ""}</style><ha-card>` +
      this._body(L) + `<div class="bd" style="padding-top:0"><div class="err"></div>` +
      `<div class="warnmiss"></div></div></ha-card>`;
    this._pend = {};
    root.querySelector("ha-card").addEventListener("click", ev => this._click(ev));
    this._built = true;
  }

  _click(ev) {
    const path = ev.composedPath();
    const act = path.find(n => n.dataset && n.dataset.act);
    if (act) { this._act(act.dataset.act, act.dataset.key, act); return; }
    const k = path.find(n => n.dataset && n.dataset.k);
    if (k) this._more(k.dataset.k);
  }

  _act(act, key, el) {
    if (act === "toggle") {
      const s = this._st(key);
      if (!s || el.disabled) return;
      el.disabled = true;
      el.dataset.busy = "1";               /* the write waits for the bridge's job */
      this._call("switch", s.state === "on" ? "turn_off" : "turn_on", key)
        .finally(() => { delete el.dataset.busy; this._render(); });
    } else if (act === "up" || act === "down") {
      this._step(key, act === "up" ? 1 : -1);
    } else if (act === "press") {
      if (el.dataset.confirm && !window.confirm(el.dataset.confirm)) return;
      el.disabled = true;
      this._call("button", "press", key).finally(() => { el.disabled = false; });
    }
  }

  /* +/- collects the clicks and writes once, 1.5 s after the last one: one job on the
   * bus per change. The number entity clamps to its range; the bridge checks the
   * board's own min/max again before it writes. */
  _step(key, dir) {
    const s = this._st(key);
    if (!s || isNaN(parseFloat(s.state))) return;
    const a = s.attributes || {}, step = a.step || 1;
    const p = this._pend[key] || { v: parseFloat(s.state) };
    if (p.busy) return;
    let v = p.v + dir * step;
    if (a.min !== undefined) v = Math.max(a.min, v);
    if (a.max !== undefined) v = Math.min(a.max, v);
    p.v = v;
    clearTimeout(p.t);
    this._pend[key] = p;
    p.t = setTimeout(async () => {
      if (p.v === parseFloat(this._st(key).state)) { delete this._pend[key]; this._render(); return; }
      p.busy = true;
      this._render();
      await this._call("number", "set_value", key, { value: p.v });
      delete this._pend[key];
      this._render();
    }, 1500);
    this._render();
  }

  /* one stepper row: label (opens more-info), - value + */
  _stepRow(key, label) {
    return `<div class="row"><span class="l" data-k="${key}">${label}</span><span class="stp">` +
      `<button data-act="down" data-key="${key}">\u2212</button><span class="v" data-v="${key}">\u2013</span>` +
      `<button data-act="up" data-key="${key}">+</button></span></div>`;
  }

  _updStep(key, signed) {
    const el = this.shadowRoot.querySelector(`[data-v="${key}"]`);
    if (!el) return;
    const p = this._pend[key], s = this._st(key);
    const v = p ? p.v : (s && !isNaN(parseFloat(s.state)) ? parseFloat(s.state) : null);
    const u = s && s.attributes && s.attributes.unit_of_measurement ? " " + s.attributes.unit_of_measurement : "";
    el.textContent = v === null ? "\u2013" : (signed && v > 0 ? "+" : "") + this._fmt(v, 0) + u;
    el.classList.toggle("pend", !!p && !p.busy);
    el.classList.toggle("busy", !!(p && p.busy));
  }

  _updToggle(key) {
    const el = this.shadowRoot.querySelector(`.tg[data-key="${key}"]`);
    if (!el) return;
    const s = this._st(key);
    const on = !!s && s.state === "on";
    el.classList.toggle("on", on);
    /* the knob's icon: power when on, power-off when off (ha-control-switch) */
    const icon = el.querySelector(".kn ha-icon");
    if (icon) icon.icon = on ? "mdi:power" : "mdi:power-off";
    if (!el.dataset.busy) el.disabled = !s || s.state === "unavailable";
  }

  _render() {
    if (!this._config || !this._hass) return;
    const L = TEXT[this._lang()];
    if (!this._ids) this._ids = this._resolve();
    if (!this._built) this._build(L);
    this.toggleAttribute("dark", !!(this._hass.themes && this._hass.themes.darkMode));
    this._update(L);
    const optional = this.constructor.OPTIONAL || [];
    const missing = this.constructor.KEYS.filter(k => !this._ids[k] && !optional.includes(k));
    this._q(".warnmiss").textContent = missing.length ?
      L.missing + ": " + missing.join(", ") + " (entities:)" : "";
  }
}

/* ---- the display's Diagram page -------------------------------------------------- */
const SEASONS = ["christmas", "newyear", "halloween"];

/* WMO weather code -> the icon over the trees */
/* WMO weather code -> what happens in the garden (null: nothing) */
function sceneKind(code) {
  if (code === 45 || code === 48) return "fog";
  if (code >= 51 && code <= 57) return "drizzle";
  if (code === 65 || code === 67 || code === 82) return "heavy";
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return "rain";
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return "snow";
  if (code >= 95) return "thunder";
  return null;
}

function skyKind(code) {
  if (code === 0 || code === 1) return "sun";
  if (code === 2) return "partly";
  if (code === 3 || code === 45 || code === 48) return "cloud";
  if ((code >= 71 && code <= 77) || code === 85 || code === 86) return "snow";
  return "rain";
}

class KlimadanN10cCard extends KlimadanBase {
  static KEYS = DIAGRAM_KEYS;
  static OPTIONAL = ["el_power", "kompressor_hastighed", "alarm_aktiv", "koldpumpe_hastighed",
    "varmepumpe_hastighed"];

  setConfig(config) {
    if (config.weather !== undefined && config.weather !== "open_meteo") {
      throw new Error("weather: open_meteo");
    }
    if (config.christmas !== undefined && typeof config.christmas !== "boolean") {
      throw new Error("christmas: true or false");
    }
    if (config.theme !== undefined && !SEASONS.includes(config.theme) &&
      config.theme !== "none" && config.theme !== "auto") {
      throw new Error("theme: christmas, newyear, halloween, none or auto");
    }
    if (config.latitude !== undefined &&
      (typeof config.latitude !== "number" || !isFinite(config.latitude) ||
        Math.abs(config.latitude) > 90)) {
      throw new Error("latitude: -90 to 90");
    }
    if (config.longitude !== undefined &&
      (typeof config.longitude !== "number" || !isFinite(config.longitude) ||
        Math.abs(config.longitude) > 180)) {
      throw new Error("longitude: -180 to 180");
    }
    if (config.shower_light !== undefined &&
      (typeof config.shower_light !== "string" || !config.shower_light.includes("."))) {
      throw new Error("shower_light: an entity id, e.g. light.bathroom");
    }
    super.setConfig(config);
  }

  getCardSize() { return 6; }

  static getConfigElement() {
    return document.createElement("klimadan-n10c-diagram-card-editor");
  }

  /* rows "auto": the drawing scales with the width, so a fixed row count left a gap
   * under it on narrow screens (sections view) */
  getGridOptions() { return { columns: 12, rows: "auto", min_columns: 6 }; }

  _css() { return CSS; }

  /* `theme: christmas|newyear|halloween|none` picks one; without it the date does,
   * and the older `christmas: true|false` switch still decides Christmas */
  _season() {
    const cfg = this._config || {};
    if (SEASONS.includes(cfg.theme)) return cfg.theme;
    if (cfg.theme === "none" || cfg.theme === "auto") return null;
    if (cfg.christmas === true) return "christmas";
    if (cfg.christmas === false) return null;
    const d = this._now ? this._now() : new Date(), m = d.getMonth(), day = d.getDate();
    if (m === 11 && day <= 26) return "christmas";
    if ((m === 11 && day === 31) || (m === 0 && day <= 5)) return "newyear";
    if (m === 9 && day >= 24) return "halloween";
    return null;
  }

  _body(L) {
    return `<div class="hd"><span class="ti"></span><span class="hx">` +
      `<span class="st" data-k="status"></span>` +
      `<button class="zr" title="${L.zoom_reset}" aria-label="${L.zoom_reset}">` +
      `<svg viewBox="0 0 24 24" width="15" height="15" aria-hidden="true">` +
      `<path d="M8 3H5a2 2 0 0 0-2 2v3M16 3h3a2 2 0 0 1 2 2v3M8 21H5a2 2 0 0 1-2-2v-3` +
      `M16 21h3a2 2 0 0 0 2-2v-3" fill="none" stroke="currentColor" stroke-width="2" ` +
      `stroke-linecap="round"/></svg></button></span></div>` +
      `<div class="kpi">` +
      [["varmeeffekt", L.eff], ["cop", "COP"], ["scop", "SCOP"], ["behov", L.behov]]
        .map(([k, l]) =>
          `<div class="rd" data-k="${k}"><div class="l">${l}</div>` +
          `<div class="v" data-r="${k}">\u2013</div></div>`).join("") +
      `</div>${SVG}`;
  }

  _update(L) {
    const root = this.shadowRoot;
    /* the season: chosen on the card, or by the date */
    const season = this._season();
    this.toggleAttribute("xmas", season === "christmas");
    this.toggleAttribute("newyear", season === "newyear");
    this.toggleAttribute("halloween", season === "halloween");
    root.querySelectorAll("[data-l]").forEach(n => { n.textContent = L[n.dataset.l]; });
    /* same formatting as the display (klimadan-firmware ui/pages.c diagram_refresh):
     * one decimal; the demand as the board's whole number (status10[2] = behov x10) */
    const deg = v => this._fmt(v, 1) + "\u00b0";
    const val = {
      vv: deg, vv_top: deg, vv_bund: deg, varme_frem: deg, varme_retur: deg,
      brine_frem: deg, brine_retur: deg, ude: deg, oensket_fremloeb: deg,
    };
    root.querySelectorAll("text.v").forEach(n => {
      const v = this._num(n.dataset.k);
      n.textContent = v === null ? "\u2013" : val[n.dataset.k](v);
    });
    /* the fan under the display: shown when the integration has the compressor's
     * speed; it turns once a second at 1200 rpm, faster as the compressor speeds up,
     * and stands still when it is off */
    const spin = root.querySelector(".spinner");
    if (spin) {
      spin.classList.toggle("on", !!this._ids.kompressor_hastighed);
      const rpm = this._num("kompressor_hastighed");
      spin.querySelector(".rpm").textContent = rpm === null ? "\u2013" :
        Math.round(rpm).toLocaleString(this._lang() === "da" ? "da-DK" : "en-GB") + " rpm";
      const fan = spin.querySelector(".fan");
      const turn = rpm !== null && rpm > 0 ? Math.max(0.12, Math.min(3, 1200 / rpm)) : 0;
      fan.classList.toggle("spin", turn > 0);
      const d = turn.toFixed(2) + "s";
      if (turn > 0 && fan.style.getPropertyValue("--fan") !== d) fan.style.setProperty("--fan", d);
    }
    /* the five figures over the drawing */
    const tile = (k, html) => {
      const e = root.querySelector(`[data-r="${k}"]`);
      if (e && e.innerHTML !== html) e.innerHTML = html;
    };
    const [eff, cop, scop, behov] =
      ["varmeeffekt", "cop", "scop", "behov"].map(k => this._num(k));
    tile("varmeeffekt", eff === null ? "\u2013" : this._fmt(eff, 1) + "<small>kW</small>");
    tile("cop", cop === null ? "\u2013" : this._fmt(cop, 1));
    tile("scop", scop === null ? "\u2013" : this._fmt(scop, 1));
    tile("behov", behov === null ? "\u2013" : String(Math.round(behov * 10)));
    root.querySelector(".ti").textContent = this._config.title || this._deviceName() ||
      "Klimadan Nordic 10C";
    const st = this._st("status");
    /* the tank's red end is the hot water stop temperature */
    const tankMax = this._num("setting_68") ?? 60;
    const tankTop = this._num("vv_top") ?? this._num("vv");
    const tankBottom = this._num("vv_bund") ?? this._num("vv");
    root.querySelector(".ct").setAttribute("stop-color", scaleColor(tankTop, 10, tankMax));
    root.querySelector(".cb").setAttribute("stop-color", bottomColor(tankTop, tankBottom, 10, tankMax));
    /* the radiator's scale starts at the desired supply: at or above it the end is
     * fully red, and it fades to blue 10 °C below, where the curve is nowhere near met */
    const desired = this._num("oensket_fremloeb");
    const radLo = desired === null ? 10 : desired - 10;
    const radHi = desired === null ? 60 : desired;
    const radTop = this._num("varme_frem") ?? this._num("varme_retur");
    const radBottom = this._num("varme_retur") ?? this._num("varme_frem");
    const radTopC = scaleColor(radTop, radLo, radHi);
    const radBottomC = bottomColor(radTop, radBottom, radLo, radHi, 1.25);
    root.querySelector(".rt").setAttribute("stop-color", radTopC);
    root.querySelector(".rb").setAttribute("stop-color", radBottomC);
    /* the heating pipes in the radiator's colours, the brine pipes on a cold scale */
    tintPipe(root.querySelector('.pipe[data-k="varme_frem"]'), radTopC);
    tintPipe(root.querySelector('.pipe[data-k="varme_retur"]'), radBottomC);
    tintPipe(root.querySelector('.pipe[data-k="brine_retur"]'), brineColor(this._num("brine_retur")));
    tintPipe(root.querySelector('.pipe[data-k="brine_frem"]'), brineColor(this._num("brine_frem")));
    /* the tank's pipes flow while the heat pump makes hot water; the central heating
     * and brine pipes always flow, at the circulation and brine pump's speed */
    const hotwater = (st && st.state) === "brugsvand";
    root.querySelectorAll(".flow.hw").forEach(n => n.classList.toggle("on", hotwater));
    paceFlow(root.querySelectorAll(".flow.heat"), this._num("varmepumpe_hastighed"));
    paceFlow(root.querySelectorAll(".flow.brine"), this._num("koldpumpe_hastighed"));
    /* the supply: drawn when the heat pump has a power meter (Eleffekt), and the
     * cable flows while that meter reports power */
    const sup = root.querySelector(".supply");
    if (sup) {
      const p = this._st("el_power");
      const a = (p && p.attributes) || {};
      const w = p ? Math.abs(parseFloat(p.state)) : NaN;
      const meter = !!p && (a.source ? a.source === "meter" : isFinite(w));
      sup.classList.toggle("on", meter);
      sup.classList.toggle("hi", meter && isFinite(w) && w > 2000);   /* the bird flies off */
      /* the transformer glows with the power, brightest from 2 kW */
      const glow = isFinite(w) ? Math.max(0, Math.min(1, w / 2000)) : 0;
      sup.style.setProperty("--glow", glow.toFixed(3));
      /* the meter's reading over the pole: watts, from 1000 W kilowatts */
      sup.querySelector(".watt").textContent = !isFinite(w) ? "\u2013" :
        Math.round(w) < 1000 ? Math.round(w) + " W" : this._fmt(w / 1000, 1) + " kW";
      sup.classList.toggle("flowing", meter && isFinite(w) && w > 60);
    }
    /* the sky: a moon at night, otherwise the weather Open-Meteo reports */
    const sky = root.querySelector(".wx");
    if (sky) {
      const w = this._config.weather === "open_meteo" ? this._sky : null;
      sky.classList.toggle("on", !!w);
      if (w) {
        const kind = w.day ? skyKind(w.code) : "moon";
        for (const k of ["moon", "sun", "partly", "cloud", "rain", "snow"]) {
          sky.classList.toggle("k-" + k, kind === k);
        }
      }
      /* and in the garden: rain, snow, fog or a storm, by day and by night, and
       * the fir swaying with the wind (km/h); without it the fir sways as always */
      const svg = root.querySelector("svg.dg");
      const scene = w ? sceneKind(w.code) : null;
      const sunny = !!w && w.day ? skyKind(w.code) : null;
      svg.classList.toggle("wx-sunny", sunny === "sun");
      svg.classList.toggle("wx-partly", sunny === "partly");
      for (const k of ["drizzle", "rain", "heavy", "thunder", "snow", "fog"]) {
        svg.classList.toggle("wx-" + k, scene === k);
      }
      const wind = w && isFinite(w.wind) ? w.wind : null;
      svg.classList.toggle("wx-windy", wind !== null && wind >= 30);
      if (wind === null) {
        ["--sway-a", "--sway-t", "--slant"].forEach(p => svg.style.removeProperty(p));
      } else {
        const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
        svg.style.setProperty("--sway-a", clamp(1 + wind * 0.22, 1, 14).toFixed(1) + "deg");
        svg.style.setProperty("--sway-t", clamp(4 - wind * 0.05, 0.8, 4).toFixed(2) + "s");
        svg.style.setProperty("--slant", clamp(wind * 0.5, 0, 30).toFixed(1) + "deg");
      }
    }
    this._ensureSky();
    /* steam rises from the shower while the heat pump makes hot water; with
     * `shower_light` set, the bather and the water are only there while that
     * light (or switch) is on */
    const shower = root.querySelector(".shower");
    shower.classList.toggle("hot", hotwater);
    const light = this._config.shower_light;
    const ls = light && this._hass.states[light];
    shower.classList.toggle("empty", !!light && !(ls && ls.state === "on"));
    this._jokes(root);
    /* the dial on the tank: from 10 degrees to the hot water stop temperature */
    const needle = root.querySelector(".tankx .needle");
    if (needle) {
      const t = this._num("vv");
      const f = t === null ? 0 : Math.max(0, Math.min(1, (t - 10) / (tankMax - 10)));
      needle.style.transform = `rotate(${(-120 + 240 * f).toFixed(1)}deg)`;
    }
    /* old data: the bridge does not answer (the entities are unavailable), or it has
     * not seen the heat pump's readings for a while (gamle_data, sensor.py); the
     * drawing greys out and stands still, and the header says why */
    const gone = !st || st.state === "unavailable";
    const old = !gone && !!(st.attributes && st.attributes.gamle_data);
    this.toggleAttribute("stale", gone || old);
    root.querySelector(".st").textContent = gone ? L.stale_bridge : old ? L.stale_bus :
      this._hass.formatEntityState ? this._hass.formatEntityState(st) : st.state;
  }

  /* ---- zoom ----------------------------------------------------------------------
   * The drawing is an SVG with a viewBox, so zooming is just a smaller viewBox: the
   * wheel and a pinch zoom around the pointer, a drag pans, and a double-click (or
   * the button that appears in the header) fits it back. The zoom never leaves the
   * drawing, and it keeps the viewBox's 800x440 ratio so the card's height stays. */
  _build(L) {
    super._build(L);
    this._zoomInit();
  }

  /* a drag ends with a click on whatever was under the pointer; that is not a tap
   * on the value, and the second click of a double-click is not either */
  _click(ev) {
    if (this._suppressClick) { this._suppressClick = false; return; }
    /* the bather and the moon are not values: taps on them are jokes */
    const path = ev.composedPath();
    const has = c => path.some(n => n.classList && n.classList.contains(c));
    if (has("bather")) { this._tapBather(); return; }
    if (has("w-moon")) { this._wink(); return; }
    if (ev.detail > 1) return;
    super._click(ev);
  }

  /* the clock, a method so a test can stand in for it */
  _now() { return new Date(); }

  /* five taps on the bather within three seconds and the curtain whips shut */
  _tapBather() {
    const t = Date.now();
    this._taps = (this._taps || []).filter(x => t - x < 3000).concat(t);
    if (this._taps.length < 5) return;
    this._taps = [];
    const sh = this._q(".shower");
    sh.classList.add("curtain-on");
    clearTimeout(this._curtainT);
    this._curtainT = setTimeout(() => sh.classList.remove("curtain-on"), 3000);
  }

  _wink() {
    const wx = this._q(".wx");
    wx.classList.add("wink");
    clearTimeout(this._winkT);
    this._winkT = setTimeout(() => wx.classList.remove("wink"), 700);
  }

  /* the funny bits that follow the values and the clock */
  _jokes(root) {
    const svg = root.querySelector("svg.dg");
    const shower = root.querySelector(".shower");
    /* the bather shivers below 38 degrees and steams from 48 */
    const vv = this._num("vv");
    shower.classList.toggle("cold", vv !== null && vv < 38);
    shower.classList.toggle("toasty", vv !== null && vv >= 48);
    /* above 2000 rpm the heat pump shakes */
    const rpm = this._num("kompressor_hastighed");
    svg.classList.toggle("hard", rpm !== null && rpm > 2000);
    /* the display's face follows the COP, and sleeps while the compressor stands */
    const cop = this._num("cop");
    const mood = cop === null ? "" : rpm === 0 ? "sleep" :
      cop >= 3 ? "happy" : cop >= 2 ? "worry" : "sweat";
    const face = root.querySelector(".mood");
    for (const k of ["happy", "worry", "sweat", "sleep"]) face.classList.toggle("m-" + k, mood === k);
    /* the cat leaves when the supply is 5 degrees under the desired */
    const frem = this._num("varme_frem"), want = this._num("oensket_fremloeb");
    root.querySelector(".cat").classList.toggle("away",
      frem !== null && want !== null && frem < want - 5);
    /* the mole wraps up when the colder brine is below -3 degrees (the loop lies a
     * metre down, so a little under freezing is normal all winter) */
    const brine = [this._num("brine_frem"), this._num("brine_retur")].filter(v => v !== null);
    root.querySelector(".mole").classList.toggle("cold", brine.length > 0 && Math.min(...brine) < -3);
    const al = this._st("alarm_aktiv");
    svg.classList.toggle("alarm", !!al && al.state === "on");
    /* the window person: a hat below -3 outdoors, a blanket at a high demand
     * (50 or more, as the display shows it) */
    const ude = this._num("ude"), behov = this._num("behov");
    svg.classList.toggle("ude-cold", ude !== null && ude < -3);
    svg.classList.toggle("demand-hi", behov !== null && Math.round(behov * 10) >= 50);
    const now = this._now();
    svg.classList.toggle("night", now.getHours() < 6);
    svg.classList.toggle("april", now.getMonth() === 3 && now.getDate() === 1);
  }

  _zoomInit() {
    const svg = this._q("svg.dg");
    if (!svg) return;
    const vb = svg.viewBox.baseVal;
    this._home = { x: vb.x, y: vb.y, w: vb.width, h: vb.height };
    this._vb = Object.assign({}, this._home);
    this._ptrs = new Map();
    this._drag = null;
    this._pinch = null;
    svg.addEventListener("wheel", ev => this._zWheel(ev), { passive: false });
    svg.addEventListener("pointerdown", ev => this._zDown(ev));
    svg.addEventListener("pointermove", ev => this._zMove(ev));
    for (const t of ["pointerup", "pointercancel"]) {
      svg.addEventListener(t, ev => this._zUp(ev));
    }
    svg.addEventListener("dblclick", ev => {
      ev.preventDefault();
      /* rapid taps on the bather count towards the curtain, not a zoom */
      if (ev.composedPath().some(n => n.classList && n.classList.contains("bather"))) return;
      this._zDouble(ev);
    });
    const btn = this._q(".zr");
    if (btn) btn.addEventListener("click", () => this._zReset());
    this._zApply();
  }

  /* where the drawing is on screen and how many user units a CSS pixel is; the svg
   * has padding and `meet`, so the box is not simply its bounding rectangle */
  _zGeom() {
    const svg = this._q("svg.dg");
    const r = svg.getBoundingClientRect();
    const cs = getComputedStyle(svg);
    const pl = parseFloat(cs.paddingLeft) || 0, pr = parseFloat(cs.paddingRight) || 0;
    const pt = parseFloat(cs.paddingTop) || 0, pb = parseFloat(cs.paddingBottom) || 0;
    const w = r.width - pl - pr, h = r.height - pt - pb;
    const k = Math.min(w / this._vb.w, h / this._vb.h);
    return {
      l: r.left + pl, t: r.top + pt, k,
      dx: (w - this._vb.w * k) / 2, dy: (h - this._vb.h * k) / 2,
    };
  }

  _zPoint(ev) {
    const g = this._zGeom();
    return {
      x: this._vb.x + (ev.clientX - g.l - g.dx) / g.k,
      y: this._vb.y + (ev.clientY - g.t - g.dy) / g.k,
    };
  }

  /* keep a box inside the drawing and inside the allowed zoom */
  _zFit(b) {
    const home = this._home;
    b.w = Math.min(home.w, Math.max(home.w / 8, b.w));
    b.h = home.h * (b.w / home.w);
    b.x = Math.max(home.x, Math.min(home.x + home.w - b.w, b.x));
    b.y = Math.max(home.y, Math.min(home.y + home.h - b.h, b.y));
    return b;
  }

  _zZoomAt(px, py, f) {
    const v = this._vb;
    const w = Math.min(this._home.w, Math.max(this._home.w / 8, v.w / f));
    if (w === v.w) return false;
    const k = w / v.w;
    this._vb = this._zFit({ x: px - (px - v.x) * k, y: py - (py - v.y) * k, w });
    this._zApply();
    return true;
  }

  /* double-click: zoom in on that spot (centred, so a click near the edge of the
   * drawing still frames what it hit), and back out when already in */
  _zDouble(ev) {
    if (this._vb.w < this._home.w - 1) { this._zReset(); return; }
    const p = this._zPoint(ev), w = this._home.w / 2.6;
    this._zAnimate(this._zFit({ x: p.x - w / 2, y: p.y - w * 0.275, w }), 260);
  }

  _zApply() {
    const svg = this._q("svg.dg");
    if (!svg) return;
    const v = this._vb, z = this._home.w / v.w;
    svg.setAttribute("viewBox", `${v.x.toFixed(2)} ${v.y.toFixed(2)} ` +
      `${v.w.toFixed(2)} ${v.h.toFixed(2)}`);
    svg.classList.toggle("zoomed", z > 1.01);
    /* the bather minds being stared at: at 2.5x or more with him in view */
    svg.classList.toggle("near-bath", z >= 2.5 && v.x < 115 && v.x + v.w > 63 &&
      v.y < 335 && v.y + v.h > 195);
    const inView = (x, y) => v.x < x && v.x + v.w > x && v.y < y && v.y + v.h > y;
    svg.classList.toggle("near-bird", z >= 4 && inView(708, 212));
    svg.classList.toggle("near-duck", z >= 2.5 && inView(121, 326));
    /* the person in the window: at 4x or more, with the window in view */
    svg.classList.toggle("near-win", z >= 4 && v.x < 736 && v.x + v.w > 726 &&
      v.y < 285 && v.y + v.h > 274);
    const btn = this._q(".zr");
    if (btn) btn.classList.toggle("on", z > 1.01);
  }

  _zWheel(ev) {
    /* at the whole drawing the wheel still scrolls the dashboard: the page is only
     * held once the card is zoomed in (or with ctrl, like the browser's own zoom) */
    if (this._vb.w >= this._home.w - 1 && !ev.ctrlKey && !ev.metaKey) return;
    const f = Math.exp(-ev.deltaY * (ev.deltaMode === 1 ? 0.06 : 0.0018));
    const p = this._zPoint(ev);
    if (this._zZoomAt(p.x, p.y, f)) ev.preventDefault();
  }

  _zDown(ev) {
    if (ev.pointerType === "mouse" && ev.button !== 0) return;
    const svg = ev.currentTarget;
    this._ptrs.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    try { svg.setPointerCapture(ev.pointerId); } catch (e) { /* synthetic */ }
    if (this._ptrs.size === 1) {
      this._drag = { x: ev.clientX, y: ev.clientY, vx: this._vb.x, vy: this._vb.y,
        moved: false };
      this._pinch = null;
    } else if (this._ptrs.size === 2) {
      const [a, b] = [...this._ptrs.values()];
      this._pinch = Math.hypot(a.x - b.x, a.y - b.y);
      this._drag = null;
    }
  }

  _zMove(ev) {
    if (!this._ptrs.has(ev.pointerId)) return;
    this._ptrs.set(ev.pointerId, { x: ev.clientX, y: ev.clientY });
    if (this._ptrs.size === 2) {
      const [a, b] = [...this._ptrs.values()];
      const d = Math.hypot(a.x - b.x, a.y - b.y);
      if (this._pinch && d > 0) {
        const p = this._zPoint({ clientX: (a.x + b.x) / 2, clientY: (a.y + b.y) / 2 });
        this._zZoomAt(p.x, p.y, d / this._pinch);
      }
      this._pinch = d;
      this._suppressClick = true;
      return;
    }
    const d = this._drag;
    if (!d) return;
    if (!d.moved && Math.hypot(ev.clientX - d.x, ev.clientY - d.y) > 4) d.moved = true;
    if (!d.moved || this._vb.w >= this._home.w) return;
    const g = this._zGeom();
    this._vb.x = d.vx - (ev.clientX - d.x) / g.k;
    this._vb.y = d.vy - (ev.clientY - d.y) / g.k;
    this._vb = this._zFit(this._vb);
    this._zApply();
  }

  _zUp(ev) {
    this._ptrs.delete(ev.pointerId);
    if (this._drag && this._drag.moved) this._suppressClick = true;
    if (this._ptrs.size < 2) this._pinch = null;
    if (this._ptrs.size === 0) this._drag = null;
    /* the click (if any) comes with this event, not after the next frame */
    setTimeout(() => { this._suppressClick = false; }, 0);
  }

  _zReset() { this._zAnimate(Object.assign({}, this._home), 260); }

  _zAnimate(to, dur) {
    this._ptrs.clear();
    this._drag = null;
    this._pinch = null;
    const from = Object.assign({}, this._vb);
    const reduce = window.matchMedia &&
      window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    if (reduce || !window.requestAnimationFrame ||
      (from.x === to.x && from.y === to.y && from.w === to.w)) {
      this._vb = Object.assign({}, to);
      this._zApply();
      return;
    }
    const t0 = performance.now();
    const step = t => {
      const p = Math.min(1, (t - t0) / dur), e = 1 - Math.pow(1 - p, 3);
      this._vb = {
        x: from.x + (to.x - from.x) * e, y: from.y + (to.y - from.y) * e,
        w: from.w + (to.w - from.w) * e, h: from.h + (to.h - from.h) * e,
      };
      this._zApply();
      if (p < 1) requestAnimationFrame(step);
    };
    requestAnimationFrame(step);
  }

  /* Open-Meteo's current condition, whether it is day and the wind (km/h), for the
   * sky over the trees and the weather in the garden. Cached in the browser for a quarter of an hour; nothing is sent
   * unless `weather: open_meteo` is set on the card. */
  _ensureSky() {
    if (this._config.weather !== "open_meteo") return;
    const lat = this._lat(), lon = this._lon();
    if (lat === null || lon === null) return;
    const key = "klimadan-n10c-sky:v2:" + lat + "," + lon;
    if (this._skyKey !== key) {
      this._skyKey = key;
      this._sky = null;
      try {
        const w = JSON.parse(localStorage.getItem(key) || "null");
        if (w && isFinite(w.code) && typeof w.day === "boolean") this._sky = w;
      } catch (e) { /* fetch it */ }
    }
    if (this._sky && Date.now() - (this._sky.fetched || 0) < 15 * 60000) return;
    if (this._skyLoading) return;
    this._skyLoading = true;
    const url = "https://api.open-meteo.com/v1/forecast?latitude=" + lat +
      "&longitude=" + lon + "&current=weather_code,is_day,wind_speed_10m&timezone=auto";
    fetch(url).then(r => (r && r.ok ? r.json() : null)).then(j => {
      const c = j && j.current;
      if (!c || c.weather_code === undefined) return;
      this._sky = { fetched: Date.now(), code: c.weather_code | 0, day: c.is_day === 1,
        wind: isFinite(c.wind_speed_10m) ? Number(c.wind_speed_10m) : null };
      try { localStorage.setItem(key, JSON.stringify(this._sky)); } catch (e) { }
      if (this._built) this._render();
    }).catch(() => { /* the sky is simply not drawn */ })
      .finally(() => { this._skyLoading = false; });
  }
}

/* ---- central heating -------------------------------------------------------------- */
class KlimadanN10cHeatingCard extends KlimadanBase {
  static KEYS = ["setting_10", "varme_frem", "varme_retur", "oensket_fremloeb", "ude",
    "varmepumpe_hastighed", "status", "setting_12", "setting_13", "setting_14", "setting_15",
    "setting_22"];

  _body(L) {
    return `<div class="hd"><span>${this._config.title || L.heating}</span>` +
      `<span style="display:flex;gap:10px;align-items:center"><span class="badge" hidden>${L.on_heat}</span>` +
      `<button class="tg" data-act="toggle" data-key="setting_10" title="${L.heating}"><span class="kn"><ha-icon icon="mdi:power-off"></ha-icon></span></button></span></div>` +
      `<div class="bd"><div class="reads">` +
      [["varme_frem", L.frem], ["varme_retur", L.retur], ["oensket_fremloeb", L.want],
       ["ude", L.ude], ["varmepumpe_hastighed", L.pump]].map(([k, l]) =>
        `<div class="rd" data-k="${k}"><div class="l">${l}</div><div class="v" data-r="${k}">\u2013</div></div>`).join("") +
      `</div><h4>${L.curve}</h4>` +
      this._stepRow("setting_22", L.s22) + this._stepRow("setting_14", L.s14) +
      this._stepRow("setting_15", L.s15) + this._stepRow("setting_13", L.s13) +
      this._stepRow("setting_12", L.s12) + `</div>`;
  }

  _update() {
    for (const k of ["varme_frem", "varme_retur", "oensket_fremloeb", "ude"]) {
      this._q(`[data-r="${k}"]`).textContent = this._temp(k);
    }
    const p = this._num("varmepumpe_hastighed");
    this._q('[data-r="varmepumpe_hastighed"]').textContent = p === null ? "\u2013" : this._fmt(p, 0) + " %";
    const st = this._st("status");
    this._q(".badge").hidden = !(st && st.state === "varme");
    this._updToggle("setting_10");
    this._updStep("setting_22", true);
    for (const k of ["setting_12", "setting_13", "setting_14", "setting_15"]) this._updStep(k);
  }
}

/* ---- hot water -------------------------------------------------------------------- */
/* blue at lo, red at hi; gamma > 1 keeps the cool end blue */
function scaleColor(t, lo, hi, gamma) {
  if (t === null) return "#9aa0a6";
  const f = Math.max(0, Math.min(1, (t - lo) / ((hi - lo) || 1)));
  const g = Math.pow(f, gamma === undefined ? 1 : gamma);
  const a = [42, 86, 214], b = [214, 64, 43];
  return "rgb(" + a.map((x, i) => Math.round(x + (b[i] - x) * g)).join(",") + ")";
}
/* the bottom leans blue only when the top is warmer; equal ends stay one colour */
function bottomColor(top, bottom, lo, hi, maxGamma) {
  if (bottom === null) return "#9aa0a6";
  if (top === null || top <= bottom) return scaleColor(bottom, lo, hi);
  const max = maxGamma === undefined ? 3 : maxGamma;
  return scaleColor(bottom, lo, hi, 1 + (max - 1) * Math.min(1, (top - bottom) / 5));
}

class KlimadanN10cHotwaterCard extends KlimadanBase {
  static KEYS = ["setting_65", "vv", "vv_top", "vv_bund", "status", "setting_67", "setting_68"];

  _css() {
    return `.hw{display:flex;gap:18px;align-items:center;margin:6px 0 8px}
.hw svg{width:74px;flex:none}
.hw .big{font-size:38px;font-variant-numeric:tabular-nums;line-height:1.1}
.hw .sm{color:var(--secondary-text-color);font-size:14px;margin-top:4px}
.hw .sm span{cursor:pointer}`;
  }

  _body(L) {
    return `<div class="hd"><span>${this._config.title || L.hotwater}</span>` +
      `<span style="display:flex;gap:10px;align-items:center"><span class="badge" hidden>${L.on_hw}</span>` +
      `<button class="tg" data-act="toggle" data-key="setting_65" title="${L.hotwater}"><span class="kn"><ha-icon icon="mdi:power-off"></ha-icon></span></button></span></div>` +
      `<div class="bd"><div class="hw">` +
      `<svg viewBox="0 0 74 130"><defs><linearGradient id="kTank" x1="0" x2="0" y1="0" y2="1">` +
      `<stop offset="0" class="ct"/><stop offset="1" class="cb"/></linearGradient></defs>` +
      `<rect x="4" y="4" width="66" height="122" rx="22" fill="url(#kTank)" stroke="var(--secondary-text-color)" stroke-width="3"/>` +
      `</svg><div><div class="big" data-k="vv" data-r="vv">\u2013</div>` +
      `<div class="sm"><span data-k="vv_top">${L.top} <b data-r="vv_top">\u2013</b></span> \u00b7 ` +
      `<span data-k="vv_bund">${L.bund} <b data-r="vv_bund">\u2013</b></span></div></div></div>` +
      this._stepRow("setting_67", L.s67) + this._stepRow("setting_68", L.s68) + `</div>`;
  }

  _update() {
    this._q('[data-r="vv"]').textContent = this._temp("vv");
    this._q('[data-r="vv_top"]').textContent = this._temp("vv_top");
    this._q('[data-r="vv_bund"]').textContent = this._temp("vv_bund");
    const top = this._num("vv_top") ?? this._num("vv");
    const bottom = this._num("vv_bund") ?? this._num("vv");
    const stop = this._num("setting_68") ?? 60;
    this._q(".ct").setAttribute("stop-color", scaleColor(top, 10, stop));
    this._q(".cb").setAttribute("stop-color", bottomColor(top, bottom, 10, stop));
    const st = this._st("status");
    this._q(".badge").hidden = !(st && st.state === "brugsvand");
    this._updToggle("setting_65");
    this._updStep("setting_67");
    this._updStep("setting_68");
  }
}

/* ---- alarms ----------------------------------------------------------------------- */
class KlimadanN10cAlarmCard extends KlimadanBase {
  static KEYS = ["alarm_aktiv", "alarmlog", "nulstil_alarmer", "hent_alarmlog", "slet_alarmlog"];

  static getConfigElement() {
    return document.createElement("klimadan-n10c-language-card-editor");
  }

  _css() {
    return `.act{border-radius:8px;padding:10px 12px;margin:6px 0 4px}
.act.bad{background:rgba(219,68,55,.12);border-left:4px solid var(--error-color)}
.act.ok{padding:2px 0 4px;color:var(--secondary-text-color)}
.act:empty{display:none}
.act ul{margin:4px 0 8px;padding-left:18px}
.note{font-size:12px;color:var(--secondary-text-color)}
.lg{width:100%;border-collapse:collapse;font-size:14px}
.lg td{padding:4px 0;border-top:1px solid var(--divider-color,rgba(127,127,127,.2))}
.lg td.tm{width:7.5em;color:var(--secondary-text-color);font-variant-numeric:tabular-nums}
.lg td.msg{color:var(--secondary-text-color)}
.lh{display:flex;justify-content:space-between;align-items:center;gap:8px}
.lh .bt{display:flex;gap:6px}`;
  }

  _body(L) {
    return `<div class="hd"><span>${this._config.title || L.alarms}</span></div>` +
      `<div class="bd"><div class="act" data-k="alarm_aktiv"></div>` +
      `<div class="lh"><h4 data-k="alarmlog">${L.log}</h4><span class="bt">` +
      `<button class="btn" data-act="press" data-key="hent_alarmlog">${L.fetch}</button>` +
      `<button class="btn warn" data-act="press" data-key="slet_alarmlog"` +
      ` data-confirm="${esc(L.confirm_clear)}">${L.clear}</button></span></div>` +
      `<table class="lg"></table></div>`;
  }

  /* Reads the history from the heat pump when the card is shown: at most once every
   * AUTO_READ_MS per browser, since each read is ~10 quiet windows on the bus and every
   * open dashboard would otherwise ask for it. */
  _autoRead() {
    if (this._autoDone || !this._ids.hent_alarmlog) return;
    const log = this._st("alarmlog");
    if (!log || log.state === "unavailable") return;
    this._autoDone = true;
    const key = "klimadan-n10c-alarmlog-read:" + this._ids.hent_alarmlog;
    let last = 0;
    try { last = parseInt(localStorage.getItem(key) || "0", 10); } catch (e) { }
    const hasLog = log.attributes && log.attributes.entries;
    if (hasLog && Date.now() - last < KlimadanN10cAlarmCard.AUTO_READ_MS) return;
    try { localStorage.setItem(key, String(Date.now())); } catch (e) { }
    this._reading = true;
    this._call("button", "press", "hent_alarmlog").finally(() => {
      this._reading = false;
      this._render();
    });
  }

  _act(act, key, el) {
    if (act === "press" && (key === "hent_alarmlog" || key === "slet_alarmlog")) {
      if (el.dataset.confirm && !window.confirm(el.dataset.confirm)) return;
      el.disabled = true;
      this._reading = true;
      this._render();
      this._call("button", "press", key).finally(() => {
        el.disabled = false;
        this._reading = false;
        this._render();
      });
      return;
    }
    super._act(act, key, el);
  }

  _update(L) {
    this._autoRead();
    const a = this._st("alarm_aktiv"), box = this._q(".act");
    const lang = this._config.language;
    const names = (a && a.attributes &&
      ((lang && a.attributes["alarmer_" + lang]) || a.attributes.alarmer)) || [];
    const on = !!a && a.state === "on";
    const known = !!a && a.state !== "unavailable" && a.state !== "unknown";
    const key = (on ? "1" : known ? "0" : "-") + names.join("|") + this._lang();
    if (key !== this._actKey) {          /* keeps the reset button stable */
      this._actKey = key;
      box.className = "act " + (on ? "bad" : "ok");
      box.innerHTML = on ?
        `<b>${names.length} ${L.active}</b><ul>${names.map(n => `<li>${esc(n)}</li>`).join("")}</ul>` +
        `<button class="btn warn" data-act="press" data-key="nulstil_alarmer"` +
        ` data-confirm="${esc(L.confirm_reset)}">${L.reset}</button>` +
        `<div class="note">${L.reset_note}</div>` :
        (known ? esc(L.no_alarm) : "");
    }
    const log = this._st("alarmlog");
    const entries = log && log.attributes &&
      ((lang && log.attributes["entries_" + lang]) || log.attributes.entries);
    const msg = t => `<tr><td class="msg" colspan="2">${t}</td></tr>`;
    const rows = this._reading && !(entries && entries.length) ? msg(L.reading) :
      !entries ? msg(L.not_read) : !entries.length ? msg(L.empty) :
      entries.map(e => `<tr><td class="tm">${esc(e.time)}</td><td>${esc(e.text)}</td></tr>`).join("");
    const lg = this._q(".lg");
    if (lg.innerHTML !== rows) lg.innerHTML = rows;
  }
}
KlimadanN10cAlarmCard.AUTO_READ_MS = 10 * 60 * 1000;

/* ---- the heat pump's three week calendars ------------------------------------------
 * sensor calendar_1..3 (sensor.py CalendarSensor): the state is today's hours and the
 * attributes hold all 7 days - monday..sunday as "00-03, 20-23", `masks` as 7 hour
 * masks (Monday first, bit h = hour h, weekcal.py) - and `calendars_in_use`, the
 * heat pump's "Benyt kalenderindstillinger" (setting_35): the calendars act only while
 * it is on. Dragging paints hours; *Save* writes each changed day once with the
 * integration's set_calendar_day action, which makes the bridge write the day ('D' 65)
 * and read it back. The display's calendar screen can change the same calendars. */
const CAL_DAYS = ["monday", "tuesday", "wednesday", "thursday", "friday", "saturday", "sunday"];

/* hour mask -> "00-03, 20-23" (weekcal.format_hours); 0 -> "" */
function calHours(mask) {
  const out = [];
  let h = 0;
  while (h < 24) {
    if ((mask >>> h) & 1) {
      const from = h;
      while (h + 1 < 24 && (mask >>> (h + 1)) & 1) h++;
      out.push(from === h ? String(from).padStart(2, "0")
        : String(from).padStart(2, "0") + "-" + String(h).padStart(2, "0"));
    }
    h++;
  }
  return out.join(", ");
}

class KlimadanN10cCalendarCard extends KlimadanBase {
  static KEYS = ["calendar_1", "calendar_2", "calendar_3", "setting_35", "laes_kalendere"];

  setConfig(config) {
    if (config.calendar !== undefined && ![1, 2, 3].includes(config.calendar)) {
      throw new Error("calendar: 1, 2 or 3");
    }
    this._sel = null;
    this._edit = null;              /* 7 masks being edited, null = the board's */
    this._paint = null;             /* while dragging: the bit painted into a cell */
    super.setConfig(config);
  }

  get _cal() { return this._sel || this._config.calendar || 1; }

  getCardSize() { return 6; }

  static getConfigElement() {
    return document.createElement("klimadan-n10c-calendar-card-editor");
  }

  /* the 7 masks of the shown calendar, or null while the bridge has not read it */
  _masks() {
    const s = this._st("calendar_" + this._cal), m = s && s.attributes && s.attributes.masks;
    if (!Array.isArray(m) || m.length !== 7) return null;
    return m.map(v => (v === null || v === undefined ? null : v >>> 0));
  }

  /* days whose painted hours differ from the heat pump's */
  _dirty() {
    const base = this._masks(), edit = this._edit;
    if (!base || !edit) return [];
    const out = [];
    for (let d = 0; d < 7; d++) if (base[d] !== null && edit[d] !== base[d]) out.push(d);
    return out;
  }

  _css() {
    /* the calendar's accents use HA's active state colour chain, like the
     * toggles (golden in HA's default theme), not --primary-color */
    return `.cals{display:flex;gap:6px;margin:4px 0 10px}
.cals .btn{flex:1;min-width:0;padding:5px 3px;font-size:12px;line-height:1.2}
.cals .btn.sel{border-color:var(--cal-accent,var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color))));color:var(--cal-accent,
  var(--state-switch-active-color,var(--state-active-color,var(--primary-color))));
  font-weight:500}
.cw{overflow-x:auto;padding-bottom:2px}
table.cal{border-collapse:separate;border-spacing:2px;width:100%;table-layout:fixed}
table.cal th{font-size:10px;font-weight:400;color:var(--secondary-text-color);padding:0;
  font-variant-numeric:tabular-nums}
table.cal th.d,table.cal td.d{width:2.7em;padding-right:4px;font-size:12px;
  color:var(--secondary-text-color);white-space:nowrap;text-align:left}
table.cal tr.today td.d{color:var(--primary-text-color);font-weight:500}
table.cal td.h{height:16px;border-radius:3px;background:var(--divider-color,rgba(127,127,127,.28));
  cursor:pointer;touch-action:none}
table.cal td.h.on{background:var(--cal-accent,var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color))))}
table.cal td.h.dirty{outline:2px solid var(--cal-accent,var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color))));outline-offset:-2px}
table.cal td.h.unknown{cursor:default;opacity:.4;background:repeating-linear-gradient(45deg,
  var(--divider-color,rgba(127,127,127,.5)) 0 2px,transparent 2px 6px)}
.cbar{display:flex;align-items:center;gap:8px;flex-wrap:wrap;margin-top:10px}
.cbar .info{font-size:12px;color:var(--secondary-text-color)}
.cnote{font-size:12px;color:var(--secondary-text-color);margin-top:6px;line-height:1.4}
.cnote.warn{color:var(--warning-color,#e0a43a)}`;
  }

  _body(L) {
    return `<div class="hd"><span>${this._config.title || L.calendar}</span>` +
      `<button class="tg" data-act="toggle" data-key="setting_35" title="${L.cal_use}"><span class="kn"><ha-icon icon="mdi:power-off"></ha-icon></span></button></div>` +
      `<div class="bd"><div class="cals">` +
      [1, 2, 3].map(n => `<button class="btn" data-act="cal" data-cal="${n}">${L["cal_s" + n]}</button>`).join("") +
      `</div><div class="cw"><table class="cal"></table></div>` +
      `<div class="cbar"><button class="btn" data-act="save">${L.cal_save}</button>` +
      `<button class="btn" data-act="undo">${L.cal_undo}</button>` +
      `<button class="btn" data-act="press" data-key="laes_kalendere">${L.cal_read}</button>` +
      `<span class="info"></span></div><div class="cnote"></div></div>`;
  }

  _build(L) {
    super._build(L);
    const t = this._q("table.cal");
    t.addEventListener("pointerdown", ev => this._paintStart(ev));
    t.addEventListener("pointermove", ev => this._paintMove(ev));
    t.addEventListener("pointercancel", () => { this._paint = null; });
    window.addEventListener("pointerup", () => { this._paint = null; });
  }

  /* the hour cell under the pointer (a day that has not been read has none) */
  _cell(ev) {
    const td = ev.composedPath().find(n => n.dataset && n.dataset.h !== undefined);
    return td && !td.classList.contains("unknown") ? td : null;
  }

  _paintStart(ev) {
    const td = this._cell(ev), base = this._masks();
    if (!td || !base || this._saving) return;
    ev.preventDefault();
    const d = +td.dataset.d, h = +td.dataset.h;
    if (!this._edit) this._edit = base.slice();
    this._paint = !((this._edit[d] >>> h) & 1);
    this._setHour(d, h);
  }

  _paintMove(ev) {
    if (this._paint === null) return;
    const td = this._cell(ev);
    if (!td) return;
    const d = +td.dataset.d, h = +td.dataset.h;
    if (((this._edit[d] >>> h) & 1) === +this._paint) return;
    this._setHour(d, h);
  }

  /* paints one cell in place, so the grid is not rebuilt while the pointer drags */
  _setHour(d, h) {
    const m = this._edit[d] >>> 0, on = !!this._paint;
    this._edit[d] = on ? (m | (1 << h)) >>> 0 : (m & ~(1 << h)) >>> 0;
    const base = this._masks();
    const td = this._q(`td.h[data-d="${d}"][data-h="${h}"]`);
    if (td && base) {
      td.classList.toggle("on", on);
      td.classList.toggle("dirty", ((this._edit[d] >>> h) & 1) !== ((base[d] >>> h) & 1));
    }
    const grid = this._q("table.cal");
    if (grid) grid._h = null;      /* the DOM no longer matches the cached markup */
    this._syncBar(TEXT[this._lang()]);
  }

  _dayName(d) {
    /* 1 January 2024 was a Monday */
    return new Date(2024, 0, 1 + d).toLocaleDateString(this._locale(), { weekday: "short" });
  }

  _gridHtml() {
    const base = this._masks(), edit = this._edit;
    const today = (new Date().getDay() + 6) % 7;
    let h = `<tr><th class="d"></th>`;
    for (let hr = 0; hr < 24; hr++) {
      h += `<th>${hr % 3 ? "" : String(hr).padStart(2, "0")}</th>`;
    }
    h += "</tr>";
    for (let d = 0; d < 7; d++) {
      const b = base ? base[d] : null, m = edit ? edit[d] : b;
      h += `<tr class="${d === today ? "today" : ""}"><td class="d">${esc(this._dayName(d))}</td>`;
      for (let hr = 0; hr < 24; hr++) {
        if (b === null) {
          h += `<td class="h unknown" data-d="${d}" data-h="${hr}"></td>`;
        } else {
          const on = (m >>> hr) & 1, dirty = on !== ((b >>> hr) & 1);
          h += `<td class="h${on ? " on" : ""}${dirty ? " dirty" : ""}"` +
            ` data-d="${d}" data-h="${hr}"></td>`;
        }
      }
      h += "</tr>";
    }
    return h;
  }

  _syncBar(L) {
    const dirty = this._dirty();
    const save = this._q('[data-act="save"]'), undo = this._q('[data-act="undo"]');
    if (save) save.disabled = !dirty.length || !!this._saving;
    if (undo) undo.disabled = !dirty.length || !!this._saving;
    const info = this._q(".info");
    if (!info) return;
    if (this._saving) {
      info.textContent = L.cal_saving
        .replace("{n}", this._saving.day).replace("{m}", this._saving.of);
    } else if (dirty.length) {
      info.textContent = (dirty.length === 1 ? L.cal_changed_one : L.cal_changed)
        .replace("{n}", dirty.length);
    } else {
      const base = this._masks();
      const today = base ? calHours(base[(new Date().getDay() + 6) % 7]) || L.cal_none : "";
      info.textContent = today ? L.cal_today + " " + today : "";
    }
  }

  /* Reads the calendars when the card meets them unread: each read is 21 quiet
   * windows on the bus, so at most once every AUTO_READ_MS per browser. */
  _autoRead() {
    if (this._autoDone || !this._ids.laes_kalendere) return;
    if (this._masks()) { this._autoDone = true; return; }
    const s = this._st("calendar_" + this._cal);
    if (!s || s.state === "unavailable" || s.state === "unknown") return;
    this._autoDone = true;
    const key = "klimadan-n10c-calendar-read:" + this._ids.laes_kalendere;
    let last = 0;
    try { last = parseInt(localStorage.getItem(key) || "0", 10); } catch (e) { }
    if (Date.now() - last < KlimadanN10cCalendarCard.AUTO_READ_MS) return;
    try { localStorage.setItem(key, String(Date.now())); } catch (e) { }
    this._call("button", "press", "laes_kalendere");
  }

  _act(act, key, el) {
    if (act === "cal") {
      const n = parseInt(el.dataset.cal, 10);
      if (n === this._cal || this._saving) return;
      if (this._dirty().length && !window.confirm(TEXT[this._lang()].cal_discard)) return;
      this._sel = n;
      this._edit = null;
      this._paint = null;
      this._render();
      return;
    }
    if (act === "save") { this._save(); return; }
    if (act === "undo") { this._edit = null; this._paint = null; this._render(); return; }
    /* the heat pump starts following the calendars: ask first, as the bridge's page does */
    if (act === "toggle" && key === "setting_35") {
      const s = this._st(key);
      if (s && s.state !== "on" && !window.confirm(TEXT[this._lang()].cal_use_confirm)) return;
    }
    super._act(act, key, el);
  }

  /* One set_calendar_day per changed day: the bridge writes that day ('D' 65) and reads
   * it back, so the card never shows an unconfirmed calendar. */
  async _save() {
    const days = this._dirty();
    if (!days.length || this._saving) return;
    const cal = this._cal, masks = this._edit.slice();
    this._q(".err").textContent = "";
    const data = { calendar: cal };
    const entry = this._configEntry();
    if (entry) data.config_entry_id = entry;
    this._saving = { day: 1, of: days.length };
    for (const d of days) {
      this._render();
      try {
        await this._hass.callService(DOMAIN, "set_calendar_day",
          Object.assign({ day: CAL_DAYS[d], hours: calHours(masks[d]) }, data));
      } catch (err) {
        this._q(".err").textContent = (err && err.message) || String(err);
        this._saving = null;
        this._render();
        return;
      }
      this._saving = { day: this._saving.day + 1, of: days.length };
    }
    this._saving = null;
    this._edit = null;
    this._render();
  }

  /* with more than one bridge, write through the one this card reads */
  _configEntry() {
    const id = this._ids["calendar_" + this._cal];
    const e = id && this._hass.entities && this._hass.entities[id];
    if (e && e.config_entry_id) return e.config_entry_id;
    const dev = this._device && this._hass.devices && this._hass.devices[this._device];
    const ce = dev && dev.config_entries;
    return ce && ce.length === 1 ? ce[0] : null;
  }

  _update(L) {
    this._autoRead();
    this._updToggle("setting_35");
    for (const n of [1, 2, 3]) {
      const b = this._q(`.cals [data-cal="${n}"]`);
      if (b) b.classList.toggle("sel", n === this._cal);
    }
    const grid = this._q("table.cal");
    const html = this._gridHtml();
    if (grid._h !== html) { grid._h = html; grid.innerHTML = html; }
    this._syncBar(L);
    const s = this._st("calendar_" + this._cal);
    const a = (s && s.attributes) || {};
    let note = L.cal_hint, warn = false;
    if (!this._masks()) {
      note = L.cal_not_read + " " + L.cal_hint;
    } else if (a.calendars_in_use === false) {
      note = L.cal_off;              /* the calendars do nothing while it is off */
      warn = true;
    }
    const el = this._q(".cnote");
    el.textContent = note;
    el.classList.toggle("warn", warn);
  }
}
KlimadanN10cCalendarCard.AUTO_READ_MS = 30 * 60 * 1000;

/* ---- electricity use and cost per day / week / year / chosen range --------------------
 * One card; the period is picked in its header (Dag / Uge / Aar / Periode). Periode
 * shows two date fields (from, to; both days included). Config: `period:
 * day|week|year|range` is the one it opens with (default day), `days` the length of
 * the range it starts with (default 14, ending today).
 * Read from Home Assistant's long-term statistics (recorder websocket), not from the
 * live states: Elforbrug (energy_el, total_increasing kWh), Varmeenergi (energy_heat)
 * and the yearly cost (cost_year, a total with last_reset each 1 January, so its
 * statistics sum runs on and any period's change is that period's cost). The periods
 * start at local midnight in the browser's time zone, weeks from Monday. The bars come
 * from the hourly/daily/monthly statistics (a range: hours up to 2 days, days up to
 * 62, else months); the bar of the running hour/day/month is the period total minus
 * the finished bars, as the long-term statistics hold only finished hours. Compared
 * with the period before it (yesterday, last week, last year, or the same number of
 * days before the range). Read again every 5 minutes. */
const USAGE_PERIODS = ["day", "week", "year", "range"];

function ymd(d) {
  return `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, "0")}-${String(d.getDate()).padStart(2, "0")}`;
}

function parseYmd(s) {
  const m = /^(\d{4})-(\d{2})-(\d{2})$/.exec(s || "");
  return m ? new Date(+m[1], +m[2] - 1, +m[3]) : null;
}

class KlimadanN10cUsageCard extends KlimadanBase {
  static KEYS = ["energy_el", "energy_heat", "cost_year", "energy_el_varme",
    "energy_el_brugsvand", "el_power", "ude"];

  setConfig(config) {
    if (config.period !== undefined && !USAGE_PERIODS.includes(config.period)) {
      throw new Error("period: day, week, year or range");
    }
    if (config.days !== undefined && !(config.days >= 1)) throw new Error("days: 1 or more");
    this._sel = null;
    this._range = null;
    super.setConfig(config);
  }

  get _period() { return this._sel || this._config.period || "day"; }

  getCardSize() { return 5; }

  static getConfigElement() {
    return document.createElement("klimadan-n10c-usage-card-editor");
  }

  /* the chosen range; default the last `days` days up to today */
  _rangeDays() {
    if (!this._range) {
      const to = new Date(), from = new Date(to);
      from.setDate(from.getDate() - Math.round(this._config.days || 14) + 1);
      this._range = { from: ymd(from), to: ymd(to) };
    }
    return this._range;
  }

  /* start/end of the period, the bar size and bar starts (+ end), the period before */
  _span() {
    const p = this._period, now = new Date();
    const today = new Date(now.getFullYear(), now.getMonth(), now.getDate());
    let start, end, gran;
    if (p === "range") {
      const r = this._rangeDays();
      start = parseYmd(r.from);
      end = parseYmd(r.to);
      end.setDate(end.getDate() + 1);
    } else {
      start = new Date(today);
      if (p === "week") start.setDate(start.getDate() - (start.getDay() + 6) % 7);
      if (p === "year") start.setMonth(0, 1);
      end = new Date(start);
      if (p === "day") end.setDate(end.getDate() + 1);
      else if (p === "week") end.setDate(end.getDate() + 7);
      else end.setFullYear(end.getFullYear() + 1);
    }
    const days = Math.round((end - start) / 864e5);
    gran = p === "day" ? "hour" : p === "week" ? "day" : p === "year" ? "month" :
      days <= 2 ? "hour" : days <= 62 ? "day" : "month";
    const starts = [new Date(start)];
    for (;;) {
      const d = new Date(starts[starts.length - 1]);
      if (gran === "hour") d.setHours(d.getHours() + 1);
      else if (gran === "day") d.setDate(d.getDate() + 1);
      else d.setMonth(d.getMonth() + 1, 1);
      if (d >= end) break;
      starts.push(d);
    }
    starts.push(new Date(end));
    const prevStart = new Date(start);
    if (p === "year") prevStart.setFullYear(prevStart.getFullYear() - 1);
    else prevStart.setDate(prevStart.getDate() - days);
    return { p, start, end, days, gran, starts, n: starts.length - 1, prevStart, prevEnd: start };
  }

  _css() {
    return `.hd{flex-wrap:wrap;row-gap:6px}
.sub{font-size:13px;color:var(--secondary-text-color);padding:2px 16px 0;display:flex;justify-content:space-between;gap:8px}
.hd .seg button{font-size:13px;padding:3px 9px}
.rng{display:flex;align-items:center;gap:6px;flex-wrap:wrap;padding:8px 16px 0;font-size:13px;color:var(--secondary-text-color)}
.rng input{font:inherit;font-size:13px;color:var(--primary-text-color);background:var(--secondary-background-color,rgba(127,127,127,.08));
  border:1px solid var(--divider-color,rgba(127,127,127,.35));border-radius:6px;padding:3px 6px;color-scheme:light dark}
.reads{grid-template-columns:repeat(auto-fit,minmax(110px,1fr))}
.rd .v small{font-size:13px;color:var(--secondary-text-color);margin-left:2px}
.rd .v2{font-size:12px;color:var(--secondary-text-color);margin-top:1px}
/* the electricity accents use HA's active state colour chain, like the
 * toggles and calendar (golden in HA's default theme), not the blue
 * --energy-grid-consumption-color/--primary-color */
.rd.el .v{color:var(--state-switch-active-color,var(--state-active-color,var(--primary-color)))}
.rd.co .v{color:var(--success-color,#43a047)}
.ch{display:flex;justify-content:space-between;align-items:center;margin:4px 0 2px}
.ch h4{margin:0}
.seg{display:inline-flex;border:1px solid var(--divider-color,rgba(127,127,127,.35));border-radius:6px;overflow:hidden}
.seg button{border:0;background:none;color:var(--secondary-text-color);font:inherit;font-size:12px;padding:2px 10px;cursor:pointer}
.seg button.on{background:var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color)));color:var(--text-primary-color,#fff)}
.seg[hidden]{display:none}
.bars{display:flex;align-items:flex-end;gap:2px;height:110px;margin-top:6px;
  border-bottom:1px solid var(--divider-color,rgba(127,127,127,.35))}
.bars .b{flex:1;height:100%}
.bars .b .wrap{position:relative;display:block;width:100%;height:100%}
.bars .b .wrap i{position:absolute;bottom:0;left:0;right:0;display:block;min-height:1px;
  border-radius:3px 3px 0 0;background:var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color)));opacity:.9}
.bars.cost .b .wrap i{background:var(--success-color,#43a047)}
.bars .b .wrap i.sg{border-radius:0}
.bars .b .wrap i.sg.top{border-radius:3px 3px 0 0}
.bars .b .wrap i.sg.h{background:var(--klimadan-heating-color,var(--success-color,#43a047))}
.bars .b .wrap i.sg.w{background:var(--klimadan-hotwater-color,#3d8fd1)}
.bars .b.now .wrap i{opacity:1}
.bars .b.fut .wrap i{background:none}
.bars-wrap{position:relative}
.bars .b.hov i{opacity:1;outline:1px solid var(--state-switch-active-color,
  var(--state-active-color,var(--primary-color)));outline-offset:1px}
.btip{position:absolute;top:2px;transform:translateX(-50%);background:var(--card-background-color,#fff);
  border:1px solid var(--divider-color,rgba(127,127,127,.35));border-radius:8px;padding:4px 8px;
  font-size:12px;color:var(--primary-text-color);pointer-events:none;white-space:nowrap;z-index:2;
  box-shadow:0 2px 8px rgba(0,0,0,.25)}
.btip[hidden]{display:none}
.btip .tm{color:var(--secondary-text-color);font-size:11px;margin-bottom:1px}
.btip>b{display:block;font-weight:500;font-variant-numeric:tabular-nums}
.btip .r{display:flex;align-items:center;gap:5px;line-height:1.5}
.btip .r i{width:7px;height:7px;border-radius:50%;flex:none}
.btip .r i.h{background:var(--klimadan-heating-color,var(--success-color,#43a047))}
.btip .r i.w{background:var(--klimadan-hotwater-color,#3d8fd1)}
.btip .r b{margin-left:auto;font-weight:500;font-variant-numeric:tabular-nums}
.split{display:flex;gap:14px;flex-wrap:wrap;font-size:13px;color:var(--secondary-text-color);margin-top:6px}
.split[hidden]{display:none}
.split .li{display:inline-flex;align-items:center;gap:5px}
.split .li i{width:8px;height:8px;border-radius:2px;flex:none}
.split .li i.h{background:var(--klimadan-heating-color,var(--success-color,#43a047))}
.split .li i.w{background:var(--klimadan-hotwater-color,#3d8fd1)}
.split b{font-weight:500;color:var(--primary-text-color);font-variant-numeric:tabular-nums}
.axis{display:flex;gap:2px;font-size:11px;color:var(--secondary-text-color);margin-top:3px}
.axis span{flex:1;text-align:center;white-space:nowrap;overflow:visible}
.prev{font-size:13px;color:var(--secondary-text-color);margin-top:10px;display:flex;justify-content:space-between;gap:8px;flex-wrap:wrap}
.prev b{font-weight:500;color:var(--primary-text-color)}`;
  }

  _body(L) {
    const p = this._period, sp = this._span();
    let rng = "";
    if (p === "range") {
      const r = this._rangeDays(), max = ymd(new Date());
      rng = `<div class="rng"><input type="date" class="fr" value="${r.from}" max="${max}"> \u2013 ` +
        `<input type="date" class="to" value="${r.to}" max="${max}"></div>`;
    }
    return `<div class="hd"><span>${esc(this._config.title || L.u_el)}</span>` +
      `<span class="seg per">` + USAGE_PERIODS.map(k =>
        `<button data-act="period" data-key="${k}"${k === p ? ' class="on"' : ""}>${L["u_p_" + k]}</button>`).join("") +
      `</span></div><div class="sub"><span class="rg"></span><span class="st" data-k="el_power"></span></div>` + rng +
      `<div class="bd"><div class="reads">` +
      `<div class="rd el" data-k="energy_el"><div class="l">${L.u_el}</div><div class="v" data-r="el">\u2013</div><div class="v2" data-r="el2"></div></div>` +
      `<div class="rd co" data-k="cost_year"><div class="l">${L.u_cost}</div><div class="v" data-r="cost">\u2013</div><div class="v2" data-r="cost2"></div></div>` +
      `<div class="rd" data-k="energy_heat"><div class="l">${L.u_heat}</div><div class="v" data-r="heat">\u2013</div></div>` +
      `</div><div class="ch"><h4>${L["u_per_" + sp.gran]}</h4>` +
      `<span class="seg md"><button data-act="mode" data-key="el"${this._mode !== "cost" ? ' class="on"' : ""}>kWh</button>` +
      `<button data-act="mode" data-key="cost"${this._mode === "cost" ? ' class="on"' : ""}></button></span></div>` +
      `<div class="bars-wrap"><div class="bars"></div><div class="axis"></div>` +
      `<div class="btip" hidden></div></div><div class="split" hidden></div><div class="prev"></div></div>`;
  }

  _build(L) {
    super._build(L);
    this._q("ha-card").addEventListener("change", ev => {
      const t = ev.composedPath()[0];
      if (t && t.matches && t.matches(".rng input")) this._rangeChanged();
    });
    const bars = this._q(".bars");
    this._barPointer(bars, ev => this._barHover(ev), () => this._barHoverEnd());
  }

  /* a new range from the date fields: from after to is swapped */
  _rangeChanged() {
    let from = this._q(".rng .fr").value, to = this._q(".rng .to").value;
    if (!parseYmd(from) || !parseYmd(to)) return;
    if (from > to) [from, to] = [to, from];
    if (this._range && this._range.from === from && this._range.to === to) return;
    this._range = { from, to };
    this._rebuild();
  }

  _rebuild() {
    this._data = null;            /* the old period's figures are not shown under the new one */
    this._barInfo = null;
    this._built = false;          /* labels and bar count change: build the card again */
    this._render();
  }

  _act(act, key, el) {
    if (act === "period") {
      if (key === this._period) return;
      this._sel = key;
      this._rebuild();
      return;
    }
    if (act !== "mode") { super._act(act, key, el); return; }
    this._mode = key;
    this.shadowRoot.querySelectorAll(".seg.md button").forEach(b => b.classList.toggle("on", b.dataset.key === key));
    this._draw();
  }

  async _fetch(key, sp) {
    const main = ["energy_el", "energy_heat", "cost_year"].map(k => this._ids[k]).filter(Boolean);
    const split = ["energy_el_varme", "energy_el_brugsvand"].map(k => this._ids[k]).filter(Boolean);
    const ids = [...new Set([...main, ...split])];
    if (!ids.length) return;
    const ws = msg => this._hass.callWS(msg);
    const total = (id, s, e) => ws({ type: "recorder/statistic_during_period", statistic_id: id,
      fixed_period: { start_time: s.toISOString(), end_time: e.toISOString() }, types: ["change"] })
      .then(r => r && r.change, () => null);
    const { starts, n } = sp;
    try {
      const [series, ...totals] = await Promise.all([
        ws({ type: "recorder/statistics_during_period", start_time: sp.start.toISOString(),
          end_time: sp.end.toISOString(), statistic_ids: ids, period: sp.gran, types: ["change"] }),
        ...main.flatMap(id => [total(id, sp.start, sp.end), total(id, sp.prevStart, sp.prevEnd)]),
        ...split.map(id => total(id, sp.start, sp.end)),
      ]);
      const at = t => {           /* the bar that holds time t; a month row may start before the range */
        if (t >= +sp.end) return -1;
        let j = 0;
        while (j + 1 < n && t >= +starts[j + 1]) j++;
        return j;
      };
      const totalOf = {};
      main.forEach((id, i) => { totalOf[id] = { now: totals[2 * i], prev: totals[2 * i + 1] }; });
      split.forEach((id, i) => { totalOf[id] = { now: totals[2 * main.length + i], prev: null }; });
      const data = {};
      ids.forEach(id => {
        const b = new Array(n).fill(0);
        for (const r of (series && series[id]) || []) {
          const t = typeof r.start === "number" ? r.start : Date.parse(r.start);
          const j = at(t);
          if (j >= 0 && r.change !== null && r.change !== undefined) b[j] += r.change;
        }
        const now = totalOf[id] ? totalOf[id].now : null;
        const prev = totalOf[id] ? totalOf[id].prev : null;
        /* the running bar: the period's total minus the finished bars */
        const cur = Date.now() >= +sp.start ? at(Date.now()) : -1;
        const rest = now === null || now === undefined ? 0 : now - b.reduce((a, x) => a + x, 0);
        if (cur >= 0 && rest > 0) b[cur] += rest;
        data[id] = { now, prev, bars: b, cur };
      });
      if (key !== this._periodKey) return;   /* another period was picked meanwhile */
      this._data = data;
      this._q(".err").textContent = "";
    } catch (err) {
      if (key === this._periodKey) this._q(".err").textContent = (err && err.message) || String(err);
    }
    this._draw();
  }

  _money(v, d) {
    const cur = (this._hass.config && this._hass.config.currency) || "";
    const l = this._locale();
    try {
      return v.toLocaleString(l, { style: "currency", currency: cur, minimumFractionDigits: d, maximumFractionDigits: d });
    } catch (e) {
      return this._fmt(v, d) + (cur ? " " + cur : "");
    }
  }

  _kwh(v) { return this._fmt(v, v >= 100 ? 0 : 1) + " kWh"; }

  /* Split each bar by the estimated electricity the two statuses used in the same
   * bar; in the cost view the parts are the cost of that electricity (the price is
   * the same across a bar, so the shares carry over). A bar with no split data takes
   * the period's share, so the segments still add up to the bar's value. */
  _splitBars(vals, varme, brugsvand) {
    let sumV = 0, sumB = 0;
    for (let i = 0; i < vals.length; i++) {
      sumV += Math.max(0, varme[i] || 0);
      sumB += Math.max(0, brugsvand[i] || 0);
    }
    const period = sumV + sumB;
    if (!(period > 0)) return null;
    const h = new Array(vals.length), w = new Array(vals.length);
    for (let i = 0; i < vals.length; i++) {
      const v = Math.max(0, vals[i] || 0);
      const a = Math.max(0, varme[i] || 0), b = Math.max(0, brugsvand[i] || 0);
      const t = a + b;
      const f = t > 0 ? a / t : sumV / period;
      h[i] = v * f;
      w[i] = v - h[i];
    }
    return { h, w };
  }

  _get(k) { return this._data && this._ids[k] ? this._data[this._ids[k]] : undefined; }

  _draw() {
    if (!this._built) return;
    this._barHoverEnd();
    const L = TEXT[this._lang()], sp = this._span(), p = sp.p, starts = sp.starts, n = sp.n;
    const el = this._get("energy_el"), co = this._get("cost_year"), he = this._get("energy_heat");
    const ok = x => x && x.now !== null && x.now !== undefined;
    const set = (r, html) => { const e = this._q(`[data-r="${r}"]`); if (e.innerHTML !== html) e.innerHTML = html; };
    set("el", ok(el) ? esc(this._fmt(el.now, el.now >= 100 ? 0 : 1)) + "<small>kWh</small>" : "\u2013");
    set("el2", ok(el) && ok(he) && el.now > 0 ? esc(L.u_cop.replace("{v}", this._fmt(he.now / el.now, 1))) : "");
    set("cost", ok(co) ? esc(this._money(co.now, co.now >= 1000 ? 0 : 2)) : "\u2013");
    set("cost2", ok(co) && ok(el) && el.now > 0 ? esc(this._money(co.now / el.now, 2) + "/kWh") :
      !this._ids.cost_year ? esc(L.u_noprice) : "");
    set("heat", ok(he) ? esc(this._fmt(he.now, he.now >= 100 ? 0 : 1)) + "<small>kWh</small>" : "\u2013");
    const seg = this._q(".seg.md");
    seg.hidden = !co;
    seg.querySelector('[data-key="cost"]').textContent =
      ((this._hass.config && this._hass.config.currency) || "").replace("DKK", "kr");
    const mode = this._mode === "cost" && co ? "cost" : "el", src = mode === "cost" ? co : el;
    const lang = this._locale();
    const d = (i, o) => starts[i].toLocaleDateString(lang, o);
    /* axis labels: about 8 over the width; every bar for a week or a year */
    const every = p === "week" || p === "year" ? 1 : sp.gran === "hour" ? 6 : Math.max(1, Math.ceil(n / 8));
    const lab = i => sp.gran === "hour" ? String(starts[i].getHours()).padStart(2, "0") :
      p === "week" ? d(i, { weekday: "short" }) :
      sp.gran === "day" ? d(i, { day: "numeric", month: "numeric" }) :
      p === "year" ? d(i, { month: "narrow" }) : d(i, { month: "short" });
    const tip = i => sp.gran === "hour" ? (p === "day" ? "" : d(i, { day: "numeric", month: "short" }) + " ") +
      String(starts[i].getHours()).padStart(2, "0") + ":00" :
      sp.gran === "day" ? d(i, { weekday: "long", day: "numeric", month: "short" }) :
      d(i, { month: "long", year: p === "year" ? undefined : "numeric" });
    const vals = src ? src.bars : new Array(n).fill(0);
    const elV = this._get("energy_el_varme"), elB = this._get("energy_el_brugsvand");
    const split = elV && elB && src ?
      this._splitBars(vals, elV.bars, elB.bars) : null;
    const cur = src ? src.cur : -1;
    const max = Math.max(...vals, 1e-9);
    const fmt = v => mode === "cost" ? this._money(v, 2) : this._kwh(v);
    const futOf = i => src ? (src.cur >= 0 ? i > src.cur : +starts[i] > Date.now()) : false;
    const bars = vals.map((v, i) => {
      const fut = futOf(i);
      const isCur = src && i === src.cur;
      const solid = fut ? 0 : Math.max(v, 0) / max * 100;
      const cls = "b" + (isCur ? " now" : "") + (fut ? " fut" : "");
      let segs = `<i style="height:${solid.toFixed(1)}%"></i>`;
      if (split && !fut) {
        const hPct = Math.max(0, split.h[i]) / max * 100;
        const wPct = Math.max(0, split.w[i]) / max * 100;
        if (hPct > 0 || wPct <= 0) {
          segs = `<i class="sg h${wPct > 0 ? "" : " top"}" style="height:${hPct.toFixed(1)}%;bottom:0"></i>`;
          if (wPct > 0) {
            segs += `<i class="sg w top" style="height:${wPct.toFixed(1)}%;bottom:${hPct.toFixed(1)}%"></i>`;
          }
        } else {
          segs = `<i class="sg w top" style="height:${wPct.toFixed(1)}%;bottom:0"></i>`;
        }
      }
      return `<div class="${cls}"><span class="wrap">` + segs + `</span></div>`;
    }).join("");
    this._barInfo = src ? { labels: vals.map((_, i) => tip(i)), values: vals, fmt,
      fut: vals.map((_, i) => futOf(i)),
      split: split ? { h: split.h, w: split.w } : null,
    } : null;
    const b = this._q(".bars");
    b.classList.toggle("cost", mode === "cost");
    if (b.innerHTML !== bars) b.innerHTML = bars;
    const axis = vals.map((_, i) => `<span>${i % every === 0 ? esc(lab(i)) : ""}</span>`).join("");
    const ax = this._q(".axis");
    if (ax.innerHTML !== axis) ax.innerHTML = axis;
    /* the whole period before */
    let prev = "";
    if (el && el.prev !== null && el.prev !== undefined) {
      const name = p === "range" ? L.u_prev_range.replace("{n}", sp.days) : L["u_prev_" + p];
      prev = `<span>${esc(name)}: <b>${esc(this._kwh(el.prev))}</b>` +
        (co && co.prev !== null && co.prev !== undefined ? ` \u00b7 <b>${esc(this._money(co.prev, co.prev >= 1000 ? 0 : 2))}</b>` : "") +
        `</span>`;
    }
    const pv = this._q(".prev");
    if (pv.innerHTML !== prev) pv.innerHTML = prev;
    /* the two colours of the split bars */
    const spl = this._q(".split");
    if (spl) {
      const show = !!split;
      spl.hidden = !show;
      const html = show ?
        `<span class="li"><i class="h"></i>${esc(L.heating)}</span>` +
        `<span class="li"><i class="w"></i>${esc(L.hotwater)}</span>` +
        `<span class="li">${esc(L.u_split_note)}</span>` : "";
      if (spl.innerHTML !== html) spl.innerHTML = html;
    }
  }

  /* the value of the bar under the pointer, in a small box over the chart */
  _barHover(ev) {
    const info = this._barInfo, bars = this._q(".bars");
    if (!info || !bars) return;
    const i = this._barAt(bars, ev.clientX), bar = bars.children[i];
    if (i < 0 || i >= info.values.length || info.fut[i]) {
      this._barHoverEnd();
      return;
    }
    bars.querySelectorAll(".b.hov").forEach(n => n.classList.remove("hov"));
    bar.classList.add("hov");
    const tip = this._q(".btip");
    if (!tip) return;
    tip.innerHTML = `<div class="tm">${esc(info.labels[i])}</div>` +
      `<b>${esc(info.fmt(info.values[i]))}</b>`;
    if (info.split) {
      const L = TEXT[this._lang()];
      tip.innerHTML += `<div class="r"><i class="h"></i>${esc(L.heating)}` +
        `<b>${esc(info.fmt(info.split.h[i]))}</b></div>` +
        `<div class="r"><i class="w"></i>${esc(L.hotwater)}` +
        `<b>${esc(info.fmt(info.split.w[i]))}</b></div>`;
    }
    this._placeTip(tip, bar, ev);
  }

  _barHoverEnd() {
    const tip = this._q(".btip");
    if (tip) tip.hidden = true;
    this.shadowRoot.querySelectorAll(".bars .b.hov").forEach(n => n.classList.remove("hov"));
  }

  _update(L) {
    const sp = this._span(), p = sp.p, s = sp.start;
    const lang = this._locale();
    const last = new Date(+sp.end - 1);
    const dm = x => x.toLocaleDateString(lang, { day: "numeric", month: "short" });
    this._q(".sub .rg").textContent = p === "day" ?
      s.toLocaleDateString(lang, { weekday: "long", day: "numeric", month: "long" }) :
      p === "week" ? L.u_week.replace("{n}", isoWeek(s)) + " \u00b7 " + dm(s) + " \u2013 " + dm(last) :
      p === "year" ? String(s.getFullYear()) :
      (sp.days === 1 ? dm(s) : dm(s) + " \u2013 " + dm(last)) +
        (s.getFullYear() !== new Date().getFullYear() || last.getFullYear() !== s.getFullYear() ? " " + last.getFullYear() : "") +
        " \u00b7 " + L.u_ndays.replace("{n}", sp.days);
    const pw = this._st("el_power");
    this._q(".sub .st").textContent = !pw || isNaN(parseFloat(pw.state)) ? "" :
      L.u_now + " " + this._fmt(parseFloat(pw.state), 0) + " W";
    /* fetch on the first render, every 5 minutes, and when the period changes or rolls over */
    const key = p + +s + "-" + +sp.end;
    if (key !== this._periodKey || (!this._fetching && Date.now() - (this._fetched || 0) > 300000)) {
      this._fetching = true;
      this._fetched = Date.now();
      this._periodKey = key;
      this._fetch(key, sp).finally(() => { if (this._periodKey === key) this._fetching = false; });
    }
  }

  _render() {
    super._render();
    /* cost_year is optional (only with a price entity) and el_power only adds the header */
    const w = this._q && this.shadowRoot && this._q(".warnmiss");
    if (w) {
      const missing = ["energy_el", "energy_heat"].filter(k => !this._ids[k]);
      w.textContent = missing.length ? TEXT[this._lang()].missing + ": " + missing.join(", ") + " (entities:)" : "";
    }
  }
}

function isoWeek(d) {
  const t = new Date(Date.UTC(d.getFullYear(), d.getMonth(), d.getDate()));
  t.setUTCDate(t.getUTCDate() + 4 - (t.getUTCDay() || 7));
  return Math.ceil(((t - Date.UTC(t.getUTCFullYear(), 0, 1)) / 86400000 + 1) / 7);
}

/* ---- a few values over the last hours ----------------------------------------------
 * Big live values on top, one line each, a legend and a tooltip under the pointer,
 * like the display's diagram page but with real history.
 *
 *   type: custom:klimadan-n10c-graph-card
 *   title: Centralvarme
 *   preset: heating|hotwater|brine|liquid   # optional, the series it opens with
 *   series:                                 # or pick them: keys or entities
 *     - oensket_fremloeb
 *     - key: varme_frem
 *       name: Freml\u00f8b
 *       color: "#3d8fd1"
 *     - entity: sensor.my_supply
 *   hours: 6                                # the window, default 6
 *
 * The lines come from the recorder's 5-minute statistics (the value sensors have
 * state_class measurement); a series without statistics falls back to the history. */
const GRAPH_PRESETS = {
  heating: ["oensket_fremloeb", "varme_frem", "varme_retur"],
  hotwater: ["vv_top", "vv_bund", "vv"],
  brine: ["brine_frem", "brine_retur"],
  liquid: ["system_frem", "sugeroer", "vaeske", "trykroer"],
};
/* the switches and settings under the graph, when `controls` is not given */
const GRAPH_CONTROLS = {
  heating: [
    { key: "setting_10" },
    { key: "oensket_fremloeb", color: "red" },
    { key: "setting_22", title: "Forskydning" },
  ],
  hotwater: [
    { key: "setting_65" },
    { key: "setting_67", title: "Start", color: "red" },
    { key: "setting_68", title: "Slut", color: "blue" },
  ],
};
/* chip colour per control row: named shortcuts or any CSS colour */
function chipColor(v) {
  if (!v) return null;
  const named = {
    red: "var(--error-color,#db4437)", blue: "var(--info-color,#2196f3)",
    green: "var(--success-color,#43a047)", orange: "var(--warning-color,#e0a43a)",
    primary: "var(--primary-color)",
  };
  return named[v] || v;
}
const GRAPH_COLORS = ["#f0a41c", "#3d8fd1", "#e0564a", "#a45fd0", "#3aa76d", "#8a8f98"];
const KGW = 400, KGH = 170, KGL = 34, KGR = 8, KGT = 8, KGB = 146;

function kgNiceStep(x) {
  const e = Math.pow(10, Math.floor(Math.log10(x)));
  const f = x / e;
  return (f <= 1 ? 1 : f <= 2 ? 2 : f <= 2.5 ? 2.5 : f <= 5 ? 5 : 10) * e;
}

/* a websocket timestamp: epoch seconds, milliseconds or an ISO string */
function kgMs(t) {
  if (typeof t === "number") return t < 1e12 ? t * 1000 : t;
  return Date.parse(t);
}

/* at most `max` points for a history series, ends kept */
function kgThin(pts, max) {
  if (pts.length <= max) return pts;
  const out = [], step = pts.length / max;
  for (let i = 0; i < pts.length; i += step) out.push(pts[Math.floor(i)]);
  out.push(pts[pts.length - 1]);
  return out;
}

const GRAPH_CSS = `
.hd{flex-wrap:wrap;row-gap:4px}
.ghd{display:flex;flex-wrap:wrap;gap:2px 18px;padding:8px 16px 0}
.gv{flex:1 1 0;min-width:78px}
.gv .v{font-size:27px;line-height:1.1;font-variant-numeric:tabular-nums;white-space:nowrap}
.gv .v .u{font-size:14px;margin-left:2px}
.gv .l{font-size:11px;color:var(--secondary-text-color);cursor:pointer;margin-top:2px;white-space:nowrap;
  overflow:hidden;text-overflow:ellipsis}
.gwrap{position:relative;margin-top:4px}
svg.g{display:block;width:100%;height:auto;touch-action:pan-y}
.gl{stroke:var(--divider-color,rgba(127,127,127,.35));stroke-width:.7;stroke-dasharray:2 3}
.ax{fill:var(--secondary-text-color);font-size:10px;font-variant-numeric:tabular-nums}
.ge{fill:var(--secondary-text-color);font-size:12px}
.gp path{fill:none;stroke-width:2;stroke-linejoin:round;stroke-linecap:round}
.hv{stroke:var(--secondary-text-color);stroke-width:.8;stroke-dasharray:3 3}
.gd{stroke:var(--card-background-color,#fff);stroke-width:1}
.gtip{position:absolute;top:2px;transform:translateX(-50%);background:var(--card-background-color,#fff);
  border:1px solid var(--divider-color,rgba(127,127,127,.35));border-radius:8px;padding:5px 8px;
  font-size:11px;color:var(--primary-text-color);pointer-events:none;white-space:nowrap;z-index:2;
  box-shadow:0 2px 8px rgba(0,0,0,.25)}
.gtip[hidden]{display:none}
.gtip .tm{color:var(--secondary-text-color);margin-bottom:2px;font-variant-numeric:tabular-nums}
.gtip .r{display:flex;align-items:center;gap:5px;line-height:1.5}
.gtip .r i{width:7px;height:7px;border-radius:50%;flex:none}
.gleg{display:flex;flex-wrap:wrap;gap:2px 8px;justify-content:center;padding:4px 6px 10px;font-size:11px}
.gleg .li{display:flex;align-items:center;gap:5px;cursor:pointer;white-space:nowrap}
.gleg .li i{width:9px;height:9px;border-radius:50%;flex:none}
.gleg b{font-weight:500}
.ctrls{padding:0 14px}
.ctrls:empty{display:none}
/* the icon chip: like HA's tile icon, a circle with the state colour at 20 % opacity */
.ctrls .rowc{display:flex;align-items:center;gap:12px;padding:10px 0;
  border-top:1px solid var(--divider-color,rgba(127,127,127,.2))}
.ctrls .rowc:first-child{border-top:0}
.ctrls .ic{position:relative;width:36px;height:36px;border-radius:50%;display:flex;align-items:center;
  justify-content:center;flex:none;color:var(--k-accent,var(--state-inactive-color))}
.ctrls .ic::before{content:"";position:absolute;inset:0;border-radius:50%;
  background:currentColor;opacity:.2;transition:background-color 180ms ease-in-out}
.ctrls .ic ha-icon{--mdc-icon-size:24px;position:relative}
.ctrls .ti{flex:1;font-size:15px;cursor:pointer;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.ctrls .val{font-size:15px;font-variant-numeric:tabular-nums;white-space:nowrap}
/* the toggle: like HA's control switch in the tile toggle feature — a 36 px
 * track at 20 % opacity with a half-width knob that slides the full way; both
 * colours are the feature colour, i.e. the entity's state colour (gold while
 * on in HA's default theme), not --primary-color. 36 px rather than the
 * feature's 42 px so it lines up with the 36 px icon chips beside it. */
.pwr{position:relative;height:36px;width:110px;border-radius:var(--feature-border-radius,
  var(--ha-card-features-border-radius,var(--ha-border-radius-lg,8px)));border:0;
  padding:0;box-sizing:border-box;cursor:pointer;flex:none;overflow:hidden;color:#fff;
  --control-switch-off-color:var(--state-inactive-color,#9e9e9e);
  --control-switch-on-color:var(--state-switch-on-color,var(--state-switch-active-color,
    var(--state-active-color,var(--primary-color))))}
.pwr::before{content:"";position:absolute;inset:0;border-radius:inherit;
  background:var(--control-switch-off-color);
  opacity:var(--control-switch-background-opacity,.2);
  transition:background-color 180ms ease-in-out,opacity 180ms ease-in-out}
.pwr .kn{position:absolute;top:0;left:0;bottom:0;width:50%;
  border-radius:inherit;
  background:var(--control-switch-off-color);
  display:flex;align-items:center;justify-content:center;
  transition:transform 180ms ease-in-out,background-color 180ms ease-in-out}
.pwr .kn ha-icon{--mdc-icon-size:20px}
.pwr.on::before{background:var(--control-switch-on-color)}
.pwr.on .kn{transform:translateX(100%);background:var(--control-switch-on-color)}
.pwr:disabled{opacity:.5;cursor:default}
.pwr:disabled::before{pointer-events:none}
.bd{padding:0 16px 6px}
.bd .err:empty,.bd .warnmiss:empty{margin:0}`;

class KlimadanN10cGraphCard extends KlimadanBase {
  static KEYS = [];

  setConfig(config) {
    if (config.series !== undefined && (!Array.isArray(config.series) || !config.series.length)) {
      throw new Error("series: a list of keys, entities or {key, name, color}");
    }
    if (config.preset !== undefined && !GRAPH_PRESETS[config.preset]) {
      throw new Error("preset: heating, hotwater, brine or liquid");
    }
    if (config.hours !== undefined && !(config.hours > 0)) {
      throw new Error("hours: a positive number");
    }
    if (config.controls !== undefined && config.controls !== false && !Array.isArray(config.controls)) {
      throw new Error("controls: a list of keys, entities or {key, title, icon, control, color}, or [] for none");
    }
    this._data = null;
    this._fetched = 0;
    this._fetching = false;
    this._key = null;
    this._token = (this._token || 0) + 1;
    super.setConfig(config);
  }

  get _hours() { return this._config.hours || 6; }

  getCardSize() { return 6 + (this._config ? this._controlDefs().length : 0); }

  /* the drawing scales with the width, so no fixed row count */
  getGridOptions() { return { columns: 12, rows: "auto", min_columns: 6 }; }

  static getConfigElement() {
    return document.createElement("klimadan-n10c-graph-card-editor");
  }

  _css() { return GRAPH_CSS; }

  _defs() {
    const list = this._config.series !== undefined ? this._config.series :
      GRAPH_PRESETS[this._config.preset || "heating"];
    return list.map((s, i) => {
      const o = typeof s === "string" ? { key: s } : (s || {});
      return {
        key: o.key, entity: o.entity, name: o.name,
        color: o.color || GRAPH_COLORS[i % GRAPH_COLORS.length],
      };
    });
  }

  /* the switches and settings under the graph: the preset's, or `controls:` */
  _controlDefs() {
    const c = this._config.controls;
    if (c === false) return [];
    let list;
    if (Array.isArray(c)) {
      list = c;
    } else {
      const preset = this._config.preset ||
        (this._config.series === undefined ? "heating" : null);
      list = (preset && GRAPH_CONTROLS[preset]) || [];
    }
    return list.map(s => {
      const o = typeof s === "string" ? { key: s } : (s || {});
      return {
        key: o.key, entity: o.entity, title: o.title, icon: o.icon,
        control: o.control, signed: o.signed, color: chipColor(o.color),
      };
    });
  }

  /* series index -> entity id, from a translation key or a given entity */
  _resolve() {
    const ids = {}, byKey = {}, want = this._config.device;
    for (const e of Object.values(this._hass.entities || {})) {
      if (e.platform !== DOMAIN || !e.translation_key) continue;
      if (want && e.device_id !== want) continue;
      if (!byKey[e.translation_key]) byKey[e.translation_key] = e.entity_id;
      if (!this._device) this._device = e.device_id;
    }
    this._defs().forEach((d, i) => {
      ids[i] = d.entity || byKey[d.key] || (this._config.entities || {})[d.key];
    });
    this._controlDefs().forEach((c, j) => {
      ids["c" + j] = c.entity || byKey[c.key] || (this._config.entities || {})[c.key];
    });
    return ids;
  }

  _unit(i) {
    const s = this._st(i);
    return (s && s.attributes.unit_of_measurement) || "";
  }

  _prec(i) {
    const s = this._st(i);
    const p = s && s.attributes.suggested_display_precision;
    return p === undefined || p === null ? 1 : p;
  }

  /* the entity name without the device prefix ("Varmepumpe Varme frem" ->
   * "Varme frem"); has_entity_name puts it there, the card's title already says it */
  _shortName(name) {
    const dev = this._deviceName();
    return dev && name.startsWith(dev + " ") ? name.slice(dev.length + 1) : name;
  }

  _nameOf(i) {
    const d = this._defs()[i], s = this._st(i);
    if (d.name) return d.name;
    return this._shortName((s && s.attributes.friendly_name) || d.key || "");
  }

  /* a value without a trailing ",0" (the screenshot's 45 next to 41,8) */
  _short(v, p) {
    const l = this._locale();
    return v.toLocaleString(l, { maximumFractionDigits: p === undefined || p === null ? 1 : p });
  }

  _controlType(c, j) {
    if (c.control) return c.control;
    const dom = ((this._ids["c" + j] || "").split(".")[0]);
    if (dom === "switch" || dom === "input_boolean") return "switch";
    if (dom === "number" || dom === "input_number") return "number";
    return "read";
  }

  _controlIcon(c, j) {
    if (c.icon) return c.icon;
    const icons = {
      setting_10: "mdi:radiator", setting_65: "mdi:water-boiler",
      setting_2: "mdi:transmission-tower", setting_3: "mdi:flash",
      setting_35: "mdi:calendar-clock",
    };
    if (icons[c.key]) return icons[c.key];
    const s = this._st("c" + j);
    if (s && s.attributes.device_class === "temperature") return "mdi:thermometer";
    if (s && s.attributes.device_class === "power") return "mdi:flash";
    return this._controlType(c, j) === "switch" ? "mdi:toggle-switch" : "mdi:gauge";
  }

  _controlSigned(c) {
    return c.signed !== undefined ? !!c.signed :
      ["setting_22", "setting_38", "setting_39"].includes(c.key);
  }

  _controlTitle(c, j) {
    if (c.title) return c.title;
    const s = this._st("c" + j);
    return this._shortName((s && s.attributes.friendly_name) || c.key ||
      this._ids["c" + j] || "");
  }

  _controlHtml(c, j) {
    const key = "c" + j, ctl = this._controlType(c, j);
    let right = `<span class="val" data-v="${key}" data-k="${key}">\u2013</span>`;
    if (ctl === "switch") {
      right = `<button class="pwr" data-act="toggle" data-key="${key}">` +
        `<span class="kn"><ha-icon icon="mdi:power-off"></ha-icon></span></button>`;
    } else if (ctl === "number") {
      right = `<span class="stp"><button data-act="down" data-key="${key}">\u2212</button>` +
        `<span class="v" data-v="${key}">\u2013</span><button data-act="up" data-key="${key}">+</button></span>`;
    }
    /* like HA: grey inactive icon chips, unless the row sets its own colour;
     * a switch's chip takes the state colour when it is on (_updPwr) */
    const accent = c.color || "var(--state-inactive-color)";
    return `<div class="rowc" data-c="${j}" style="--k-accent:${accent}"` +
      (c.color ? " data-fixed=\"1\"" : "") + `>` +
      `<span class="ic"><ha-icon icon="${esc(this._controlIcon(c, j))}"></ha-icon></span>` +
      `<span class="ti" data-k="${key}"></span><span class="ctl">${right}</span></div>`;
  }

  _updPwr(key) {
    const el = this._q(`.pwr[data-key="${key}"]`), s = this._st(key);
    if (!el) return;
    const on = !!s && s.state === "on", L = TEXT[this._lang()];
    const label = on ? L.g_off : L.g_on;
    el.classList.toggle("on", on);
    /* the knob's icon: power when on, power-off when off (ha-control-switch) */
    const icon = el.querySelector(".kn ha-icon");
    if (icon) icon.icon = on ? "mdi:power" : "mdi:power-off";
    el.title = label;
    el.setAttribute("aria-label", label);
    if (!el.dataset.busy) el.disabled = !s || s.state === "unavailable";
    /* the icon chip takes the state colour while on, like an active HA tile */
    const row = el.closest(".rowc");
    if (row && !row.dataset.fixed) {
      row.style.setProperty("--k-accent", s && s.state === "unavailable" ?
        "var(--state-unavailable-color,#db4437)" :
        on ? "var(--state-switch-active-color,var(--state-active-color,var(--primary-color)))" :
          "var(--state-inactive-color)");
    }
  }

  _updControl(c, j) {
    const key = "c" + j, s = this._st(key);
    const ti = this._q(`.ti[data-k="${key}"]`);
    if (ti) ti.textContent = this._controlTitle(c, j);
    const icon = this._controlIcon(c, j), ic = this._q(`.rowc[data-c="${j}"] ha-icon`);
    if (ic && ic.getAttribute("icon") !== icon) ic.setAttribute("icon", icon);
    const ctl = this._controlType(c, j);
    if (ctl === "switch") {
      this._updPwr(key);
    } else if (ctl === "number") {
      this._updStep(key, this._controlSigned(c));
    } else {
      const v = s && !isNaN(parseFloat(s.state)) ? parseFloat(s.state) : null;
      const unit = (s && s.attributes.unit_of_measurement) || "";
      const p = s && s.attributes.suggested_display_precision;
      const out = this._q(`.val[data-v="${key}"]`);
      if (out) out.textContent = v === null ? "\u2013" :
        this._fmt(v, p === undefined || p === null ? 1 : p) + (unit ? " " + unit : "");
    }
  }

  /* the toggle goes through the entity's own domain (an input_boolean too) */
  _act(act, key, el) {
    if (act !== "toggle") { super._act(act, key, el); return; }
    const s = this._st(key);
    if (!s || el.disabled) return;
    const dom = ((this._ids[key] || "").split(".")[0]) === "input_boolean" ?
      "input_boolean" : "switch";
    el.disabled = true;
    el.dataset.busy = "1";
    this._call(dom, s.state === "on" ? "turn_off" : "turn_on", key)
      .finally(() => { delete el.dataset.busy; this._render(); });
  }

  _body() {
    return `<div class="hd"><span class="ti"></span></div><div class="ghd"></div>` +
      `<div class="gwrap"><svg class="g" viewBox="0 0 ${KGW} ${KGH}">` +
      `<defs><clipPath id="kGClip"><rect x="${KGL}" y="${KGT}" width="${KGW - KGL - KGR}" height="${KGB - KGT}"/></clipPath></defs>` +
      `<g class="gg"></g><g class="gp" clip-path="url(#kGClip)"></g>` +
      `<g class="gh" style="display:none"><line class="hv" y1="${KGT}" y2="${KGB}"/><g class="ghdots"></g></g>` +
      `<text class="ge" x="${KGW / 2}" y="${(KGT + KGB) / 2}" text-anchor="middle"></text>` +
      `</svg><div class="gtip" hidden></div></div><div class="gleg"></div>` +
      `<div class="ctrls"></div>`;
  }

  _build(L) {
    super._build(L);
    this._q(".ghd").innerHTML = this._defs().map((d, i) =>
      `<div class="gv"><div class="v" style="color:${esc(d.color)}"><span data-v="${i}">\u2013</span>` +
      `<span class="u" data-u="${i}"></span></div><div class="l" data-k="${i}" data-lab="${i}"></div></div>`).join("");
    this._q(".gleg").innerHTML = this._defs().map((d, i) =>
      `<span class="li" data-k="${i}" style="color:${esc(d.color)}"><i style="background:${esc(d.color)}"></i>` +
      `<span><span data-n="${i}"></span>: <b data-l="${i}">\u2013</b></span></span>`).join("");
    this._q(".ctrls").innerHTML = this._controlDefs()
      .map((c, j) => this._controlHtml(c, j)).join("");
    const svg = this._q("svg.g");
    svg.addEventListener("pointermove", ev => this._hover(ev));
    svg.addEventListener("pointerleave", () => this._hoverEnd());
  }

  _update(L) {
    /* a preset names the card (Centralvarme, Brine ...), a custom series set does not */
    const preset = this._config.preset ||
      (this._config.series === undefined ? "heating" : null);
    this._q(".ti").textContent = this._config.title || (preset && L["g_" + preset]) ||
      this._deviceName() || "Klimadan Nordic 10C";
    this._defs().forEach((d, i) => {
      const s = this._st(i);
      const v = s && !isNaN(parseFloat(s.state)) ? parseFloat(s.state) : null;
      const unit = this._unit(i), p = this._prec(i);
      const ev = this._q(`[data-v="${i}"]`), eu = this._q(`[data-u="${i}"]`);
      if (ev) ev.textContent = v === null ? "\u2013" : this._short(v, p);
      if (eu) eu.textContent = v === null ? "" : unit;
      const en = this._q(`[data-n="${i}"]`);
      if (en) en.textContent = this._nameOf(i);
      const lab = this._q(`[data-lab="${i}"]`);
      if (lab) lab.textContent = this._nameOf(i);
      const el = this._q(`[data-l="${i}"]`);
      if (el) el.textContent = v === null ? "\u2013" : this._short(v, p) + (unit ? " " + unit : "");
    });
    this._controlDefs().forEach((c, j) => this._updControl(c, j));
    const ids = this._defs().map((_, i) => this._ids[i]);
    const key = ids.join(",") + "|" + this._hours;
    /* first render, a new series set, and every ~5 minutes: read the statistics again */
    if (!this._fetching && (key !== this._key || Date.now() - this._fetched > 4.5 * 60000)) {
      this._key = key;
      this._fetched = Date.now();
      this._fetching = true;
      this._load(ids, this._token).finally(() => { this._fetching = false; });
    }
  }

  _render() {
    if (!this._config || !this._hass) return;
    super._render();
    const w = this._q(".warnmiss");
    if (!w) return;
    const miss = [];
    this._defs().forEach((d, i) => {
      if (!this._ids[i]) miss.push(d.key || d.entity || "?");
    });
    this._controlDefs().forEach((c, j) => {
      if (!this._ids["c" + j]) miss.push(c.key || c.entity || "?");
    });
    w.textContent = miss.length ? TEXT[this._lang()].missing + ": " + miss.join(", ") : "";
  }

  /* 5-minute statistics first (one row per 5 min, a mean); the history for series
   * without them (a number or switch entity), thinned to what a card can draw */
  async _load(ids, token) {
    const want = ids.map((id, i) => ({ i, id })).filter(x => x.id);
    if (!want.length) return;
    const end = Date.now(), start = end - this._hours * 3600e3;
    const series = ids.map(() => []);
    const ws = msg => this._hass.callWS(msg);
    try {
      const res = await ws({
        type: "recorder/statistics_during_period",
        start_time: new Date(start).toISOString(),
        end_time: new Date(end).toISOString(),
        statistic_ids: want.map(x => x.id),
        period: "5minute",
        types: ["mean"],
      });
      for (const { i, id } of want) {
        for (const r of (res && res[id]) || []) {
          const v = parseFloat(r.mean), t = kgMs(r.start);
          if (isNaN(v) || isNaN(t)) continue;
          series[i].push({ t, v });
        }
      }
    } catch (err) { /* no recorder or no statistics: the history below */ }
    const missing = want.filter(x => !series[x.i].length);
    if (missing.length) {
      try {
        const res = await ws({
          type: "history/history_during_period",
          start_time: new Date(start).toISOString(),
          end_time: new Date(end).toISOString(),
          entity_ids: missing.map(x => x.id),
          minimal_response: true,
          no_attributes: true,
          significant_changes_only: false,
        });
        for (const { i, id } of missing) {
          const pts = [];
          for (const r of (res && res[id]) || []) {
            const v = parseFloat(r.s !== undefined ? r.s : r.state);
            const t = kgMs(r.lu !== undefined ? r.lu : r.last_updated);
            if (isNaN(v) || isNaN(t)) continue;
            pts.push({ t, v });
          }
          series[i] = kgThin(pts, 400);
        }
      } catch (err) { /* no recorder at all: the live value is the only point */ }
    }
    /* the live state as the last point, so the line reaches the current value */
    for (const { i, id } of want) {
      const s = this._hass.states[id];
      const v = s && !isNaN(parseFloat(s.state)) ? parseFloat(s.state) : null;
      if (v !== null && !series[i].some(p => Math.abs(p.t - end) < 120000)) {
        series[i].push({ t: end, v });
      }
      series[i].sort((a, b) => a.t - b.t);
    }
    if (!this._built || token !== this._token) return;
    this._data = { start, end, series };
    this._draw();
  }

  /* the time labels follow Home Assistant's 12/24-hour setting */
  _hm(t) {
    const l = this._locale();
    const f = this._hass.locale && this._hass.locale.time_format;
    const o = { hour: "2-digit", minute: "2-digit" };
    if (f === "12") o.hour12 = true;
    else if (f === "24") o.hour12 = false;
    return new Date(t).toLocaleTimeString(l, o);
  }

  _sx(t) { return KGL + (t - this._scale.start) / (this._scale.end - this._scale.start) * (KGW - KGL - KGR); }

  _sy(v) { return KGB - (v - this._scale.lo) / (this._scale.hi - this._scale.lo) * (KGB - KGT); }

  _draw() {
    if (!this._built) return;
    const d = this._data, L = TEXT[this._lang()];
    const gg = this._q(".gg"), gp = this._q(".gp"), ge = this._q(".ge");
    this._hoverEnd();
    if (!d || !d.series.some(s => s.length)) {
      gg.innerHTML = "";
      gp.innerHTML = "";
      ge.textContent = L.g_empty;
      return;
    }
    ge.textContent = "";
    const all = [];
    for (const s of d.series) for (const p of s) all.push(p.v);
    let lo = Math.min(...all), hi = Math.max(...all);
    if (hi - lo < 1e-9) { lo -= 1; hi += 1; }
    const step = kgNiceStep((hi - lo) / 4);
    lo = Math.floor(lo / step) * step;
    hi = Math.ceil(hi / step) * step;
    if (hi <= lo) hi = lo + step;
    this._scale = { start: d.start, end: d.end, lo, hi };
    const hm = t => this._hm(t);
    let grid = "";
    for (let v = lo; v <= hi + step * 1e-6; v += step) {
      const py = this._sy(v);
      grid += `<line class="gl" x1="${KGL}" x2="${KGW - KGR}" y1="${py.toFixed(1)}" y2="${py.toFixed(1)}"/>` +
        `<text class="ax" x="${KGL - 4}" y="${(py + 3).toFixed(1)}" text-anchor="end">${esc(this._fmt(v, 1))}</text>`;
    }
    /* an hourly label for a short window, five for a long one */
    const marks = [];
    if (this._hours <= 12) {
      const h = new Date(d.start);
      h.setMinutes(0, 0, 0);
      if (h < d.start) h.setHours(h.getHours() + 1);
      for (let t = +h; t <= d.end; t += 3600e3) marks.push(t);
    }
    if (!marks.length) for (let i = 0; i < 5; i++) marks.push(d.start + i / 4 * (d.end - d.start));
    for (const t of marks) {
      const px = this._sx(t);
      grid += `<text class="ax" x="${px.toFixed(1)}" y="${KGB + 14}" text-anchor="middle">${esc(hm(t))}</text>`;
    }
    gg.innerHTML = grid;
    let paths = "";
    d.series.forEach((pts, i) => {
      if (!pts.length) return;
      const color = esc(this._defs()[i].color);
      if (pts.length === 1) {           /* only the live value: a dot, not a line */
        paths += `<circle cx="${this._sx(pts[0].t).toFixed(1)}" cy="${this._sy(pts[0].v).toFixed(1)}"` +
          ` r="2" fill="${color}"/>`;
        return;
      }
      let dd = "", pen = false, last = 0;
      for (const p of pts) {
        if (pen && p.t - last > 20 * 60000) pen = false;  /* a gap: the bridge was away */
        dd += (pen ? "L" : "M") + this._sx(p.t).toFixed(1) + " " + this._sy(p.v).toFixed(1);
        pen = true;
        last = p.t;
      }
      paths += `<path d="${dd}" stroke="${color}"/>`;
    });
    gp.innerHTML = paths;
  }

  _hover(ev) {
    const d = this._data;
    if (!d || !this._scale || !d.series.some(s => s.length)) return;
    const rect = this._q("svg.g").getBoundingClientRect();
    if (!rect.width) return;
    const fx = (ev.clientX - rect.left) / rect.width * KGW;
    const f = Math.max(0, Math.min(1, (fx - KGL) / (KGW - KGL - KGR)));
    const t = d.start + f * (d.end - d.start), gx = this._sx(t);
    const hov = this._q(".gh");
    hov.style.display = "";
    const line = this._q(".hv");
    line.setAttribute("x1", gx.toFixed(1));
    line.setAttribute("x2", gx.toFixed(1));
    const rows = [];
    let dots = "";
    this._defs().forEach((def, i) => {
      const pts = d.series[i];
      if (!pts || !pts.length) return;
      let best = null;
      for (const p of pts) if (!best || Math.abs(p.t - t) < Math.abs(best.t - t)) best = p;
      if (!best || Math.abs(best.t - t) > 8 * 60000) return;
      dots += `<circle class="gd" cx="${this._sx(best.t).toFixed(1)}" cy="${this._sy(best.v).toFixed(1)}"` +
        ` r="2.6" fill="${esc(def.color)}"/>`;
      const unit = this._unit(i);
      rows.push(`<div class="r"><i style="background:${esc(def.color)}"></i>` +
        `${esc(this._nameOf(i))}: ${esc(this._short(best.v, this._prec(i)) + (unit ? " " + unit : ""))}</div>`);
    });
    this._q(".ghdots").innerHTML = dots;
    const tip = this._q(".gtip");
    if (!rows.length) { tip.hidden = true; return; }
    tip.hidden = false;
    tip.innerHTML = `<div class="tm">${esc(this._hm(t))}</div>` + rows.join("");
    tip.style.left = Math.max(6, Math.min(94, gx / KGW * 100)) + "%";
  }

  _hoverEnd() {
    const hov = this._q(".gh"), tip = this._q(".gtip");
    if (hov) hov.style.display = "none";
    if (tip) tip.hidden = true;
  }
}

function esc(s) {
  return String(s).replace(/[&<>"]/g, c => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c]));
}

/* ---- the editors (the card picker and the pencil icon) ----------------------------
 * Plain elements with native controls; every change fires config-changed, which is
 * how Home Assistant's editor listens. The YAML tab stays available as usual. */
const EDITOR_CSS = `
:host{display:block;padding:8px 0;color:var(--primary-text-color)}
.f{display:flex;flex-direction:column;gap:4px;margin-bottom:14px}
label{font-size:12px;color:var(--secondary-text-color)}
input,select{font:inherit;font-size:14px;color:var(--primary-text-color);
  background:var(--secondary-background-color,rgba(127,127,127,.1));
  border:1px solid var(--divider-color,rgba(127,127,127,.35));border-radius:6px;
  padding:8px 10px;width:100%;box-sizing:border-box;color-scheme:light dark}
input:focus,select:focus{outline:none;border-color:var(--primary-color)}
.hint,.note{font-size:11px;color:var(--secondary-text-color);margin-top:2px}
.chk{display:flex;align-items:center;gap:8px;font-size:14px}
.chk input{width:auto}
[hidden]{display:none}`;

class KlimadanN10cGraphCardEditor extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._config = {};
  }

  setConfig(config) {
    this._config = { ...config };
    if (!this._built) this._build();
    this._sync();
  }

  set hass(hass) {
    this._hass = hass;
    if (!this._built) this._build();
    this._sync();
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  _build() {
    this.shadowRoot.innerHTML = `<style>${EDITOR_CSS}</style><div class="form">` +
      `<div class="f"><label>Title</label>` +
      `<input class="title" type="text" placeholder="Default: the preset name"></div>` +
      `<div class="f"><label>Values</label><select class="preset">` +
      `<option value="heating">Centralvarme</option>` +
      `<option value="hotwater">Varmtvandsbeholder</option>` +
      `<option value="brine">Brine</option>` +
      `<option value="liquid">V\u00e6sker</option>` +
      `<option value="__custom__">Custom series (YAML)</option></select>` +
      `<div class="hint">A preset picks the series; custom series are edited in YAML.</div></div>` +
      `<div class="f"><label>Controls under the graph</label><select class="controls">` +
      `<option value="auto">Automatic (the preset's switches and settings)</option>` +
      `<option value="none">None</option>` +
      `<option value="custom">Custom list (YAML)</option></select>` +
      `<div class="hint">Automatic adds the switches and settings for the preset; ` +
      `a custom list is edited in YAML.</div></div>` +
      `<div class="f"><label>Window (hours)</label>` +
      `<input class="hours" type="number" min="1" step="1" placeholder="6"></div>` +
      `</div>`;
    this.shadowRoot.addEventListener("input", ev => {
      if (ev.target.classList.contains("hours") || ev.target.classList.contains("title")) {
        this._changed();
      }
    });
    this.shadowRoot.addEventListener("change", ev => {
      if (ev.target.classList.contains("preset")) {
        const custom = ev.target.value === "__custom__";
        const opt = this._q('option[value="__custom__"]');
        if (opt) opt.hidden = !custom && !this._hasSeries();
      }
      if (ev.target.classList.contains("controls")) {
        const custom = ev.target.value === "custom";
        const opt = this._q('option[value="custom"]');
        if (opt) opt.hidden = !custom && !this._hasControls();
      }
      this._changed(true);
    });
    this._built = true;
    this._sync();
  }

  _hasSeries() {
    return Array.isArray(this._config.series) && this._config.series.length > 0;
  }

  _hasControls() {
    return Array.isArray(this._config.controls) && this._config.controls.length > 0;
  }

  _sync() {
    if (!this._built) return;
    const custom = this._hasSeries();
    const preset = custom ? "__custom__" : (this._config.preset || "heating");
    const set = (sel, v) => {
      const el = this._q(sel);
      if (el && el.value !== v) el.value = v;
    };
    set(".title", this._config.title || "");
    set(".hours", this._config.hours === undefined ? "" : String(this._config.hours));
    set(".preset", preset);
    const opt = this._q('option[value="__custom__"]');
    if (opt) opt.hidden = !custom;
    const c = this._config.controls;
    const customControls = this._hasControls();
    const controls = c === false || (Array.isArray(c) && !c.length) ? "none" :
      customControls ? "custom" : "auto";
    set(".controls", controls);
    const copt = this._q('option[value="custom"]');
    if (copt) copt.hidden = !customControls;
  }

  _changed(now) {
    clearTimeout(this._t);
    const emit = () => {
      const cfg = { ...this._config };
      const preset = this._q(".preset").value;
      if (preset === "__custom__") {
        delete cfg.preset;
      } else {
        cfg.preset = preset;
        delete cfg.series;
      }
      const controls = this._q(".controls").value;
      if (controls === "none") cfg.controls = [];
      else if (controls === "auto") delete cfg.controls;
      else if (!Array.isArray(cfg.controls)) cfg.controls = [];
      const hours = parseFloat(this._q(".hours").value);
      if (hours > 0) cfg.hours = hours; else delete cfg.hours;
      const title = this._q(".title").value.trim();
      if (title) cfg.title = title; else delete cfg.title;
      this._config = cfg;
      this.dispatchEvent(new CustomEvent("config-changed",
        { detail: { config: cfg }, bubbles: true, composed: true }));
    };
    if (now) emit(); else this._t = setTimeout(emit, 200);
  }
}

if (!customElements.get("klimadan-n10c-graph-card-editor")) {
  customElements.define("klimadan-n10c-graph-card-editor", KlimadanN10cGraphCardEditor);
}

const USAGE_EDITOR_TEXT = {
  da: {
    title: "Titel", title_ph: "Standard: Elforbrug",
    period: "Periode", p_day: "Dag", p_week: "Uge", p_year: "\u00c5r", p_range: "Periode",
    days: "Dage i perioden", language: "Sprog", lang_auto: "F\u00f8lg Home Assistant",
  },
  en: {
    title: "Title", title_ph: "Default: Electricity",
    period: "Period", p_day: "Day", p_week: "Week", p_year: "Year", p_range: "Range",
    days: "Days in the range", language: "Language", lang_auto: "Follow Home Assistant",
  },
};

class KlimadanN10cUsageCardEditor extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._config = {};
  }

  setConfig(config) {
    this._config = { ...config };
    this._maybeBuild();
    this._sync();
  }

  set hass(hass) {
    this._hass = hass;
    this._maybeBuild();
    this._sync();
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  _editorLang() {
    const forced = this._config && this._config.language;
    if (forced === "da" || forced === "en") return forced;
    const l = (this._hass && this._hass.locale && this._hass.locale.language) || "en";
    return String(l).startsWith("da") ? "da" : "en";
  }

  _maybeBuild() {
    const code = this._editorLang();
    if (!this._built || this._langCode !== code) {
      this._langCode = code;
      this._built = false;
      this._build();
    }
  }

  _build() {
    const T = USAGE_EDITOR_TEXT[this._langCode || this._editorLang()];
    this.shadowRoot.innerHTML = `<style>${EDITOR_CSS}</style><div class="form">` +
      `<div class="f"><label>${T.title}</label>` +
      `<input class="title" type="text" placeholder="${T.title_ph}"></div>` +
      `<div class="f"><label>${T.period}</label><select class="period">` +
      `<option value="day">${T.p_day}</option><option value="week">${T.p_week}</option>` +
      `<option value="year">${T.p_year}</option><option value="range">${T.p_range}</option>` +
      `</select></div>` +
      `<div class="f days-f"><label>${T.days}</label>` +
      `<input class="days" type="number" min="1" step="1" placeholder="14"></div>` +
      `<div class="f"><label>${T.language}</label><select class="language">` +
      `<option value="">${T.lang_auto}</option><option value="da">Dansk</option>` +
      `<option value="en">English</option></select></div>` +
      `</div>`;
    this.shadowRoot.addEventListener("input", ev => {
      if (ev.target.classList.contains("title") || ev.target.classList.contains("days")) {
        this._changed();
      }
    });
    this.shadowRoot.addEventListener("change", ev => {
      if (ev.target.classList.contains("period")) {
        const range = ev.target.value === "range";
        const row = this._q(".days-f");
        if (row) row.hidden = !range;
      }
      this._changed(true);
    });
    this._built = true;
  }

  _sync() {
    if (!this._built) return;
    const p = this._config.period || "day";
    const set = (sel, v) => {
      const el = this._q(sel);
      if (el && el.value !== v) el.value = v;
    };
    set(".title", this._config.title || "");
    set(".period", p);
    set(".days", this._config.days === undefined ? "14" : String(this._config.days));
    set(".language", this._config.language || "");
    const row = this._q(".days-f");
    if (row) row.hidden = p !== "range";
  }

  _changed(now) {
    clearTimeout(this._t);
    const emit = () => {
      const cfg = { ...this._config };
      const title = this._q(".title").value.trim();
      if (title) cfg.title = title; else delete cfg.title;
      cfg.period = this._q(".period").value;
      if (cfg.period === "range") {
        const days = parseFloat(this._q(".days").value);
        if (days >= 1) cfg.days = days; else delete cfg.days;
      } else {
        delete cfg.days;
      }
      const lang = this._q(".language").value;
      if (lang) cfg.language = lang; else delete cfg.language;
      this._config = cfg;
      this.dispatchEvent(new CustomEvent("config-changed",
        { detail: { config: cfg }, bubbles: true, composed: true }));
    };
    if (now) emit(); else this._t = setTimeout(emit, 200);
  }
}
if (!customElements.get("klimadan-n10c-usage-card-editor")) {
  customElements.define("klimadan-n10c-usage-card-editor", KlimadanN10cUsageCardEditor);
}

const DIAGRAM_EDITOR_TEXT = {
  da: {
    title: "Titel", title_ph: "Standard: varmepumpens navn",
    device: "Varmepumpe", dev_auto: "Automatisk (den f\u00f8rste bro)",
    device_hint: "Kun n\u00f8dvendigt med mere end \u00e9n bro. Enkelte v\u00e6rdier kan " +
      "skiftes til andre entiteter med entities: i YAML.",
    weather: "Vejr over haven", w_off: "Vises ikke", w_online: "Open-Meteo",
    weather_hint: "Sol, sky, regn eller sne om dagen og en m\u00e5ne om natten, og " +
      "vejret i haven: solstr\u00e5ler, regn, sne, t\u00e5ge, tordenvejr og tr\u00e6et i vinden. " +
      "Kun koordinaterne sendes til Open-Meteo.",
    lat: "Breddegrad", lon: "L\u00e6ngdegrad",
    coord_hint: "Tomme felter: Home Assistants hjemmeposition.",
    theme: "Tema",
    t_auto: "Automatisk efter dato", t_xmas: "Jul (1.\u201326. december)",
    t_newyear: "Nyt\u00e5r (31. december \u2013 5. januar)",
    t_halloween: "Halloween (24.\u201331. oktober)", t_none: "Ingen",
    theme_hint: "Jul: sne, stjerne, lys og istapper. Nyt\u00e5r: fyrv\u00e6rkeri. " +
      "Halloween: gr\u00e6skar i tr\u00e6et og et skelet i jorden.",
    shower: "Lys i badev\u00e6relset", sh_always: "Ingen (altid i bad)",
    shower_hint: "Personen i brusebadet er der kun, mens dette lys (eller denne " +
      "kontakt) er t\u00e6ndt.",
    language: "Sprog", lang_auto: "F\u00f8lg Home Assistant",
  },
  en: {
    title: "Title", title_ph: "Default: the heat pump's name",
    device: "Heat pump", dev_auto: "Automatic (the first bridge)",
    device_hint: "Only needed with more than one bridge. Single values can be " +
      "pointed at other entities with entities: in YAML.",
    weather: "Weather over the garden", w_off: "Not shown", w_online: "Open-Meteo",
    weather_hint: "Sun, cloud, rain or snow by day and a moon at night, and the " +
      "weather in the garden: sunshine, rain, snow, fog, thunder and the tree in the wind. " +
      "Only the coordinates are sent to Open-Meteo.",
    lat: "Latitude", lon: "Longitude",
    coord_hint: "Empty fields: Home Assistant's home location.",
    theme: "Theme",
    t_auto: "Automatic by date", t_xmas: "Christmas (1\u201326 December)",
    t_newyear: "New Year (31 December \u2013 5 January)",
    t_halloween: "Halloween (24\u201331 October)", t_none: "None",
    theme_hint: "Christmas: snow, a star, lights and icicles. New Year: fireworks. " +
      "Halloween: a pumpkin on the fir and a skeleton in the soil.",
    shower: "Bathroom light", sh_always: "None (always showering)",
    shower_hint: "The person in the shower is only there while this light (or " +
      "switch) is on.",
    language: "Language", lang_auto: "Follow Home Assistant",
  },
};

class KlimadanN10cDiagramCardEditor extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._config = {};
  }

  setConfig(config) {
    this._config = { ...config };
    this._maybeBuild();
    this._sync();
  }

  set hass(hass) {
    this._hass = hass;
    this._maybeBuild();
    this._sync();
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  _editorLang() {
    const forced = this._config && this._config.language;
    if (forced === "da" || forced === "en") return forced;
    const l = (this._hass && this._hass.locale && this._hass.locale.language) || "en";
    return String(l).startsWith("da") ? "da" : "en";
  }

  _maybeBuild() {
    const code = this._editorLang();
    if (!this._built || this._langCode !== code) {
      this._langCode = code;
      this._built = false;
      this._build();
    }
  }

  _build() {
    const T = DIAGRAM_EDITOR_TEXT[this._langCode || this._editorLang()];
    this.shadowRoot.innerHTML = `<style>${EDITOR_CSS}</style><div class="form">` +
      `<div class="f"><label>${T.title}</label>` +
      `<input class="title" type="text" placeholder="${T.title_ph}"></div>` +
      `<div class="f"><label>${T.device}</label><select class="device">` +
      `<option value="">${T.dev_auto}</option></select>` +
      `<div class="hint">${T.device_hint}</div></div>` +
      `<div class="f"><label>${T.weather}</label><select class="weather">` +
      `<option value="">${T.w_off}</option>` +
      `<option value="open_meteo">${T.w_online}</option></select>` +
      `<div class="hint">${T.weather_hint}</div></div>` +
      `<div class="f coord"><label>${T.lat}</label>` +
      `<input class="lat" type="number" step="0.001" min="-90" max="90" placeholder="55.68"></div>` +
      `<div class="f coord"><label>${T.lon}</label>` +
      `<input class="lon" type="number" step="0.001" min="-180" max="180" placeholder="12.57"></div>` +
      `<div class="f coord"><div class="hint">${T.coord_hint}</div></div>` +
      `<div class="f"><label>${T.theme}</label><select class="theme">` +
      `<option value="">${T.t_auto}</option><option value="christmas">${T.t_xmas}</option>` +
      `<option value="newyear">${T.t_newyear}</option>` +
      `<option value="halloween">${T.t_halloween}</option>` +
      `<option value="none">${T.t_none}</option></select>` +
      `<div class="hint">${T.theme_hint}</div></div>` +
      `<div class="f"><label>${T.shower}</label><select class="shower_light">` +
      `<option value="">${T.sh_always}</option></select>` +
      `<div class="hint">${T.shower_hint}</div></div>` +
      `<div class="f" style="margin-top:14px"><label>${T.language}</label>` +
      `<select class="language">` +
      `<option value="">${T.lang_auto}</option><option value="da">Dansk</option>` +
      `<option value="en">English</option></select></div>` +
      `</div>`;
    this.shadowRoot.addEventListener("input", ev => {
      if (ev.target.classList.contains("title") || ev.target.classList.contains("lat") ||
        ev.target.classList.contains("lon")) {
        this._changed();
      }
    });
    this.shadowRoot.addEventListener("change", ev => {
      if (ev.target.classList.contains("weather")) this._showCoords();
      this._changed(true);
    });
    this._lightKey = null;
    this._devKey = null;
    this._built = true;
  }

  _showCoords() {
    const on = this._q(".weather").value === "open_meteo";
    this.shadowRoot.querySelectorAll(".coord").forEach(n => { n.hidden = !on; });
  }

  /* the lights and switches for the shower, rebuilt only when the list changes;
   * a configured entity that no longer exists stays selectable */
  _fillLights() {
    const sel = this._q(".shower_light");
    if (!sel || !this._hass) return;
    const cur = this._config.shower_light || "";
    const states = this._hass.states || {};
    const ids = Object.keys(states)
      .filter(id => /^(light|switch|input_boolean)\./.test(id)).sort();
    if (cur && !ids.includes(cur)) ids.unshift(cur);
    const key = ids.join(",");
    if (key === this._lightKey) return;
    this._lightKey = key;
    const esc = t => String(t).replace(/[&<>"]/g, c =>
      ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
    const name = id => {
      const st = states[id];
      return (st && st.attributes && st.attributes.friendly_name) || id;
    };
    const first = sel.options[0].outerHTML;
    sel.innerHTML = first + ids.map(id =>
      `<option value="${esc(id)}">${esc(name(id))} (${esc(id)})</option>`).join("");
    sel.value = cur;
  }

  /* the bridges: devices with entities from this integration */
  _fillDevices() {
    const sel = this._q(".device");
    if (!sel || !this._hass) return;
    const cur = this._config.device || "";
    const ids = [...new Set(Object.values(this._hass.entities || {})
      .filter(e => e.platform === DOMAIN && e.device_id).map(e => e.device_id))];
    if (cur && !ids.includes(cur)) ids.push(cur);
    const devs = this._hass.devices || {};
    const name = id => (devs[id] && (devs[id].name_by_user || devs[id].name)) || id;
    ids.sort((x, y) => name(x).localeCompare(name(y)));
    const key = ids.map(id => id + "=" + name(id)).join(",");
    if (key === this._devKey) return;
    this._devKey = key;
    const esc = t => String(t).replace(/[&<>"]/g, c =>
      ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
    const first = sel.options[0].outerHTML;
    sel.innerHTML = first + ids.map(id =>
      `<option value="${esc(id)}">${esc(name(id))}</option>`).join("");
    sel.value = cur;
  }

  _sync() {
    if (!this._built) return;
    this._fillLights();
    this._fillDevices();
    const set = (sel, v) => {
      const el = this._q(sel);
      if (el && el.value !== v) el.value = v;
    };
    set(".shower_light", this._config.shower_light || "");
    set(".device", this._config.device || "");
    set(".title", this._config.title || "");
    set(".weather", this._config.weather || "");
    set(".lat", this._config.latitude === undefined ? "" : String(this._config.latitude));
    set(".lon", this._config.longitude === undefined ? "" : String(this._config.longitude));
    set(".language", this._config.language || "");
    set(".theme", this._config.theme ||
      (this._config.christmas === true ? "christmas" :
        this._config.christmas === false ? "none" : ""));
    this._showCoords();
  }

  _changed(now) {
    clearTimeout(this._t);
    const emit = () => {
      const cfg = { ...this._config };
      const title = this._q(".title").value.trim();
      if (title) cfg.title = title; else delete cfg.title;
      const wx = this._q(".weather").value;
      if (wx) cfg.weather = wx; else delete cfg.weather;
      const num = (sel, lo, hi) => {
        const v = parseFloat(this._q(sel).value);
        return isFinite(v) && v >= lo && v <= hi ? v : null;
      };
      const lat = num(".lat", -90, 90), lon = num(".lon", -180, 180);
      if (lat !== null) cfg.latitude = lat; else delete cfg.latitude;
      if (lon !== null) cfg.longitude = lon; else delete cfg.longitude;
      const th = this._q(".theme").value;
      if (th) cfg.theme = th; else delete cfg.theme;
      delete cfg.christmas;
      const dev = this._q(".device").value;
      if (dev) cfg.device = dev; else delete cfg.device;
      const sl = this._q(".shower_light").value;
      if (sl) cfg.shower_light = sl; else delete cfg.shower_light;
      const lang = this._q(".language").value;
      if (lang) cfg.language = lang; else delete cfg.language;
      this._config = cfg;
      this.dispatchEvent(new CustomEvent("config-changed",
        { detail: { config: cfg }, bubbles: true, composed: true }));
    };
    if (now) emit(); else this._t = setTimeout(emit, 200);
  }
}
if (!customElements.get("klimadan-n10c-diagram-card-editor")) {
  customElements.define("klimadan-n10c-diagram-card-editor", KlimadanN10cDiagramCardEditor);
}

const LANGUAGE_EDITOR_TEXT = {
  da: {
    title: "Titel", title_ph: "Standard: kortets navn",
    language: "Sprog", lang_auto: "F\u00f8lg Home Assistant",
    content: "V\u00e6lger kortets tekster samt alarmtekster og " +
      "omkostningsoptimering. Uden valg f\u00f8lger de integrationens sprog.",
  },
  en: {
    title: "Title", title_ph: "Default: the card's name",
    language: "Language", lang_auto: "Follow Home Assistant",
    content: "Chooses the card's texts, the alarm texts and the cost " +
      "optimisation. Without a choice they follow the integration's language.",
  },
};

class KlimadanN10cLanguageCardEditor extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._config = {};
  }

  setConfig(config) {
    this._config = { ...config };
    this._maybeBuild();
    this._sync();
  }

  set hass(hass) {
    this._hass = hass;
    this._maybeBuild();
    this._sync();
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  _editorLang() {
    const forced = this._config && this._config.language;
    if (forced === "da" || forced === "en") return forced;
    const l = (this._hass && this._hass.locale && this._hass.locale.language) || "en";
    return String(l).startsWith("da") ? "da" : "en";
  }

  _maybeBuild() {
    const code = this._editorLang();
    if (!this._built || this._langCode !== code) {
      this._langCode = code;
      this._built = false;
      this._build();
    }
  }

  _build() {
    const T = LANGUAGE_EDITOR_TEXT[this._langCode || this._editorLang()];
    this.shadowRoot.innerHTML = `<style>${EDITOR_CSS}</style><div class="form">` +
      `<div class="f"><label>${T.title}</label>` +
      `<input class="title" type="text" placeholder="${T.title_ph}"></div>` +
      `<div class="f"><label>${T.language}</label><select class="language">` +
      `<option value="">${T.lang_auto}</option><option value="da">Dansk</option>` +
      `<option value="en">English</option></select>` +
      `<div class="hint">${T.content}</div></div>` +
      `</div>`;
    this.shadowRoot.addEventListener("input", ev => {
      if (ev.target.classList.contains("title")) this._changed();
    });
    this.shadowRoot.addEventListener("change", ev => {
      if (ev.target.classList.contains("language")) this._changed(true);
    });
    this._built = true;
  }

  _sync() {
    if (!this._built) return;
    const set = (sel, v) => {
      const el = this._q(sel);
      if (el && el.value !== v) el.value = v;
    };
    set(".title", this._config.title || "");
    set(".language", this._config.language || "");
  }

  _changed(now) {
    clearTimeout(this._t);
    const emit = () => {
      const cfg = { ...this._config };
      const title = this._q(".title").value.trim();
      if (title) cfg.title = title; else delete cfg.title;
      const th = this._q(".theme").value;
      if (th) cfg.theme = th; else delete cfg.theme;
      delete cfg.christmas;
      const lang = this._q(".language").value;
      if (lang) cfg.language = lang; else delete cfg.language;
      this._config = cfg;
      this.dispatchEvent(new CustomEvent("config-changed",
        { detail: { config: cfg }, bubbles: true, composed: true }));
    };
    if (now) emit(); else this._t = setTimeout(emit, 200);
  }
}
if (!customElements.get("klimadan-n10c-language-card-editor")) {
  customElements.define("klimadan-n10c-language-card-editor", KlimadanN10cLanguageCardEditor);
}

const CALENDAR_EDITOR_TEXT = {
  da: {
    title: "Titel", title_ph: "Standard: Ugekalendere",
    calendar: "Kalenderen kortet \u00e5bner med",
    language: "Sprog", lang_auto: "F\u00f8lg Home Assistant",
    content: "Kortet viser alle tre kalendere; valget her er den, der vises f\u00f8rst. " +
      "Gem skriver \u00e9n dag ad gangen med integrationens handling set_calendar_day.",
  },
  en: {
    title: "Title", title_ph: "Default: Week calendars",
    calendar: "The calendar it opens with",
    language: "Language", lang_auto: "Follow Home Assistant",
    content: "The card shows all three calendars; this picks the one shown first. " +
      "Save writes one day at a time with the integration's set_calendar_day action.",
  },
};

class KlimadanN10cCalendarCardEditor extends HTMLElement {
  constructor() {
    super();
    this.attachShadow({ mode: "open" });
    this._config = {};
  }

  setConfig(config) {
    this._config = { ...config };
    this._maybeBuild();
    this._sync();
  }

  set hass(hass) {
    this._hass = hass;
    this._maybeBuild();
    this._sync();
  }

  _q(sel) { return this.shadowRoot.querySelector(sel); }

  _editorLang() {
    const forced = this._config && this._config.language;
    if (forced === "da" || forced === "en") return forced;
    const l = (this._hass && this._hass.locale && this._hass.locale.language) || "en";
    return String(l).startsWith("da") ? "da" : "en";
  }

  _maybeBuild() {
    const code = this._editorLang();
    if (!this._built || this._langCode !== code) {
      this._langCode = code;
      this._built = false;
      this._build();
    }
  }

  _build() {
    const T = CALENDAR_EDITOR_TEXT[this._langCode || this._editorLang()];
    this.shadowRoot.innerHTML = `<style>${EDITOR_CSS}</style><div class="form">` +
      `<div class="f"><label>${T.title}</label>` +
      `<input class="title" type="text" placeholder="${T.title_ph}"></div>` +
      `<div class="f"><label>${T.calendar}</label><select class="calendar">` +
      `<option value="1">1 \u2013 ${esc(TEXT[this._langCode || this._editorLang()].cal_s1)}</option>` +
      `<option value="2">2 \u2013 ${esc(TEXT[this._langCode || this._editorLang()].cal_s2)}</option>` +
      `<option value="3">3 \u2013 ${esc(TEXT[this._langCode || this._editorLang()].cal_s3)}</option>` +
      `</select></div>` +
      `<div class="f"><label>${T.language}</label><select class="language">` +
      `<option value="">${T.lang_auto}</option><option value="da">Dansk</option>` +
      `<option value="en">English</option></select>` +
      `<div class="hint">${T.content}</div></div>` +
      `</div>`;
    this.shadowRoot.addEventListener("input", ev => {
      if (ev.target.classList.contains("title")) this._changed();
    });
    this.shadowRoot.addEventListener("change", ev => {
      if (ev.target.classList.contains("calendar") ||
        ev.target.classList.contains("language")) this._changed(true);
    });
    this._built = true;
  }

  _sync() {
    if (!this._built) return;
    const set = (sel, v) => {
      const el = this._q(sel);
      if (el && el.value !== v) el.value = v;
    };
    set(".title", this._config.title || "");
    set(".calendar", String(this._config.calendar || 1));
    set(".language", this._config.language || "");
  }

  _changed(now) {
    clearTimeout(this._t);
    const emit = () => {
      const cfg = { ...this._config };
      const title = this._q(".title").value.trim();
      if (title) cfg.title = title; else delete cfg.title;
      cfg.calendar = parseInt(this._q(".calendar").value, 10) || 1;
      const th = this._q(".theme").value;
      if (th) cfg.theme = th; else delete cfg.theme;
      delete cfg.christmas;
      const lang = this._q(".language").value;
      if (lang) cfg.language = lang; else delete cfg.language;
      this._config = cfg;
      this.dispatchEvent(new CustomEvent("config-changed",
        { detail: { config: cfg }, bubbles: true, composed: true }));
    };
    if (now) emit(); else this._t = setTimeout(emit, 200);
  }
}
if (!customElements.get("klimadan-n10c-calendar-card-editor")) {
  customElements.define("klimadan-n10c-calendar-card-editor", KlimadanN10cCalendarCardEditor);
}

const CARDS = [
  ["klimadan-n10c-card", KlimadanN10cCard, "Klimadan Nordic 10C",
   "The heat pump's diagram page: hot water tank, outdoor, heating and brine pipes, COP."],
  ["klimadan-n10c-heating-card", KlimadanN10cHeatingCard, "Klimadan Nordic 10C central heating",
   "Central heating on/off, supply and return, the heating curve."],
  ["klimadan-n10c-hotwater-card", KlimadanN10cHotwaterCard, "Klimadan Nordic 10C hot water",
   "Hot water on/off, the tank temperatures, start and stop temperature."],
  ["klimadan-n10c-alarm-card", KlimadanN10cAlarmCard, "Klimadan Nordic 10C alarms",
   "Active alarms with reset, and the alarm history."],
  ["klimadan-n10c-calendar-card", KlimadanN10cCalendarCard, "Klimadan Nordic 10C calendars",
   "The heat pump's three week calendars, edited by the hour."],
  ["klimadan-n10c-graph-card", KlimadanN10cGraphCard, "Klimadan Nordic 10C graph",
   "A few values over the last hours, with the switches and settings under the graph."],
  ["klimadan-n10c-usage-card", KlimadanN10cUsageCard, "Klimadan Nordic 10C electricity",
   "Electricity use, cost and heat per day, week, year or chosen dates, against the period before."],
];
window.customCards = window.customCards || [];
for (const [tag, cls, name, description] of CARDS) {
  if (customElements.get(tag)) continue;
  customElements.define(tag, cls);
  window.customCards.push({ type: tag, name, description, preview: true });
}
