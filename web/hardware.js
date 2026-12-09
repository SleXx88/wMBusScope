/* ---------- Radio module and SD card setup (self-built hardware only) ----------
   Appended to app.js by tools/build_web.py for the custom_* firmwares. Boards
   with fixed pins do not contain it: their web partition is nearly full. */
// [field, label, drives the line, required]; the wiring table shows them in this order
const HW_SPI = (cs, mi, mo) => [['sck', 'SCK', true, true], ['miso', mi || 'MISO', false, true], ['mosi', mo || 'MOSI', true, true], ['cs', cs, true, true]];
const HW_CHIPS = {
  CC1101: { pins: [...HW_SPI('CSN (CS)', 'SO (MISO, GDO1)', 'SI (MOSI)'), ['irq', 'GDO0 oder GDO2', false, true]], more: ['rxen', 'txen'] },
  SX1276: { pins: [...HW_SPI('NSS (CS)'), ['rst', 'RESET', true, false], ['irq', 'DIO1', false, false]], more: ['tcxo_en', 'rxen', 'txen'] },
  SX1262: { pins: [...HW_SPI('NSS (CS)'), ['rst', 'RESET (NRST)', true, true], ['irq', 'DIO1', false, true], ['busy', 'BUSY', false, true]], more: ['rxen', 'txen'] },
};
const HW_MORE = { tcxo_en: 'TCXO-Versorgung schalten', rxen: 'RXEN (Antennenschalter)', txen: 'TXEN (Antennenschalter)' };
const HW_DEV = { sck: 18, miso: 19, mosi: 23, cs: 5 }, HW_S3 = { sck: 12, miso: 13, mosi: 11, cs: 10 };
const HW_TPL = {
  custom_esp32: {
    CC1101: [['Vorschlag für ESP32 DevKit', { ...HW_DEV, irq: 4 }]],
    SX1276: [['Vorschlag für ESP32 DevKit', { ...HW_DEV, rst: 25, irq: 26 }], ['LILYGO T3 V1.6 / V1.6.1', { sck: 5, miso: 19, mosi: 27, cs: 18, rst: 23, irq: 33 }]],
    SX1262: [['Vorschlag für ESP32 DevKit', { ...HW_DEV, rst: 25, irq: 26, busy: 27 }]],
  },
  custom_esp32s3: {
    CC1101: [['Vorschlag für ESP32-S3 DevKit', { ...HW_S3, irq: 9 }]],
    SX1276: [['Vorschlag für ESP32-S3 DevKit', { ...HW_S3, rst: 14, irq: 9 }]],
    SX1262: [['Vorschlag für ESP32-S3 DevKit', { ...HW_S3, rst: 14, irq: 9, busy: 21 }]],
  },
};
const HW_SD = [['sck', 'SCK (CLK)', true], ['miso', 'MISO (DO)', false], ['mosi', 'MOSI (DI, CMD)', true], ['cs', 'CS', true]];
const HW_SDTPL = {
  custom_esp32: [['Vorschlag für ESP32 DevKit', { sck: 14, miso: 33, mosi: 13, cs: 32 }], ['LILYGO T3 V1.6 / V1.6.1', { sck: 14, miso: 2, mosi: 15, cs: 13 }]],
  custom_esp32s3: [['Vorschlag für ESP32-S3 DevKit', { sck: 5, miso: 6, mosi: 4, cs: 7 }]],
};
const HW = { cfg: {}, sd: {}, gpio: [], board: '', lost: 0, shown: '' };
const hwLabel = (f) => { const p = HW_CHIPS[HW.cfg.chip] && HW_CHIPS[HW.cfg.chip].pins.find((x) => x[0] === f); return p ? p[1] : HW_MORE[f] || f; };

