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
