// app.js: the page's behavior. It sends requests to api.php, which runs the C++ program, and draws the JSON that comes back.
'use strict';                                                       // catch silly mistakes early

const $ = (sel) => document.querySelector(sel);                     // short names for finding page elements
const $$ = (sel) => Array.from(document.querySelectorAll(sel));
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));   // makes text safe to put into HTML
const num = (n) => Number(n).toLocaleString('en-US');                // 1234567 -> "1,234,567"
const capFirst = (s) => s.charAt(0).toUpperCase() + s.slice(1);     // quicksort -> Quicksort
const usd = (cents) => {                                            // 123456 -> "$1,234.56"
  const neg = cents < 0; const c = Math.abs(cents);
  const whole = Math.floor(c / 100).toString().replace(/\B(?=(\d{3})+(?!\d))/g, ',');
  return (neg ? '-$' : '$') + whole + '.' + String(c % 100).padStart(2, '0');
};
const usdShort = (cents) => {                                       // 9633163120 -> "$96.3M" (for the middle of the donut)
  const d = cents / 100;
  return d >= 1e6 ? '$' + (d / 1e6).toFixed(1) + 'M' : d >= 1e3 ? '$' + (d / 1e3).toFixed(1) + 'K' : usd(cents);
};
const EMOJI = ['\u{1F35C}', '\u{1F68C}', '\u{1F39F}️', '✈️', '\u{1F4DA}', '\u{1F9F8}', '\u{1F457}', '\u{1F4FA}', '\u{1F6D2}', '\u{1F4A1}', '✨'];   // one emoji per category number
const PALETTE = ['#f9a8c9', '#9ccdf7', '#c3a8f2', '#8fd9c6', '#f7d56e', '#ffb59e', '#f2a0e0', '#a9b9f5', '#a8dd8a', '#f5c97a', '#cfc6da'];   // donut colors, same order

// ---- time display: anything faster than a microsecond (a nanosecond-scale time) is rounded UP to 1 microsecond ----
const usOf = (ms) => { const u = ms * 1000; return u <= 1 ? 1 : (u < 1000 ? Math.ceil(u) : u); };   // microseconds as they are shown
const dur = (ms) => {                                               // 0.0004 ms -> "1 µs", 0.044 ms -> "44 µs", 12.3 ms -> "12.30 ms"
  const u = usOf(ms);
  if (u < 1000) return u + ' µs';
  const m = u / 1000;
  return m < 100 ? m.toFixed(2) + ' ms' : m < 1000 ? Math.round(m) + ' ms' : (m / 1000).toFixed(2) + ' s';
};

let categories = [];                                                // category names, filled from the server
let totalRecords = 0;                                               // how many transactions are loaded
let searchMode = 'owes';                                            // which side of the Search toggle is on
let selectedCat = 0;                                                // category chosen in the Add tab
let ledgerStale = false;                                            // true when the Ledger must reload (after adding or deleting)
const ledger = { offset: 0, limit: 24, total: 0, rows: [] };        // what the Ledger tab is showing

const working = () => '<p class="working"><span>\u{1F497}</span><span>\u{1F497}</span><span>\u{1F497}</span>&nbsp; Working… big data files can take a few seconds.</p>';
const errBox = (e) => '<div class="error">' + esc(e.message || e) + '</div>';

async function call(action, params = {}) {                          // ask api.php to run one command
  const body = new URLSearchParams({ action, dataset: $('#dataset').value, ...params });   // the form data we send
  const res = await fetch('api.php', { method: 'POST', body });     // send it
  const text = await res.text();                                    // read the answer
  let data;                                                         // the answer as an object
  try { data = JSON.parse(text); }                                  // it should be JSON
  catch (e) { throw new Error('The server did not send JSON. Is PHP running? First characters: ' + text.slice(0, 200)); }
  if (data.error) throw new Error(data.error);                      // the C++ program or api.php reported a problem
  return data;                                                      // success
}

async function run(button, out, makeHtml) {                         // run a command, show "Working...", then show the result or the error
  const label = button.textContent;                                 // remember the button text
  button.disabled = true; button.textContent = 'Running…';     // block double clicks
  out.innerHTML = working();
  try { out.innerHTML = await makeHtml(); }                         // draw the result
  catch (e) { out.innerHTML = errBox(e); }                          // or the error
  finally { button.disabled = false; button.textContent = label; }  // re-enable the button
}

