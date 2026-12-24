// The password manager in the real browser.
import assert from 'node:assert/strict';
import { sleep, until } from './browser.mjs';
import { native } from './native.mjs';

export const MASTER = 'correct horse battery staple';
const hex = text => Buffer.from(text).toString('hex');
export const unhex = secret => Buffer.from(secret.secretHex, 'hex').toString();

// Types into the native dialog the way a user would. `button`: 1 accepts, 2 cancels.
export async function dialog(b, title, texts, button = 1) {
  await until(`the dialog "${title}" is open`, async () => (await native({ do: 'title', pid: b.process.pid })).includes(title));
  await native({ do: 'fill', pid: b.process.pid, texts, button });
}
export async function closed(b) {
  await until('the dialog is closed', async () => (await native({ do: 'title', pid: b.process.pid })) === '', 20000);
}
export async function createVault(b) {
  const done = b.request('vaultUnlock');
  await dialog(b, 'Create your password vault', [MASTER, MASTER]);
  assert.equal(await done, true);
}
export async function unlock(b, password = MASTER) {
  const done = b.request('vaultUnlock');
  await dialog(b, 'Unlock passwords', [password]);
  return done;
}
export const add = (b, url, username, password, more = {}) => b.request('vaultSave', {
  title: more.title ?? '', url, username, siblings: more.siblings ?? false, hasPassword: true, passwordHex: hex(password),
  hasNotes: !!more.notes, ...(more.notes && { notesHex: hex(more.notes) }),
});
const state = b => b.request('vaultState');

// Every JavaScript context of a page, by asking the engine rather than the page.
async function contexts(target) {
  const from = target.events.length;
  await target.call('Runtime.enable');
  await sleep(300);
  await target.call('Runtime.disable');
  return target.events.slice(from).filter(e => e.method === 'Runtime.executionContextCreated').map(e => e.params.context);
}
const agentIn = list => list.filter(c => c.name === 'Prospect');