async function renderHardware() {
  const d = await api('GET', '/hardware?gpio=1');
  if (S.route !== 'hardware') return;
  HW.gpio = d.gpio;
  HW.board = d.board_profile;
  HW.lost = 0;
  HW.shown = '';
  // After a failed test the user goes on with the pins that did not work.
  const c = d.candidate || d.active;
  HW.cfg = c.chip === 'none' ? { chip: '' } : { ...c };
  $('#view').innerHTML = `
    <div class="panel"><div class="panel-head"><h2>Status</h2><span id="hw-pill"></span></div><div id="hw-state"></div></div>
    <form class="panel" id="hw-form" novalidate><h2>Funkmodul anschließen</h2>
      <div class="formgrid">
        <div><label for="hw-chip">Funkchip auf dem Modul</label><select id="hw-chip"><option value="">bitte wählen</option>${Object.keys(HW_CHIPS).map((k) => `<option${k === HW.cfg.chip ? ' selected' : ''}>${k}</option>`).join('')}</select></div>
        <div id="hw-tplbox"><label for="hw-tpl">Belegung</label><select id="hw-tpl"></select></div>
      </div>
      <div id="hw-body"></div>
    </form>
    <form class="panel" id="hws-form" novalidate><div class="panel-head"><h2>SD-Karte (optional)</h2><span id="hws-pill"></span></div>
      <p class="hint">Auf einer SD-Karte speichert das Gerät die Telegramme deiner Zähler und daraus den Verbrauchsverlauf. Ohne Karte funktioniert alles andere genauso.</p>
      <div id="hws-body"></div></form>`;
  $('#hw-chip').onchange = () => {
    hwRead();
    HW.cfg.chip = $('#hw-chip').value;
    const t = (HW_TPL[HW.board][HW.cfg.chip] || [])[0];
    // Nothing wired yet: start with the suggestion instead of empty fields.
    if (t && !['sck', 'miso', 'mosi', 'cs'].some((f) => HW.cfg[f] >= 0)) Object.assign(HW.cfg, t[1]);
    hwForm();
  };
  $('#hw-tpl').onchange = () => {
    const t = HW_TPL[HW.board][HW.cfg.chip][$('#hw-tpl').value];
    if (!t) return;
    hwRead();
    HW.cfg = { chip: HW.cfg.chip, tcxo_v: HW.cfg.tcxo_v, dio2_rf_switch: HW.cfg.dio2_rf_switch, ...t[1] };
    hwForm();
  };
  $('#hw-form').onsubmit = (e) => { e.preventDefault(); hwSave(); };
  hwForm();
  hwState(d);
  hwSdForm(d.sd);
  every(2000, hwPoll);
}

