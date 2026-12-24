import { openOverlay, request, send } from './bridge.js';
import { byId } from './dom.js';
import type { FormField, MenuItem, Rect } from './protocol.js';
import { BOOKMARKS_BAR, OTHER_BOOKMARKS } from './protocol.js';
import { model } from './ui.js';

export function rectOf(element: Element): Rect {
  const { x, y, width, height } = element.getBoundingClientRect();
  return { x, y, width, height };
}

// Where a context menu goes: at the mouse, or under the element when it came from the keyboard.
export function pointOf(event: MouseEvent, element: Element): [number, number] {
  const box = element.getBoundingClientRect();
  const keyboard = event.clientX === 0 && event.clientY === 0 ? true : event.button !== 2;
  const [x, y] = keyboard ? [box.left + 8, box.bottom] : [event.clientX, event.clientY];
  return [Math.round(x * devicePixelRatio), Math.round(y * devicePixelRatio)];
}

export async function showMainMenu(): Promise<void> {
  const items: MenuItem[] = [
    { id: 'new-tab', label: 'New tab', shortcut: 'Ctrl+T', icon: 'add' },
    { id: 'new-window', label: 'New window', shortcut: 'Ctrl+N', icon: 'windows' },
    { id: 'new-private-window', label: 'New private window', shortcut: 'Ctrl+Shift+N', icon: 'private' },
    { separator: true },
    { id: 'bookmarks', label: 'Bookmarks', shortcut: 'Ctrl+Shift+O', icon: 'bookmark' },
    { id: 'history', label: 'History', shortcut: 'Ctrl+H', icon: 'history' },
    { id: 'passwords', label: 'Passwords', icon: 'key' },
    { id: 'downloads', label: 'Downloads', shortcut: 'Ctrl+J', icon: 'download' },
    { separator: true },
    { id: 'zoom-in', label: 'Zoom in', shortcut: 'Ctrl++' },
    { id: 'zoom-out', label: 'Zoom out', shortcut: 'Ctrl+-' },
    { id: 'zoom-reset', label: 'Actual size', shortcut: 'Ctrl+0' },
    { id: 'fullscreen', label: 'Full screen', shortcut: 'F11' },
    { separator: true },
    { id: 'find', label: 'Find in page', shortcut: 'Ctrl+F' },
    { id: 'print', label: 'Print', shortcut: 'Ctrl+P' },
    { id: 'save-page', label: 'Save page as', shortcut: 'Ctrl+S' },
    { id: 'devtools', label: 'Developer tools', shortcut: 'F12' },
    { id: 'task-manager', label: 'Task manager', shortcut: 'Shift+Esc' },
    { separator: true },
    ...(model.vault.unlocked ? [{ id: 'lock-passwords', label: 'Lock passwords', icon: 'lock' }] : []),
    { id: 'settings', label: 'Settings', icon: 'settings' },
    { id: 'quit', label: 'Exit' },
  ];
  const id = await openOverlay('menu', { items, anchor: rectOf(byId('menu-button')), art: true });
  if (typeof id === 'string') send({ type: 'command', name: id });
}

// ---- Bookmark menus and forms, shared by the bar, the address bar and the bookmarks page

function folderOptions(exclude?: number): { value: string; label: string }[] {
  const out: { value: string; label: string }[] = [];
  const walk = (id: number, depth: number) => {
    const folder = model.bookmarks.find(b => b.id === id);
    if (!folder || id === exclude) return;
    out.push({ value: String(id), label: '\u2003'.repeat(depth) + folder.title });
    for (const child of model.bookmarks) if (child.parent === id && child.folder) walk(child.id, depth + 1);
  };
  walk(BOOKMARKS_BAR, 0);
  walk(OTHER_BOOKMARKS, 0);
  return out;
}

export async function editBookmark(id: number, anchor?: Rect, title?: string): Promise<void> {
  const item = model.bookmarks.find(b => b.id === id);
  if (!item) return;
  const fields: FormField[] = [{ name: 'title', label: 'Name', value: item.title }];
  if (!item.folder) fields.push({ name: 'url', label: 'Address', value: item.url });
  fields.push({ name: 'parent', label: 'Folder', value: String(item.parent), options: folderOptions(item.folder ? id : undefined) });
  const result = (await openOverlay('form', {
    title: title ?? (item.folder ? 'Edit folder' : 'Edit bookmark'), fields, accept: 'Done', remove: 'Remove', ...(anchor && { anchor }),
  })) as Record<string, string> | 'remove' | null;
  if (result === 'remove') await request('deleteBookmark', { id });
  else if (result) {
    const parent = Number(result.parent);
    await request('editBookmark', {
      id, title: result.title!.trim() || item.title, url: result.url?.trim() || item.url, ...(parent !== item.parent && { parent }),
    });
  }
}

export async function newFolder(parent: number): Promise<void> {
  const result = (await openOverlay('form', {
    title: 'New folder', fields: [{ name: 'title', label: 'Name', value: '' }], accept: 'Create',
  })) as Record<string, string> | null;
  if (result?.title?.trim()) await request('addBookmark', { parent, folder: true, title: result.title.trim(), url: '' });
}

export async function showBookmarkMenu(id: number, event: MouseEvent, element: Element): Promise<void> {
  const item = model.bookmarks.find(b => b.id === id);
  if (!item) return;
  const urls = item.folder ? model.bookmarks.filter(b => b.parent === id && !b.folder).map(b => b.url) : [item.url];
  const siblings = model.bookmarks.filter(b => b.parent === item.parent);
  const index = siblings.indexOf(item);
  const action = await openOverlay('menu', {
    items: [
      { id: 'open', label: item.folder ? `Open all (${urls.length})` : 'Open in new tab', enabled: urls.length > 0 },
      { separator: true },
      { id: 'edit', label: 'Edit' },
      { id: 'earlier', label: 'Move earlier', enabled: index > 0 },
      { id: 'later', label: 'Move later', enabled: index < siblings.length - 1 },
      { id: 'delete', label: 'Delete' },
      { separator: true },
      { id: 'folder', label: 'New folder' },
      { id: 'manage', label: 'All bookmarks' },
    ],
    point: pointOf(event, element),
  });
  if (action === 'open') for (const url of urls) send({ type: 'open', url, background: true });
  else if (action === 'edit') await editBookmark(id);
  else if (action === 'earlier') await request('moveBookmark', { id, parent: item.parent, index: index - 1 });
  else if (action === 'later') await request('moveBookmark', { id, parent: item.parent, index: index + 1 });
  else if (action === 'delete') await request('deleteBookmark', { id });
  else if (action === 'folder') await newFolder(item.folder ? id : item.parent);
  else if (action === 'manage') send({ type: 'command', name: 'bookmarks' });
}
