// Zero-dependency UI gateway (Node >= 18). Serves ui/index.html and exposes POST /api/price,
// which shells out to the C++ engine. No npm packages => nothing to pin or break.
const http = require('http');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { execFile } = require('child_process');

const ENGINE = path.join(__dirname, '..', 'build', 'ypx');
const DATA = path.join(__dirname, '..', 'data');
const PORT = Number(process.env.PORT || 8080);
const clean = (value) => String(value ?? '').replace(/[,\r\n]/g, ' ').trim(); // CSV-injection guard

http.createServer((request, response) => {
  if (request.method === 'GET' && (request.url === '/' || request.url === '/index.html')) {
    response.writeHead(200, { 'Content-Type': 'text/html; charset=utf-8' });
    return fs.createReadStream(path.join(__dirname, 'index.html')).pipe(response);
  }
  if (request.method === 'POST' && request.url === '/api/price') {
    let body = '';
    request.on('data', (chunk) => { body += chunk; if (body.length > 1e6) request.destroy(); });
    request.on('end', () => {
      let rows;
      try { rows = JSON.parse(body).rows; if (!Array.isArray(rows) || rows.length > 1000) throw new Error(); }
      catch { response.writeHead(400); return response.end('{"error":"invalid JSON body"}'); }
      const csv = rows.map((r) => ['id', 'issue', 'maturity', 'coupon_pct', 'frequency', 'day_count', 'bdc', 'settlement', 'mode', 'value']
        .map((key) => clean(r[key])).join(',')).join('\n');
      const file = path.join(os.tmpdir(), `ypx-${process.pid}-${Date.now()}.csv`);
      fs.writeFileSync(file, csv);
      execFile(ENGINE, ['price', '--input', file, '--holidays', path.join(DATA, 'holidays.txt'), '--curve', path.join(DATA, 'sample_curve.csv'), '--threads', '1'],
        { timeout: 10000 }, (error, stdout) => {
          fs.unlink(file, () => {});
          if (error) { response.writeHead(500); return response.end('{"error":"engine failure"}'); }
          const [header, ...lines] = stdout.trim().split('\n');
          const columns = header.split(',');
          const results = lines.map((line) => Object.fromEntries(line.split(',').map((cell, i) => [columns[i], cell])));
          response.writeHead(200, { 'Content-Type': 'application/json' });
          response.end(JSON.stringify({ results }));
        });
    });
    return;
  }
  response.writeHead(404); response.end();
}).listen(PORT, () => console.log(`Bond pricing UI on http://localhost:${PORT}`));
