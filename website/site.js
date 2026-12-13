'use strict';
// Menü auf kleinen Bildschirmen, Inhaltsverzeichnis auf breiten offen, Suche in der Zählerliste.
// Ohne JavaScript bleibt alles sichtbar und bedienbar.
(() => {
  document.documentElement.classList.add('js');
  const btn = document.querySelector('.menu'), nav = document.getElementById('nav');
  btn.hidden = false;
  const show = (on) => { nav.classList.toggle('open', on); btn.setAttribute('aria-expanded', on); };
  btn.addEventListener('click', () => show(!nav.classList.contains('open')));
  document.addEventListener('keydown', (e) => {
    if (e.key === 'Escape' && nav.classList.contains('open')) { show(false); btn.focus(); }
  });

  const toc = document.querySelector('details.toc'), wide = matchMedia('(min-width: 1060px)');
  if (toc) {
    const set = () => { toc.open = wide.matches; };
    wide.addEventListener('change', set);
    set();
  }

  // Animierte Grafik: läuft von selbst, hier kommen Anhalten und der Sprung zu einem Schritt dazu.
  // Bei reduzierter Bewegung gibt es keine Animation, dann bleibt das Bild ohne Knöpfe stehen.
  const flow = document.querySelector('.flow');
  const anims = flow ? flow.querySelector('svg').getAnimations({ subtree: true }) : [];
  if (anims.length) {
    const STEP = 4000, items = [...flow.querySelectorAll('li')], play = document.createElement('button');
    const now = () => Math.floor((anims[0].currentTime || 0) / STEP) % items.length;
    const mark = () => { const n = now(); items.forEach((li, i) => li.classList.toggle('now', i === n)); };
    let on = true;
    const run = (v) => { on = v; anims.forEach((a) => (on ? a.play() : a.pause())); play.textContent = on ? 'Anhalten' : 'Abspielen'; };
    play.type = 'button';
    play.className = 'play';
    play.addEventListener('click', () => run(!on));
    flow.querySelector('figure').append(play);
    items.forEach((li, i) => {
      const name = li.querySelector('strong'), b = document.createElement('button');
      b.type = 'button';
      b.textContent = name.textContent;
      name.replaceWith(b);
      // Angehalten zeigt der Sprung das Ende des Schritts, sonst läuft er von vorn
      b.addEventListener('click', () => {
        anims.forEach((a) => { a.currentTime = i * STEP + (on ? 0 : STEP * 0.95); });
        mark();
      });
    });
    flow.classList.add('live');
    run(true);
    mark();
    setInterval(mark, 200);
  }

  const box = document.getElementById('suche');
  if (box) {
    const rows = [...document.querySelectorAll('#geraete tbody tr')], out = document.getElementById('treffer');
    const norm = (s) => s.toLowerCase().replace(/[\s\-.]+/g, '');
    const text = rows.map((r) => norm(r.textContent));
    document.getElementById('suchfeld').hidden = false;
    const run = () => {
      const words = box.value.trim().split(/\s+/).map(norm);
      let n = 0;
      rows.forEach((r, i) => { const hit = words.every((w) => text[i].includes(w)); r.hidden = !hit; n += hit; });
      out.textContent = !box.value.trim() ? '' : n === 1 ? '1 Treffer' : n ? `${n} Treffer`
        : 'Kein Treffer. Das Gerät kann trotzdem funktionieren, wenn es Standardtelegramme nach OMS sendet.';
    };
    box.addEventListener('input', run);
    run();
  }
})();
