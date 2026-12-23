// Pages and files for the end-to-end tests. "localhost" and "127.0.0.1" act as two sites.
import { createServer } from 'node:http';

const pages = {
  '/plain': '<title>Plain</title><p>Dark text on whatever the browser provides.</p>',
  '/dark': '<title>Dark</title><style>html{background:#000;color:#fff}</style><p>dark</p>',
  '/second': '<title>Second</title><p>second page</p>',
  '/scheme': '<title>Scheme</title><script>document.title=matchMedia("(prefers-color-scheme: dark)").matches?"dark":"light"</script>',
  '/evil-title': '<title>&lt;img src=x onerror=alert(1)&gt;</title><p>x</p>',
  '/opener': `<title>Opener</title><script>onmessage=e=>{document.title='got '+e.data}</script>
    <a id=blank target=_blank href=/second>blank</a><a id=file target=_blank href=/slow.bin>file</a>`,
  '/child': `<title>Child</title><script>opener.postMessage('token','*');setTimeout(close,300)</script>`,
  '/media': '<title>Media</title><p>media</p>',
  '/unsaved': `<title>Unsaved</title><script>onbeforeunload=e=>{e.preventDefault()}</script><p>draft</p>`,
  '/tone': '<title>Tone</title><p>tone</p>',
  '/bridge': '<title>Bridge</title><p>bridge</p>',
};

export function serve() {
  const seen = [];
  const server = createServer((request, response) => {
    const url = new URL(request.url, 'http://x');
    seen.push(url.pathname);
    if (pages[url.pathname]) {
      response.setHeader('Content-Type', 'text/html; charset=utf-8');
      if (url.pathname === '/plain') response.setHeader('Set-Cookie', 'visited=1; Max-Age=86400');
      return response.end(pages[url.pathname]);
    }
    if (url.pathname === '/redirect') return response.writeHead(302, { Location: '/second' }).end();
    if (url.pathname === '/hang') return undefined; // never answers
    if (url.pathname === '/abort') return request.socket.destroy();
    if (url.pathname === '/missing') return response.writeHead(404, { 'Content-Type': 'text/html' }).end('<title>Own 404</title>custom not found');
    if (url.pathname === '/file.txt') {
      response.writeHead(200, { 'Content-Type': 'application/octet-stream', 'Content-Disposition': 'attachment; filename="file.txt"', 'Content-Length': 5 });
      return response.end('hello');
    }
    if (url.pathname === '/slow.bin') { // 4 MB at about 1 MB/s, resumable
      const total = 4 << 20;
      const from = Number(/bytes=(\d+)/.exec(request.headers.range ?? '')?.[1] ?? 0);
      response.writeHead(from ? 206 : 200, {
        'Content-Type': 'application/octet-stream', 'Accept-Ranges': 'bytes', ETag: '"v1"', 'Content-Length': total - from,
        'Content-Disposition': 'attachment; filename="slow.bin"', ...(from && { 'Content-Range': `bytes ${from}-${total - 1}/${total}` }),
      });
      let sent = from;
      const timer = setInterval(() => {
        const size = Math.min(65536, total - sent);
        if (size) response.write(Buffer.alloc(size, 7));
        sent += size;
        if (sent >= total) { clearInterval(timer); response.end(); }
      }, 60);
      return response.on('close', () => clearInterval(timer));
    }
    return response.writeHead(204).end();
  });
  return new Promise(resolve => server.listen(0, '127.0.0.1', () => resolve({ port: server.address().port, seen, close: () => server.close() })));
}
