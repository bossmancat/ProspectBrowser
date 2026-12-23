import { siteIcons } from './bookmarksbar.js';
import { openOverlay, request, send } from './bridge.js';
import { art, h, hostOf } from './dom.js';
import { icon, siteIcon } from './icons.js';
import { pointOf } from './menus.js';
import type { Page } from './pages.js';
import type { Settings } from './protocol.js';
import { model } from './ui.js';

type Site = Settings['pinnedSites'][number];
const save = (pinnedSites: Site[]) => request('setSettings', { pinnedSites });

async function editSite(sites: Site[], index: number): Promise<void> {
  const site = sites[index];
  const result = (await openOverlay('form', {
    title: site ? 'Edit site' : 'Pin a site',
    fields: [
      { name: 'url', label: 'Address', value: site?.url ?? '' },
      { name: 'title', label: 'Name (optional)', value: site?.title ?? '' },
    ],
    accept: site ? 'Save' : 'Pin',
  })) as { url: string; title: string } | null;
  let url = result?.url.trim() ?? '';
  if (!url) return;
  if (!/^[a-z][a-z0-9+.-]*:\/\//i.test(url)) url = `https://${url}`;
  const parsed = URL.parse(url);
  if (!parsed || !/^https?:$/.test(parsed.protocol)) return;
  const next = [...sites];
  next[index] = { url: parsed.href, title: result!.title.trim() || parsed.host.replace(/^www\./, '') };
  await save(next);
}

export function newTabPage(): Page {
  const input = h('input', {
    class: 'field', type: 'text', spellcheck: false, autocomplete: 'off',
    aria: { label: 'Search the web or enter an address' },
  });
  const form = h('form', { class: 'search', onsubmit: (event: SubmitEvent) => {
    event.preventDefault();
    if (input.value.trim()) send({ type: 'submit', text: input.value });
  } }, icon('search'), input);
  const grid = h('div', { class: 'sites' });
  const note = h('p', { class: 'muted note', hidden: true },
    'This is a private window. History, cookies and site data are kept in memory and are gone once the last private window closes. Files you download and bookmarks you save stay.');
  const element = h('div', { class: 'newtab dotted' },
    h('div', { class: 'greeting' },
      h('h1', { class: 'wordmark' }, 'Prospect', h('span', { lang: 'ja', aria: { hidden: 'true' } }, 'プロスペクト')),
      art('cat', 'perched')),
    form, note, grid, art('helmet', 'corner'));

  let drawn = '';
  const update = () => {
    const settings = model.settings!;
    const sites = settings.pinnedSites;
    note.hidden = !model.state?.private;
    input.placeholder = 'Search or enter address';
    const iconOf = siteIcons(sites.map(s => s.url), update);
    const signature = JSON.stringify(sites.map(s => [s, iconOf(s.url)?.length]));
    if (signature === drawn) return;
    drawn = signature;
    grid.replaceChildren(
      ...sites.map((site, index) => {
        const tile = h('button', {
          type: 'button', class: 'site', title: site.url,
          onclick: event => send({ type: 'open', url: site.url, background: event.ctrlKey }),
        }, siteIcon(iconOf(site.url)), h('span', { class: 'ellipsis' }, site.title || hostOf(site.url)));
        tile.addEventListener('auxclick', event => {
          if (event.button === 1) send({ type: 'open', url: site.url, background: true });
        });
        tile.addEventListener('contextmenu', async event => {
          event.preventDefault();
          const action = await openOverlay('menu', {
            items: [
              { id: 'edit', label: 'Edit' },
              { id: 'left', label: 'Move left', enabled: index > 0 },
              { id: 'right', label: 'Move right', enabled: index < sites.length - 1 },
              { id: 'remove', label: 'Remove' },
            ],
            point: pointOf(event, tile),
          });
          const next = [...sites];
          if (action === 'edit') await editSite(sites, index);
          else if (action === 'remove') await save(next.toSpliced(index, 1));
          else if (action === 'left' || action === 'right') {
            next.splice(index, 1);
            next.splice(action === 'left' ? index - 1 : index + 1, 0, site);
            await save(next);
          }
        });
        return tile;
      }),
      h('button', { type: 'button', class: 'site add', hidden: sites.length >= 24, onclick: () => void editSite(sites, sites.length) },
        icon('add'), h('span', { class: 'ellipsis' }, 'Pin a site')),
    );
  };
  return { element, update };
}