// ---- small drawing helpers ----
function lanes(items) {                                             // timing "race lanes" on a log scale: left = faster, right = slower
  const us = items.map((i) => usOf(i.ms));                          // the microsecond values that are displayed
  const logs = us.map((u) => Math.log10(u)); const lo = Math.min(...logs); const hi = Math.max(...logs); const fastest = Math.min(...us);
  return '<div class="lanes">' + items.map((i, k) => {
    const ratio = us[k] / fastest;                                  // how many times slower than the fastest shown time
    const pos = hi === lo ? 50 : 6 + 88 * (logs[k] - lo) / (hi - lo);   // bead position along the track
    const fast = ratio < 1.05;                                      // tied for fastest
    const note = fast ? 'fastest \u{1F451}' : (ratio >= 10 ? Math.round(ratio) : ratio.toFixed(1)) + '× slower';
    return '<div class="lane"><div class="lname">' + esc(i.name) + (i.sub ? '<small>' + esc(i.sub) + '</small>' : '') + '</div>' +
      '<div class="track"><span class="bead' + (fast ? ' fast' : '') + '" style="left:' + pos.toFixed(1) + '%"></span></div>' +
      '<div class="lval">' + dur(i.ms) + '<small>' + note + (i.extra ? ' · ' + esc(i.extra) : '') + '</small></div></div>';
  }).join('') + '<div class="axis"><span>← faster</span><span>slower →</span></div></div>';
}

const avatar = (id) => '<i class="av a' + (id % 6) + '">' + String(id).slice(-2) + '</i>';   // a colored circle with the last two digits

function note(t, opts = {}) {                                       // one transaction as a sticky note
  return '<article class="note c' + t.cat + '">' +
    '<div class="n-top"><span class="tag">' + (EMOJI[t.cat] || '✨') + ' ' + esc(t.category) + '</span><span class="n-amt">' + usd(t.cents) + '</span></div>' +
    '<div class="n-flow"><button class="who" data-cuny="' + t.from + '" title="Copy this CUNY ID">' + avatar(t.from) + '<span>' + t.from + '</span><em>owes</em></button>' +
    '<span class="arrow">→</span>' +
    '<button class="who" data-cuny="' + t.to + '" title="Copy this CUNY ID">' + avatar(t.to) + '<span>' + t.to + '</span><em>is owed</em></button></div>' +
    '<div class="n-foot"><button class="num" data-txn="' + t.id + '" title="Copy this transaction number">#' + t.id + '</button><span>' + esc(t.when) + '</span></div>' +
    (opts.del ? '<button class="del" data-del="' + t.id + '">Delete this transaction</button>' : '') + '</article>';
}
const notes = (rows, opts, empty) => rows.length ? '<div class="notes">' + rows.map((r) => note(r, opts)).join('') + '</div>' : '<p class="muted">' + (empty || 'Nothing here yet.') + '</p>';

// Heading for a list that may be cut short: fewer than 20 results -> just the count; otherwise "First 20 ... (of N)".
const listHeading = (shown, total, one, many) => total < 20 ? num(total) + ' ' + (total === 1 ? one : many) : 'First ' + num(shown) + ' ' + many + (total > shown ? ' (of ' + num(total) + ')' : '');
const bubble = (value, label) => '<div class="bubble"><b>' + value + '</b><span>' + esc(label) + '</span></div>';

function donut(parts, centerTop, centerBottom) {                    // ring chart from [{value, color}]
  const R = 70; const C = 2 * Math.PI * R; const sum = parts.reduce((a, p) => a + p.value, 0) || 1; let acc = 0;
  const segs = parts.map((p) => {
    const len = p.value / sum * C;
    const s = '<circle r="' + R + '" cx="90" cy="90" fill="none" stroke="' + p.color + '" stroke-width="30" stroke-dasharray="' + len.toFixed(2) + ' ' + (C - len).toFixed(2) + '" stroke-dashoffset="' + (-acc).toFixed(2) + '" transform="rotate(-90 90 90)"/>';
    acc += len; return s;
  }).join('');
  return '<svg viewBox="0 0 180 180" width="190" height="190" role="img" aria-label="Chart">' + segs + '<circle r="52" cx="90" cy="90" fill="#fff"/>' +
    '<text x="90" y="86" text-anchor="middle" font-size="12" fill="#8c7b98" font-family="Nunito,sans-serif" font-weight="700">' + esc(centerTop) + '</text>' +
    '<text x="90" y="107" text-anchor="middle" font-size="17" fill="#4b3a57" font-family="Fredoka,sans-serif" font-weight="600">' + esc(centerBottom) + '</text></svg>';
}