// SD card: own SPI bus, pins saved without a trial; the storage module reports the card.
function hwSdForm(cur) {
  const on = cur.cs >= 0, tpl = HW_SDTPL[HW.board];
  HW.sd = { ...cur };
  const row = ([f, l, out]) => `<tr><td>${l}</td><td><select id="hws-${f}" data-hws="${f}" aria-label="SD-Karte ${l}">${gpioOptions(HW.gpio, HW.sd[f], out, true).replace('>keiner<', '>bitte wählen<')}</select><div class="small muted" id="hws-w-${f}"></div></td></tr>`;
  const draw = () => {
    $('#hws-body').innerHTML = `<div class="formgrid"><div><label for="hws-tpl">Belegung</label><select id="hws-tpl"></select></div></div>
      <div id="hws-pins"><div class="tablewrap"><table><thead><tr><th>Anschluss am Kartenleser</th><th>Anschluss am ESP32</th></tr></thead><tbody>
        <tr><td>VCC</td><td>3V3, bei Lesern mit eigenem Spannungsregler 5V</td></tr><tr><td>GND</td><td>GND</td></tr>${HW_SD.map(row).join('')}</tbody></table></div>
        <p class="hint">Der Leser braucht eigene Leitungen und darf nicht mit am Funkmodul hängen. Die Karte muss mit FAT32 formatiert sein, das geht auch später unter <a href="#/captures">Aufzeichnung</a>.</p></div>
      <div class="actions"><button class="primary" id="hws-save">Speichern und neu starten</button><span id="hws-err" class="field-error" role="alert"></span></div>`;
    document.querySelectorAll('[data-hws]').forEach((s) => { s.onchange = () => { HW.sd[s.dataset.hws] = +s.value; hints(); }; });
    $('#hws-tpl').onchange = () => {
      const v = $('#hws-tpl').value;
      HW.sd = v === 'off' ? { sck: -1, miso: -1, mosi: -1, cs: -1 } : tpl[v] ? { ...tpl[v][1] } : HW.sd;
      draw();
      if (v === '') { $('#hws-tpl').value = ''; $('#hws-pins').hidden = false; }
    };
    hints();
  };
  const hints = () => {
    const s = HW.sd, none = HW_SD.every(([f]) => s[f] < 0), i = tpl.findIndex(([, t]) => HW_SD.every(([f]) => t[f] === s[f])), seen = {};
    $('#hws-tpl').innerHTML = `<option value="off"${none ? ' selected' : ''}>keine SD-Karte</option>` + tpl.map(([n], k) => `<option value="${k}"${k === i ? ' selected' : ''}>${esc(n)}</option>`).join('') + `<option value=""${!none && i < 0 ? ' selected' : ''}>eigene Belegung</option>`;
    $('#hws-pins').hidden = none;
    HW_SD.forEach(([f, l]) => {
      const n = s[f], g = HW.gpio.find((x) => x.gpio === n), r = n >= 0 && hwRadioUse(n);
      $('#hws-w-' + f).textContent = n < 0 ? '' : seen[n] ? `GPIO ${n} ist schon für ${seen[n]} gewählt` : r ? `GPIO ${n} ist beim Funkmodul für ${r} gewählt` : (g && (g.warning || (g.input ? '' : g.reason))) || '';
      if (n >= 0 && !seen[n]) seen[n] = l;
    });
    $('#hws-save').disabled = none && !on;
  };
  $('#hws-form').onsubmit = async (e) => {
    e.preventDefault();
    const s = HW.sd, err = $('#hws-err'), none = HW_SD.every(([f]) => s[f] < 0), miss = HW_SD.find(([f]) => s[f] < 0);
    err.textContent = '';
    if (!none && miss) { err.textContent = `Bitte den Pin für ${miss[1]} wählen.`; $('#hws-' + miss[0]).focus(); return; }
    $('#hws-save').disabled = true;
    try {
      await api('PUT', '/hardware/sd', { sck: s.sck, miso: s.miso, mosi: s.mosi, cs: s.cs });
      $('#hws-pill').innerHTML = pill('Gerät startet neu…', 'warn');
      toast('Gerät startet neu…');
      setTimeout(() => { if (S.route === 'hardware') route(); }, 12000);
    } catch (x) {
      $('#hws-save').disabled = false;
      const p = HW_SD.find(([f]) => new RegExp(`^${f}( \\(GPIO|:)`).test(x.message));
      err.textContent = p ? p[1] + x.message.slice(p[0].length) : x.message;
    }
  };
  draw();
  if (on) api('GET', '/storage').then(({ sd }) => {
    if (!$('#hws-pill')) return;
    const [t, c] = logState(sd);
    $('#hws-pill').innerHTML = pill(t, c);
    if (sd.state === 'no_card' || sd.state === 'error') $('#hws-err').textContent = 'Es antwortet keine Karte. Karte, Versorgung und die vier Leitungen prüfen.';
  }).catch(() => {});
}
const hwRadioUse = (n) => { const c = HW_CHIPS[HW.cfg.chip]; const f = c && [...c.pins.map((p) => p[0]), ...c.more].find((x) => HW.cfg[x] === n); return f && hwLabel(f); };