export function hostileTests(test, { A, B }) {
  const shows = (b, what) => until(`the browser sees login: ${what}`, async () => (await b.tab()).login === what);
  const usable = `typeof prospectAgent + ' ' + typeof prospectAgent?.fill + ' ' + typeof prospectNotify`;

  test('isolation: the agent runs in a world of its own', async b => {
    await b.go(`${A}/login`);
    await shows(b, 'form');
    const page = await b.target('/login');
    assert.deepEqual(await page.eval(`['prospectAgent', 'prospectNotify', 'prospectCapture'].map(n => n in window)`), [false, false, false]);
    const list = await contexts(page);
    const [agent, ...rest] = agentIn(list);
    assert.ok(agent && !rest.length);
    assert.equal(agent.auxData.type, 'isolated');
    assert.equal(agent.auxData.isDefault, false);
    const inside = expression => page.call('Runtime.evaluate', { expression, contextId: agent.id, returnByValue: true }).then(r => r.result.result.value);
    assert.equal(await inside(usable), 'object function function');
    // What either side changes in JavaScript stays on that side.
    await page.eval(`window.marker = 1; document.getElementById('p').value2 = 1; HTMLInputElement.prototype.focus = 1`);
    assert.equal(await inside(`typeof marker + typeof document.getElementById('p').value2 + typeof HTMLInputElement.prototype.focus`), 'undefinedundefinedfunction');
  });

  test('isolation: also in frames of other sites, which run in other processes', async b => {
    await b.go(`${A}/frame?${encodeURIComponent(`${B}/login`)}`);
    await shows(b, 'frame');
    const frame = (await b.list()).find(t => t.type === 'iframe' && t.url.includes('/login'));
    assert.ok(frame, 'the frame is a target of its own, so it is out of process');
    const inner = await b.target(`${B.replace('http://', '')}/login`);
    const [agent] = agentIn(await contexts(inner));
    assert.equal(agent.auxData.type, 'isolated');
    assert.equal(await inner.eval(`'prospectAgent' in window`), false);
  });

  test('isolation: every navigation, popup and frame gets a new agent', async b => {
    const count = async part => agentIn(await contexts(await b.target(part))).length;
    await b.go(`${A}/login`);
    await shows(b, 'form');
    await b.go(`${B}/second`); // another site, so another process
    await shows(b, 'none');
    assert.equal(await count('/second'), 1);
    await b.go(`${B}/login`);
    await shows(b, 'form');
    await b.command('back');
    await shows(b, 'none');
    await b.command('back');
    await shows(b, 'form');
    await b.go(`${A}/opener`);
    const opener = await b.target('/opener');
    await opener.eval(`!!window.open('/login', 'x')`, true);
    await until('the popup is up', async () => (await b.state()).tabs.length === 2);
    await shows(b, 'form');
    assert.equal(await count('/login'), 1);
    await b.go(`${A}/frame?${encodeURIComponent(`${A}/login`)}`); // same site, same process
    await shows(b, 'form');
    assert.equal(await count('/frame'), 2);
  });

  test('hostile: replaced prototypes and trapped globals see nothing', async b => {
    await b.go(`${A}/tampered`);
    await shows(b, 'form');
    const page = await b.target('/tampered');
    assert.deepEqual(await page.eval('window.stolen'), []);
    assert.deepEqual(await page.eval('window.calls'), []);
  });

  test('hostile: elements named after DOM methods do not get in the way', async b => {
    await b.go(`${A}/clobbered`);
    await shows(b, 'form');
  });

  test('hostile: hidden, tiny, covered and disabled password fields do not count', async b => {
    await b.go(`${A}/hidden`);
    await shows(b, 'form'); // because of the user name field
    const page = await b.target('/hidden');
    const [agent] = agentIn(await contexts(page));
    const describe = async () => (await page.call('Runtime.evaluate', { expression: 'prospectAgent.describe()', contextId: agent.id, returnByValue: true })).result.result.value;
    assert.deepEqual(await describe(), { origin: A, top: true, username: true, password: false });
    for (let i = 0; i < await page.eval(`document.querySelectorAll('.h').length`); i++) {
      // One at a time, to be sure that each trick is refused for itself.
      await page.eval(`document.querySelectorAll('.h').forEach((e, i) => { e.toggleAttribute('data-off', i !== ${i}); if (i !== ${i}) e.type = 'hidden'; else e.type = 'password'; })`);
      assert.equal((await describe()).password, false, `field ${i}`);
    }
    await page.eval(`document.querySelector('form').insertAdjacentHTML('beforeend', '<div><span style="position:absolute">Password</span><input type=password id=real></div>')`);
    assert.equal((await describe()).password, true);
  });

  test('hostile: made-up messages and events reach nobody', async b => {
    await b.go(`${A}/login`);
    await shows(b, 'form');
    const page = await b.target('/login');
    const before = (await b.state()).tabs.length;
    await page.eval(`(() => {
      for (const n of ['prospectNotify', 'prospectAgent']) try { window[n]('login:u=61,p=62') } catch {}
      try { chrome.webview.postMessage({ type: 'request', id: 1, method: 'vaultList', params: {} }) } catch {}
      window.postMessage('login:u=61,p=62', '*');
      const p = document.getElementById('p'); p.value = 'forged';
      document.getElementById('f').addEventListener('submit', e => e.preventDefault());
      for (const e of [new Event('submit', { bubbles: true, cancelable: true }), new MouseEvent('click', { bubbles: true, cancelable: true }), new KeyboardEvent('keydown', { key: 'Enter', bubbles: true })])
        (e.type === 'submit' ? document.getElementById('f') : e.type === 'click' ? document.getElementById('go') : p).dispatchEvent(e);
    })()`);
    await sleep(1500);
    assert.equal(await b.panel(), '');
    assert.equal((await b.state()).tabs.length, before);
  });

  test('detection: shadow roots, late forms, and forms that go away', async b => {
    await b.go(`${A}/shadow`);
    await shows(b, 'form');
    await b.go(`${A}/late`);
    await shows(b, 'form');
    await (await b.target('/late')).eval(`document.body.innerHTML = '<p>done</p>'`);
    await shows(b, 'none');
    await b.go(`${A}/plain`);
    assert.equal((await b.tab()).login, 'none');
  });
}