// ---- copy to clipboard + little message ----
async function copyText(text) {                                     // works on http://localhost and falls back for older browsers
  try { await navigator.clipboard.writeText(text); return true; }
  catch (e) {
    const ta = document.createElement('textarea'); ta.value = text; ta.style.cssText = 'position:fixed;opacity:0';
    document.body.appendChild(ta); ta.select(); let ok = false;
    try { ok = document.execCommand('copy'); } catch (_) { ok = false; }
    ta.remove(); return ok;
  }
}
let toastTimer;
function toast(msg) {                                               // the pink pill at the bottom
  const t = $('#toast'); t.textContent = msg; t.classList.add('show');
  clearTimeout(toastTimer); toastTimer = setTimeout(() => t.classList.remove('show'), 2400);
}
async function randomRow() {                                        // a random transaction, so you can grab a real ID
  const d = await call('list', { offset: Math.floor(Math.random() * Math.max(1, totalRecords)), limit: 1 });
  return d.rows[0];
}

// ---- start-up: data files and info ----
async function loadInfo() {                                         // show how many transactions are loaded
  const d = await call('info');                                     // ask the C++ program (reads only the file header)
  categories = d.categories; totalRecords = d.n;
  $('#add-cats').innerHTML = categories.map((c, i) => '<button type="button" class="cat c' + i + (i === selectedCat ? ' on' : '') + '" data-cat="' + i + '">' + EMOJI[i] + ' ' + esc(c) + '</button>').join('');
  $('#info').innerHTML = '<span>' + num(d.n) + ' transactions</span><span>' + num(d.people) + ' members</span>' + (d.added ? '<span>' + d.added + ' added by you</span>' : '');
}
async function loadDatasets() {                                     // fill the data-file drop-down
  const res = await fetch('api.php?action=datasets');               // list the .bin files
  const d = await res.json();                                       // the list
  if (d.error) throw new Error(d.error);
  if (!d.datasets.length) throw new Error('No .bin files found in ' + d.dir + '. Generate data first (bash run_all.sh) and check config.php.');
  $('#dataset').innerHTML = d.datasets.map((x) => '<option value="' + esc(x.name) + '">' + esc(x.name) + ' (' + x.mb + ' MB)</option>').join('');
  if (d.datasets.some((x) => x.name === d.default)) $('#dataset').value = d.default;   // preselect the default file
}

// ---------- Ledger ----------
async function loadLedger() {                                       // show one page of the data
  const out = $('#ledger-out'); out.innerHTML = working(); ledgerStale = false;
  try {
    const d = await call('list', { offset: ledger.offset, limit: ledger.limit });
    ledger.total = d.total; ledger.offset = d.offset; ledger.rows = d.rows;
    $('#led-page').value = Math.floor(d.offset / ledger.limit) + 1;
    $('#led-of').textContent = 'of ' + num(Math.max(1, Math.ceil(d.total / ledger.limit)));
    out.innerHTML = notes(d.rows) + '<p class="small">Showing transactions ' + num(d.offset + 1) + ' to ' + num(d.offset + d.rows.length) + ' of ' + num(d.total) + '.</p>';
  } catch (e) { out.innerHTML = errBox(e); }
}
const pageCount = () => Math.max(1, Math.ceil(ledger.total / ledger.limit));
$('#led-prev').addEventListener('click', () => { ledger.offset = Math.max(0, ledger.offset - ledger.limit); loadLedger(); });
$('#led-next').addEventListener('click', () => { if (ledger.offset + ledger.limit < ledger.total) { ledger.offset += ledger.limit; loadLedger(); } });
$('#led-page').addEventListener('change', () => {
  const p = Math.min(pageCount(), Math.max(1, parseInt($('#led-page').value, 10) || 1));
  ledger.offset = (p - 1) * ledger.limit; loadLedger();
});
$('#led-size').addEventListener('change', () => { ledger.limit = parseInt($('#led-size').value, 10); ledger.offset = Math.floor(ledger.offset / ledger.limit) * ledger.limit; loadLedger(); });
$('#led-shuffle').addEventListener('click', () => { ledger.offset = Math.floor(Math.random() * pageCount()) * ledger.limit; loadLedger(); });
$('#led-copy-cuny').addEventListener('click', async () => {
  const ids = Array.from(new Set(ledger.rows.flatMap((t) => [t.from, t.to])));
  toast((await copyText(ids.join('\n'))) ? 'Copied ' + ids.length + ' CUNY IDs (one per line)' : 'Could not copy. Select the IDs by hand instead.');
});
$('#led-copy-txn').addEventListener('click', async () => {
  const ids = ledger.rows.map((t) => t.id);
  toast((await copyText(ids.join('\n'))) ? 'Copied ' + ids.length + ' transaction numbers' : 'Could not copy. Select the numbers by hand instead.');
});

