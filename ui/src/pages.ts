import { bookmarksPage } from './bookmarks.js';
import { byId } from './dom.js';
import { historyPage } from './history.js';
import { newTabPage } from './newtab.js';
import { problemPage } from './problem.js';
import type { PageName, Tab } from './protocol.js';
import { settingsPage } from './settings.js';

// The internal pages live in this document, behind the page area. They never run inside a tab,
// so nothing a site does can reach them.
export interface Page {
  element: HTMLElement;
  update?(tab: Tab): void;
}

const factories: Partial<Record<PageName, () => Page>> = {
  newtab: newTabPage,
  settings: settingsPage,
  history: historyPage,
  bookmarks: bookmarksPage,
  error: problemPage,
  certificate: problemPage,
  crash: problemPage,
};

let current: { key: string; page: Page } | null = null;

export function renderPage(tab: Tab): void {
  const factory = factories[tab.page];
  const key = factory ? `${tab.id} ${tab.page}` : '';
  if (key !== (current?.key ?? '')) {
    current = factory ? { key, page: factory() } : null;
    byId('page').replaceChildren(...(current ? [current.page.element] : []));
    byId('page').scrollTop = 0;
  }
  current?.page.update?.(tab);
}