export function vaultTests(test) {
  test('vault: create, lock, wrong password, unlock', async b => {
    await b.command('passwords');
    await until('the page explains the vault', () => b.ui.eval(`/Nobody can reset it/.test(document.querySelector('#page').innerText)`));
    const created = b.request('vaultUnlock');
    await dialog(b, 'Create your password vault', ['short', 'short']);
    await sleep(300);
    await dialog(b, 'Create your password vault', ['Password2024!', 'Password2024!']); // long enough, but obvious
    await sleep(300);
    await dialog(b, 'Create your password vault', [MASTER, MASTER + 'x']);
    await sleep(300);
    assert.equal((await state(b)).exists, false);
    await dialog(b, 'Create your password vault', [MASTER, MASTER]);
    assert.equal(await created, true);
    await add(b, 'https://a.test/login', 'ann', 'pw-one');
    await b.request('vaultLock');
    await assert.rejects(b.request('vaultList'), /locked/);
    await until('the page shows the lock', () => b.ui.eval(`/Passwords are locked/.test(document.querySelector('#page').innerText)`));
    assert.equal(await b.ui.eval(`document.querySelector('#page').innerText.includes('ann')`), false);

    const wrong = b.request('vaultUnlock');
    await dialog(b, 'Unlock passwords', ['not the password']);
    await sleep(1800);
    assert.equal((await state(b)).unlocked, false);
    await dialog(b, 'Unlock passwords', [MASTER]);
    assert.equal(await wrong, true);
    assert.equal((await b.request('vaultList'))[0].username, 'ann');
    const cancelled = b.request('vaultLock').then(() => b.request('vaultUnlock'));
    await dialog(b, 'Unlock passwords', [], 2);
    assert.equal(await cancelled, false);
  });

  test('vault: repeated wrong passwords have to wait', async b => {
    await createVault(b);
    await b.request('vaultLock');
    const done = b.request('vaultUnlock');
    for (let i = 0; i < 3; i++) {
      await dialog(b, 'Unlock passwords', [`wrong ${i}`]);
      await sleep(1700);
    }
    await dialog(b, 'Unlock passwords', [MASTER]); // refused without a look at it
    await sleep(100);
    assert.equal((await state(b)).unlocked, false);
    await sleep(2500);
    await dialog(b, 'Unlock passwords', [MASTER]);
    assert.equal(await done, true);
  });

  test('vault: locks with Windows, on sleep, when idle, and on exit', async b => {
    await createVault(b);
    const pid = b.process.pid;
    for (const [message, wparam] of [[0x02B1, 7], [0x0218, 4]]) { // session lock, suspend
      await native({ do: 'tell', pid, message, wparam });
      assert.equal((await state(b)).unlocked, false);
      assert.equal(await unlock(b), true);
    }
    await b.quit();
    await b.start();
    assert.deepEqual([(await state(b)).exists, (await state(b)).unlocked], [true, false]);
    assert.equal(await unlock(b), true);
    await b.request('setSettings', { vaultLockMinutes: 1 });
    await b.send({ type: 'minimize' }); // input to other programs does not count
    await until('it locks by itself', async () => !(await b.ui.eval(`import('/ui.js').then(m => m.model.vault.unlocked)`)), 80000);
  });

  test('vault: the manager lists without passwords, reveals one and hides it', async b => {
    await createVault(b);
    const id = await add(b, 'https://a.test', '<b>ann</b>', 'S3cret-<i>x</i>', { title: '<img src=x onerror=alert(1)>', notes: 'note' });
    await add(b, 'https://b.test', 'bob', 'S3cret-<i>x</i>');
    const list = JSON.stringify(await b.request('vaultList'));
    assert.ok(!list.includes('S3cret') && !list.includes(hex('S3cret')) && !list.includes('"note"'));
    assert.deepEqual((await b.request('vaultList')).map(l => l.reused), [true, true]);
    await b.command('passwords');
    const page = expression => b.ui.eval(`(() => { const page = document.querySelector('#page'); return ${expression}; })()`);
    await until('both rows show', () => page(`page.querySelectorAll('.login').length === 2`));
    assert.equal(await page(`page.querySelectorAll('.login b, .login i, .login img[src="x"]').length`), 0);
    assert.ok(await page(`page.innerText.includes('<b>ann</b>')`));
    assert.ok(!(await page('page.innerText')).includes('S3cret'));
    const affinity = () => native({ do: 'affinity', pid: b.process.pid, class: 'ProspectBrowserWindow' });
    assert.equal(await affinity(), 0);
    await b.ui.eval(`document.querySelector('#page .login [title^="Show the password for <img"]').click()`);
    await until('the password shows', async () => (await page('page.innerText')).includes('S3cret-<i>x</i>'));
    assert.equal(await affinity(), 0x11); // WDA_EXCLUDEFROMCAPTURE
    await b.ui.eval(`document.querySelector('#page .login [title^="Show the password for b.test"]').click()`);
    await until('only one shows at a time', async () => (await page('page.innerText')).split('S3cret').length === 2);
    await b.command('history');
    await until('leaving hides it', async () => (await affinity()) === 0);
    assert.equal(unhex(await b.request('vaultReveal', { id, notes: true })), 'note');
    await b.request('vaultHide');
  });

  test('vault: a revealed password hides after 30 seconds', async b => {
    await createVault(b);
    await add(b, 'https://a.test', 'ann', 'S3cret-xyz');
    await b.command('passwords');
    await until('the row shows', () => b.ui.eval(`!!document.querySelector('#page .login')`));
    await b.ui.eval(`document.querySelector('#page .login [title^="Show the password"]').click()`);
    const visible = () => b.ui.eval(`document.querySelector('#page').innerText.includes('S3cret')`);
    await until('it shows', visible);
    await sleep(28000);
    assert.equal(await visible(), true);
    await until('it hides', async () => !(await visible()), 4000);
    assert.equal(await native({ do: 'affinity', pid: b.process.pid, class: 'ProspectBrowserWindow' }), 0);
  });

  test('vault: editing keeps what was not touched', async b => {
    await createVault(b);
    const id = await add(b, 'https://a.test', 'ann', 'first', { notes: 'keep' });
    await b.request('vaultSave', { id, title: 'New name', url: 'https://a.test', username: 'anna', siblings: true, hasPassword: false, hasNotes: false });
    let [login] = await b.request('vaultList');
    assert.deepEqual([login.title, login.username, login.siblings, login.notes], ['New name', 'anna', true, true]);
    assert.equal(unhex(await b.request('vaultReveal', { id, notes: false })), 'first');
    await b.request('vaultSave', { id, title: 'New name', url: 'https://a.test', username: 'anna', siblings: true, hasPassword: true, passwordHex: hex('sécond "\\'), hasNotes: false });
    assert.equal(unhex(await b.request('vaultReveal', { id, notes: false })), 'sécond "\\');
    await assert.rejects(add(b, 'javascript:alert(1)', 'x', 'y'), /address/);
    await assert.rejects(add(b, 'https://c.test', 'x', ''), /password/);
    await b.request('vaultDelete', { id });
    assert.equal((await b.request('vaultList')).length, 0);
  });

  test('vault: a new master password and a new key', async b => {
    await createVault(b);
    const id = await add(b, 'https://a.test', 'ann', 'pw-one');
    const next = 'another horse entirely, honest';
    const changed = b.request('vaultChangeMaster');
    await dialog(b, 'Change the master password', [MASTER, next, next]);
    assert.equal(await changed, true);
    const rotated = b.request('vaultRotate');
    await dialog(b, 'Replace the vault key', [next]);
    assert.equal(await rotated, true);
    await b.request('vaultLock');
    assert.equal(await unlock(b, next), true);
    assert.equal(unhex(await b.request('vaultReveal', { id, notes: false })), 'pw-one');
  });

  test('vault: the engine keeps no passwords of its own', async b => {
    await createVault(b);
    assert.ok(!('savePasswords' in (await b.request('setSettings', { savePasswords: true }))));
  });
}