// ---------- Sort ----------
$('#sort-run').addEventListener('click', () => run($('#sort-run'), $('#sort-out'), async () => {
  const d = await call('sort', { field: $('#sort-field').value, order: $('#sort-order').value, limit: 20 });
  const big = { quicksort: 'O(n log n) average', mergesort: 'O(n log n)', heapsort: 'O(n log n)', radixsort: 'O(n) for fixed-size keys' };   // complexity labels
  const items = d.algorithms.map((a) => ({ name: capFirst(a.name), sub: big[a.name] + (a.taught ? '' : ' · not taught in class'), ms: a.ms, extra: a.ok ? 'sorted correctly' : 'WRONG ORDER' }));
  return '<h3>Time to sort (median of 3 runs)</h3>' + lanes(items) +
    '<h3>' + listHeading(d.rows.length, totalRecords, 'transaction', 'transactions') + ', sorted by ' + (d.field === 'time' ? 'time' : 'amount') + ', ' + (d.order === 'desc' ? 'high to low' : 'low to high') + '</h3>' + notes(d.rows);
}));

// ---------- Search ----------
$$('.seg button').forEach((b) => b.addEventListener('click', () => {   // the Owes / Is owed switch
  searchMode = b.dataset.mode;
  $$('.seg button').forEach((x) => x.classList.toggle('on', x === b));
}));
$('#search-random').addEventListener('click', async () => {         // fill in a CUNY ID that really appears in the data
  try { const t = await randomRow(); if (t) { $('#search-id').value = t.from; toast('Random member ' + t.from); } }
  catch (e) { $('#search-out').innerHTML = errBox(e); }
});
$('#search-run').addEventListener('click', () => run($('#search-run'), $('#search-out'), async () => {
  const d = await call('search', { mode: searchMode, cuny: $('#search-id').value.trim(), limit: 20 });
  const owes = d.mode === 'owes';
  const items = d.algorithms.map((a) => ({ name: capFirst(a.name), sub: a.big_o, ms: a.us / 1000 }));   // the API gives microseconds
  return '<div class="bubbles">' + bubble(num(d.matches), 'transactions found') + bubble(usd(d.totalCents), owes ? 'total this member OWES' : 'total OWED to this member') +
    bubble(d.agree ? 'yes' : 'NO', 'all three algorithms agree') + '</div>' +
    '<h3>Time per search (median of 7 runs)</h3>' + lanes(items) +
    '<p class="small">One-time preparation, paid before searching: sorting a copy for binary search took ' + dur(d.prepSortMs) + ' and building the hash index took ' + dur(d.prepHashMs) + '. Linear scan needs no preparation.</p>' +
    '<h3>' + listHeading(d.rows.length, d.matches, 'match', 'matches') + '</h3>' + notes(d.rows, {}, 'No transactions for this CUNY ID in this role.');
}));