// Form values -> HW.cfg
function hwRead() {
  document.querySelectorAll('[data-hwp]').forEach((s) => { HW.cfg[s.dataset.hwp] = +s.value; });
  if ($('#hw-tcxo')) { HW.cfg.tcxo_v = +$('#hw-tcxo').value; HW.cfg.dio2_rf_switch = $('#hw-dio2').checked; }
}
function hwForm() {
  const c = HW.cfg, chip = HW_CHIPS[c.chip];
  $('#hw-tplbox').hidden = !chip;
  if (!chip) {
    $('#hw-body').innerHTML = `<p class="hint">Die Bezeichnung steht auf dem Chip oder im Angebot des Moduls. Geeignet sind nur Module für 868 MHz.</p>`;
    return;
  }
  const num = (f) => (c[f] == null ? -1 : c[f]);
  const sel = (f, label, out, need) => `<select id="hw-${f}" data-hwp="${f}" aria-label="${esc(label)}">${gpioOptions(HW.gpio, num(f), out, true).replace('>keiner<', need ? '>bitte wählen<' : '>nicht verbunden<')}</select>`;
  const V = [['0', 'keine (Modul mit Quarz)'], ...['1.7', '1.8', '2.2', '2.4', '2.7', '3', '3.3'].map((v) => [v, v.replace('.', ',') + ' V'])];
  $('#hw-body').innerHTML = `
    <div class="notice warn" style="margin-top:12px">Funkmodule vertragen nur 3,3 V. Vor dem Umstecken das Board vom Strom trennen.${c.chip === 'CC1101' ? ' Das Modul muss für 868 MHz gebaut sein: Eines für 433 MHz besteht den Test ebenfalls, empfängt aber fast nichts.' : ''}</div>
    <div class="tablewrap"><table><thead><tr><th>Anschluss am Modul</th><th>Anschluss am ESP32</th></tr></thead><tbody>
      <tr><td>VCC</td><td>3V3</td></tr><tr><td>GND</td><td>GND</td></tr>
      ${chip.pins.map(([f, l, out, need]) => `<tr><td>${esc(l)}${need ? '' : ' <span class="small muted">empfohlen</span>'}</td><td>${sel(f, l, out, need)}<div class="small muted" id="hw-w-${f}"></div></td></tr>`).join('')}</tbody></table></div>
    ${c.chip === 'CC1101' ? '<p class="hint">Von GDO0 und GDO2 reicht eine Leitung, welche ist egal.</p>' : ''}
    ${c.chip === 'SX1262' ? `<div class="formgrid"><div><label for="hw-tcxo">TCXO-Spannung an DIO3</label><select id="hw-tcxo">${V.map(([v, t]) => `<option value="${v}"${+v === +(c.tcxo_v || 0) ? ' selected' : ''}>${t}</option>`).join('')}</select></div></div>
      <p class="hint">Steht im Datenblatt des Moduls, oft 1,8 V. Bei falschem Wert startet der Chip nicht, der Test meldet das.</p>` : ''}
    <details${chip.more.some((f) => num(f) >= 0) || c.dio2_rf_switch === false ? ' open' : ''}><summary class="small">Weitere Anschlüsse (nur wenn das Modul sie hat)</summary><div class="formgrid">
      ${chip.more.map((f) => `<div><label for="hw-${f}">${HW_MORE[f]}</label>${sel(f, HW_MORE[f], true, false)}<div class="small muted" id="hw-w-${f}"></div></div>`).join('')}</div>
      ${c.chip === 'SX1262' ? `<label class="check"><input type="checkbox" id="hw-dio2"${c.dio2_rf_switch === false ? '' : ' checked'}> DIO2 schaltet die Antenne um (bei den meisten Modulen)</label>` : ''}
      <p class="hint">RXEN wird dauerhaft eingeschaltet, TXEN bleibt aus. Das Gerät empfängt nur.</p></details>
    <div class="actions"><button class="primary" id="hw-save">Speichern und testen</button><span id="hw-err" class="field-error" role="alert"></span></div>
    <p class="hint">Das Gerät startet neu und prüft jede Leitung, soweit das per Software geht. Funktioniert etwas nicht, bleibt die vorherige Belegung aktiv. Pins von Display, LED, USB und Flash stehen nicht zur Auswahl.</p>`;
  document.querySelectorAll('[data-hwp]').forEach((s) => { s.onchange = () => { hwRead(); hwHints(); }; });
  hwHints();
}
function hwHints() {
  const c = HW.cfg, used = {};
  const tpl = HW_TPL[HW.board][c.chip] || [], all = [...HW_CHIPS[c.chip].pins.map((p) => p[0]), ...HW_CHIPS[c.chip].more];
  const cur = tpl.findIndex(([, t]) => all.every((f) => (t[f] ?? -1) === (c[f] ?? -1)));
  $('#hw-tpl').innerHTML = tpl.map(([n], i) => `<option value="${i}"${i === cur ? ' selected' : ''}>${esc(n)}</option>`).join('') + `<option value=""${cur < 0 ? ' selected' : ''}>eigene Belegung</option>`;
  all.forEach((f) => {
    const n = c[f] ?? -1, g = HW.gpio.find((x) => x.gpio === n);
    $('#hw-w-' + f).textContent = n < 0 ? '' : used[n] ? `GPIO ${n} ist schon für ${used[n]} gewählt` : HW_SD.some(([s]) => HW.sd[s] === n) ? `GPIO ${n} ist für die SD-Karte gewählt` : (g && (g.warning || (g.input ? '' : g.reason))) || '';
    if (n >= 0 && !used[n]) used[n] = hwLabel(f);
  });
}
async function hwSave() {
  hwRead();
  const c = HW.cfg, chip = HW_CHIPS[c.chip], err = $('#hw-err'), seen = {};
  if (!chip) return;
  err.textContent = '';
  const body = { chip: c.chip };
  for (const [f, l, , need] of [...chip.pins, ...chip.more.map((m) => [m, HW_MORE[m]])]) {
    const n = c[f] ?? -1;
    if (need && n < 0) { err.textContent = `Bitte den Pin für ${l} wählen.`; $('#hw-' + f).focus(); return; }
    if (n >= 0 && seen[n]) { err.textContent = `GPIO ${n} ist doppelt vergeben (${seen[n]} und ${l}).`; $('#hw-' + f).focus(); return; }
    if (n >= 0) seen[n] = l;
    body[f] = n;
  }
  if (c.chip === 'SX1262') { body.tcxo_v = c.tcxo_v || 0; body.dio2_rf_switch = c.dio2_rf_switch !== false; }
  await hwSend('PUT', '/hardware', body);
}
async function hwSend(method, path, body) {
  const b = $('#hw-save');
  if (b) b.disabled = true;
  try {
    await api(method, path, body);
    hwState({ test: { state: 'pending' } });
    $('#hw-state').scrollIntoView({ behavior: 'smooth', block: 'center' });
  } catch (e) {
    if (b) b.disabled = false;
    const m = /^(\w+)( \(GPIO|:)/.exec(e.message);
    const t = m ? hwLabel(m[1]) + e.message.slice(m[1].length) : e.message;
    if ($('#hw-err')) $('#hw-err').textContent = t; else toast('Fehler: ' + t);
  }
}

async function hwPoll() {
  let d;
  try { d = await api('GET', '/hardware'); HW.lost = 0; } catch (e) { HW.lost = HW.lost || Date.now(); }
  if (S.route !== 'hardware' || !$('#hw-state')) return;
  if (d) hwState(d);
  else if (Date.now() - HW.lost > 60000) {
    HW.shown = '';
    $('#hw-pill').innerHTML = pill('nicht erreichbar', 'err');
    $('#hw-state').innerHTML = '<p>Das Gerät antwortet seit über einer Minute nicht. Stromversorgung und WLAN prüfen, die IP-Adresse kann sich geändert haben. Hilft das nicht, das Funkmodul abziehen und das Board neu starten.</p>';
  }
}
function hwState(d) {
  const t = d.test, run = t.state === 'pending' || t.state === 'testing', a = d.active;
  const save = $('#hw-save');
  if (save) save.disabled = run;
  // Redraw only on changes: the buttons keep the focus.
  const key = JSON.stringify([t, d.configured, a]);
  if (key === HW.shown) return;
  HW.shown = key;
  const [txt, cls] = run ? ['Test läuft', 'warn'] : t.state === 'failed' ? ['Test nicht bestanden', 'err'] : d.configured ? ['eingerichtet', 'ok'] : ['nicht eingerichtet', 'warn'];
  $('#hw-pill').innerHTML = pill(txt, cls);
  const wiring = (c) => Object.entries(c).filter(([k, v]) => typeof v === 'number' && v >= 0 && k !== 'tcxo_v').map(([k, v]) => `${k.toUpperCase()} ${v}`).join(' · ');
  const active = a && a.chip !== 'none' ? `<dl class="kv"><dt>Funkchip</dt><dd>${esc(a.chip)}</dd><dt>Pins</dt><dd>${esc(wiring(a))}</dd></dl>` : '';
  const again = '<button type="button" id="hw-again">Erneut testen</button>', del = '<button type="button" class="danger" id="hw-del">Funkmodul entfernen…</button>';
  let h;
  if (run) {
    const step = t.state === 'pending' ? 0 : t.passed ? 2 : 1;
    const steps = ['Gerät startet neu', 'Funkchip und Leitungen prüfen', `Stabilen Betrieb abwarten${step === 2 ? ` (noch ${t.confirmed_in_s} s)` : ''}`];
    h = `<ol>${steps.map((s, i) => `<li${i > step ? ' class="muted"' : ''}>${i === step ? `<b>${s} …</b>` : esc(s) + (i < step ? ' ✓' : '')}</li>`).join('')}</ol>
      <p class="hint">${step === 2 ? 'Die Verdrahtung stimmt. Bitte das Gerät bis zur Übernahme nicht ausschalten.' : 'Das dauert wenige Sekunden. Die Seite kann offen bleiben.'}</p>`;
  } else if (t.state === 'failed') {
    h = `<div class="notice err">${esc(t.message || t.reason)}.</div>${active ? `<p>Die vorherige Belegung ist weiter aktiv:</p>${active}` : '<p>Verdrahtung prüfen, bei Bedarf unten die Pins ändern und noch einmal testen.</p>'}<div class="actions">${again}<button type="button" id="hw-drop">Versuch verwerfen</button></div>`;
  } else if (d.configured && a) {
    h = `${active}<p class="hint">Der Test hat Chip und Leitungen geprüft. Antenne und Frequenzausführung des Moduls lassen sich so nicht prüfen, das zeigt erst der Empfang.</p>
      <div class="actions"><a class="btn" href="#/devices">Geräte in Reichweite</a><a class="btn" href="#/meters">Eigenen Zähler eintragen</a>${again}${del}</div>`;
  } else h = '<p>Noch kein Funkmodul eingerichtet, deshalb gibt es keinen Empfang. Unten den Funkchip wählen und das Modul wie angezeigt verdrahten.</p>';
  $('#hw-state').innerHTML = h;
  if ($('#hw-again')) $('#hw-again').onclick = () => (t.state === 'failed' ? hwSave() : hwSend('POST', '/hardware/test'));  // failed: with the pins in the form
  if ($('#hw-drop')) $('#hw-drop').onclick = async () => { try { await api('POST', '/hardware/discard'); route(); } catch (e) { toast('Fehler: ' + e.message); } };
  if ($('#hw-del')) $('#hw-del').onclick = async () => {
    if (!await confirmDlg('Funkmodul entfernen', 'Funkchip und Pins vergessen und neu starten? Danach gibt es keinen Empfang mehr, bis wieder ein Modul eingerichtet ist. Zähler und Netzwerk bleiben erhalten.', 'Entfernen', true)) return;
    try { await api('POST', '/hardware/reset'); toast('Gerät startet neu…'); setTimeout(() => { if (S.route === 'hardware') route(); }, 12000); } catch (e) { toast('Fehler: ' + e.message); }
  };
}

ROUTES.hardware = ['Funkmodul', renderHardware];
$('#nav a[href="#/network"]').insertAdjacentHTML('beforebegin', `<a href="#/hardware">${ico('chip')}Funkmodul</a>`);
// Help: a section of its own, after the general setup
HELP_TOC.splice(2, 0, ['h-hw', 'Funkmodul']);
const hwHelpBase = ROUTES.help[1];
ROUTES.help[1] = async () => {
  await hwHelpBase();
  // First setup without display: open WLAN (D51) instead of the generated password
  $('#h-setup ol').outerHTML = `<ol><li>Am einfachsten geht es direkt nach der Installation über USB: Die Installationsseite fragt nach dem Heim-WLAN.</li>
    <li>Oder mit dem Handy: Beim ersten Start öffnet das Gerät das offene WLAN <b>wMBusScope-XXXX</b>. Nach dem Verbinden erscheint die Einrichtungsseite meist von selbst, sonst <code>http://192.168.4.1</code> öffnen. Nach 15 Minuten schließt es sich, nach kurzem Trennen vom Strom ist es wieder da.</li>
    <li>Wer dabei in Funkreichweite mithört, könnte das WLAN-Passwort mitlesen. Über USB ist das ausgeschlossen.</li>
    <li>Nach der Einrichtung hat das Geräte-WLAN immer ein Passwort. Die Einrichtungsseite zeigt es zum Notieren an.</li>
    <li><b>WLAN gewechselt oder Passwort vergessen:</b> die BOOT-Taste im laufenden Betrieb 10 bis 30 Sekunden halten und loslassen. Das setzt nur das Netzwerk zurück, Zähler und Pins bleiben. Ist GPIO 0 anders belegt, geht es über USB.</li></ol>`;
  $('#h-setup').insertAdjacentHTML('afterend', `<div class="panel" id="h-hw"><h2>Funkmodul einrichten</h2><ol>
    <li>Unter <a href="#/hardware">Funkmodul</a> den Funkchip wählen. Die Seite schlägt eine Belegung vor, andere Pins sind möglich.</li>
    <li>Board vom Strom trennen, das Modul wie in der Tabelle verdrahten (nur 3,3 V, kurze Kabel) und wieder einschalten.</li>
    <li>„Speichern und testen“ klicken. Das Gerät startet neu und nennt bei einem Fehler die Leitung, die nicht funktioniert.</li>
    <li>Nach bestandenem Test läuft der Empfang. Nach einer Minute ohne Absturz wird die Belegung dauerhaft übernommen.</li></ol>
    <p class="small muted">Der CC1101 ist mit einem Modul an einem ESP32 getestet. Er gleicht eine Frequenzabweichung des Moduls selbst aus, dafür braucht er nach jedem Neustart einige gültige Telegramme. Nicht geeignet sind Module für 433 MHz und der SX1278. Display, Taste und LED werden unter <a href="#/display">Display und LED</a> eingestellt.</p>
    <h3>SD-Karte</h3><p>Ein SPI-Kartenleser wird auf derselben Seite eingerichtet und bekommt eigene Leitungen. Nach dem Neustart steht dort, ob die Karte erkannt wurde. Ohne Karte gibt es keinen Verbrauchsverlauf, Empfang und Home Assistant gehen trotzdem.</p></div>`);
};