// ---------- Add ----------
$('#add-cats').addEventListener('click', (e) => {                   // pick a category chip
  const b = e.target.closest('[data-cat]'); if (!b) return;
  selectedCat = parseInt(b.dataset.cat, 10);
  $$('#add-cats .cat').forEach((x) => x.classList.toggle('on', x === b));
});
async function refreshAdded() {                                     // the list of transactions added through the page, each with a delete button
  const out = $('#added-out');
  try { const d = await call('added'); out.innerHTML = notes(d.rows, { del: true }, 'Nothing added yet. Transactions you add show up here.'); }
  catch (e) { out.innerHTML = errBox(e); }
}
$('#add-run').addEventListener('click', () => run($('#add-run'), $('#add-out'), async () => {
  const d = await call('add', { from: $('#add-from').value.trim(), to: $('#add-to').value.trim(), dollars: $('#add-dollars').value.trim(), cat: selectedCat });
  ledgerStale = true;
  await loadInfo(); await refreshAdded();                           // refresh the count and the list
  return '<div class="ok">Added! It now counts in search, stats and settle.</div>' + notes([d.txn]);
}));
document.addEventListener('click', async (e) => {                   // tap a CUNY ID or a transaction number anywhere to copy it
  const c = e.target.closest('[data-cuny]');
  if (c) { const id = c.dataset.cuny; $('#search-id').value = id; await copyText(id); toast('Copied CUNY ID ' + id + ' (also in the Search box)'); return; }
  const n = e.target.closest('[data-txn]');
  if (n) { const id = n.dataset.txn; $('#lookup-id').value = id; await copyText(id); toast('Copied transaction #' + id + ' (also in the Look up box)'); }
});
document.addEventListener('click', async (e) => {                   // delete ONE added transaction
  const b = e.target.closest('[data-del]'); if (!b) return;
  b.disabled = true;
  try { await call('delete', { id: b.dataset.del }); ledgerStale = true; toast('Deleted transaction #' + b.dataset.del); await loadInfo(); await refreshAdded(); }
  catch (err) { b.disabled = false; toast(err.message); }
});

// ---------- Look up ----------
$('#lookup-random').addEventListener('click', async () => {
  try { const t = await randomRow(); if (t) { $('#lookup-id').value = t.id; toast('Random transaction #' + t.id); } }
  catch (e) { $('#lookup-out').innerHTML = errBox(e); }
});
$('#lookup-run').addEventListener('click', () => run($('#lookup-run'), $('#lookup-out'), async () => {
  const d = await call('lookup', { id: $('#lookup-id').value.trim() });
  const items = d.algorithms.map((a) => ({ name: capFirst(a.name), sub: a.big_o, ms: a.us / 1000 }));
  return (d.found ? '<h3>Transaction #' + d.id + '</h3>' + notes([d.txn]) : '<div class="error">No transaction with number ' + d.id + '.</div>') +
    '<h3>Time per lookup (median of 101 runs)</h3>' + lanes(items) +
    '<p class="small">All four algorithms agree: ' + (d.agree ? 'yes' : 'NO') + '. Building the hash table first took ' + dur(d.prepHashMs) + ' (a one-time cost). Binary and interpolation search work because transaction numbers are in order.</p>';
}));

// ---------- Stats ----------
$('#stats-run').addEventListener('click', () => run($('#stats-run'), $('#stats-out'), async () => {
  const d = await call('stats');
  const pct = d.possible ? Math.round(d.covered / d.possible * 1000) / 10 : 0;   // share of the possible CUNY IDs that have transactions
  const cov = donut([{ value: d.covered, color: '#f48fb1' }, { value: Math.max(0, d.possible - d.covered), color: '#dcefff' }], 'CUNY IDs', pct + '%');
  const cats = d.categories.map((c, i) => ({ value: c.totalCents, color: PALETTE[i % PALETTE.length], c, i }));
  const sum = cats.reduce((a, p) => a + p.value, 0) || 1;
  return '<h3>Who is in the club</h3><div class="split">' + cov +
    '<div><p class="ring-title">' + num(d.covered) + ' of ' + num(d.possible) + '</p><p class="muted">possible CUNY IDs have at least one transaction.<br>' + num(d.bothRoles) + ' appear both as someone who owes and someone who is owed.</p></div></div>' +
    '<h3>The numbers</h3><div class="bubbles">' + bubble(num(d.n), 'transactions') + bubble(usd(d.totalCents), 'total money moved') + bubble(usd(d.avgCents) + ' / ' + usd(d.medianCents), 'average / median amount') +
    bubble(usd(d.minCents) + ' to ' + usd(d.maxCents), 'smallest to largest') + bubble(num(d.creditors) + ' / ' + num(d.debtors), 'members owed money / who owe money') +
    bubble(d.bestCreditor.cuny, 'biggest creditor, is owed ' + usd(d.bestCreditor.cents)) + bubble(d.bestDebtor.cuny, 'biggest debtor, owes ' + usd(d.bestDebtor.cents)) + '</div>' +
    '<p class="small">Time range (UTC): ' + esc(d.from) + ' to ' + esc(d.to) + '</p>' +
    '<h3>Where the money goes</h3><div class="split">' + donut(cats, 'total', usdShort(d.totalCents)) +
    '<div class="legend">' + cats.map((p) => '<div class="leg"><i style="background:' + p.color + '"></i>' + EMOJI[p.i] + ' ' + esc(p.c.name) + '<span>' + (p.value / sum * 100).toFixed(1) + '% · ' + usd(p.value) + ' · ' + num(p.c.count) + ' txns</span></div>').join('') + '</div></div>';
}));

// ---------- Settle ----------
$('#settle-run').addEventListener('click', () => run($('#settle-run'), $('#settle-out'), async () => {
  const d = await call('settle', { limit: 25 });
  const exact = d.exactGroups ? 'On the ' + num(d.exactGroups) + ' pods of 20 members or fewer, the exact optimum is ' + num(d.optimal) + ' payments and greedy used ' + num(d.greedyOnThose) + '.' : '';
  const skipped = d.skipped ? ' ' + num(d.skipped) + ' pod(s) had more than 20 members, so the exact method was skipped for them.' : '';
  const items = [{ name: 'Net balances', sub: 'O(n)', ms: d.msNet }, { name: 'Pods', sub: 'union-find', ms: d.msGroups },
    { name: 'Greedy payments', sub: 'two heaps, O(k log k)', ms: d.msGreedy }, { name: 'Exact optimum', sub: 'bitmask DP, pods of 20 or fewer', ms: d.msDp }];
  const pays = d.payments.map((p) => '<div class="pay"><button class="who" data-cuny="' + p.from + '">' + avatar(p.from) + '<span>' + p.from + '</span></button><span class="arrow">→</span>' +
    '<button class="who" data-cuny="' + p.to + '">' + avatar(p.to) + '<span>' + p.to + '</span></button><span class="amt">' + usd(p.cents) + '</span></div>').join('');
  return '<div class="ba"><div class="blob"><b>' + num(d.before) + '</b><span>transactions before</span></div><span class="big-arrow">→</span>' +
    '<div class="blob pink"><b>' + num(d.after) + '</b><span>payments after</span></div><span class="badge">' + d.pct.toFixed(2) + '% of the original</span></div>' +
    '<div class="bubbles">' + bubble(num(d.groups), 'pods (largest has ' + num(d.largestGroup) + ' members)') + bubble(d.verified ? 'YES' : 'NO', 'every balance exactly 0 afterwards') + '</div>' +
    '<p class="small">' + esc((exact + skipped).trim()) + '</p>' +
    '<h3>Time per step</h3>' + lanes(items) +
    '<h3>' + listHeading(d.payments.length, d.after, 'payment', 'payments') + ' (the member on the left pays the one on the right)</h3><div class="pays">' + pays + '</div>';
}));

// ---------- tabs and start-up ----------
$$('.nav').forEach((b) => b.addEventListener('click', () => {       // switch pages
  $$('.nav').forEach((x) => x.classList.toggle('active', x === b));
  $$('.page').forEach((p) => p.classList.toggle('active', p.id === 'tab-' + b.dataset.tab));
  if (b.dataset.tab === 'add') refreshAdded();                      // always show the current list
  if (b.dataset.tab === 'ledger' && ledgerStale) loadLedger();      // pick up added or deleted transactions
  window.scrollTo({ top: 0, behavior: 'smooth' });
}));
$('#dataset').addEventListener('change', async () => {              // a different data file: clear old results and reload
  $$('.out').forEach((o) => { o.innerHTML = ''; });
  try { await loadInfo(); ledger.offset = 0; await loadLedger(); await refreshAdded(); }
  catch (e) { $('#info').innerHTML = ''; $('#ledger-out').innerHTML = errBox(e); }
});
loadDatasets().then(loadInfo).then(loadLedger).catch((e) => {       // first load: show any setup problem on the page
  $('#info').innerHTML = '';
  $('#ledger-out').innerHTML = errBox(e);
});
