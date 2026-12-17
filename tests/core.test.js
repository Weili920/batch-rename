// Checks the pure functions of src/ui.html: the code between its "core" and "page" marker lines.
// Run: node tests/core.test.js
'use strict';
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert/strict');

const html = fs.readFileSync(path.join(__dirname, '..', 'src', 'ui.html'), 'utf8');
const from = html.indexOf('// ---------- core (pure: no DOM) ----------');
const to = html.indexOf('// ---------- page ----------');
assert.ok(from > 0 && to > from, 'marker lines not found in src/ui.html');
const ctx = vm.createContext({});
vm.runInContext(html.slice(from, to), ctx);
const get = name => vm.runInContext(name, ctx);
const plain = v => JSON.parse(JSON.stringify(v));

let failed = 0, passed = 0;
function test(name, fn) {
  try {
    fn();
    passed++;
  } catch (e) {
    failed++;
    console.log(`FAIL ${name}\n  ${e.message.split('\n').join('\n  ')}`);
  }
}

const WORDS = get('WORDS'), setLanguage = get('setLanguage'), tr = get('tr');
const DEFAULT_RULES = get('DEFAULT_RULES'), cleanRules = get('cleanRules'), splitName = get('splitName');
const findReplace = get('findReplace'), formatDate = get('formatDate'), changeCase = get('changeCase');
const newName = get('newName'), nameProblem = get('nameProblem'), sortFiles = get('sortFiles');
const preview = get('preview'), mergeFiles = get('mergeFiles'), applyMoves = get('applyMoves');

const rules = o => ({ ...plain(DEFAULT_RULES), ...o });
const file = (name, o = {}) => ({ path: 'C:\\p\\' + name, folder: 'C:\\p', name, size: 1, modified: '2026-12-17 10:00:00', taken: '', on: true, ...o });
const names = (files, r, sib = {}) => plain(preview(files, rules(r), sib)).map(x => x.name);
const statuses = (files, r, sib = {}) => plain(preview(files, rules(r), sib)).map(x => x.status);

test('both languages have the same words', () => {
  assert.deepEqual(Object.keys(WORDS['zh-TW']).sort(), Object.keys(WORDS.en).sort());
});

test('every data-t, data-tip key and tr() key exists', () => {
  for (const m of html.matchAll(/data-(?:t|tip)="([^"]+)"/g)) assert.ok(WORDS.en[m[1]] !== undefined, m[1]);
  for (const m of html.matchAll(/\btr\('([A-Za-z_]+)'[,)]/g)) assert.ok(WORDS.en[m[1]] !== undefined, m[1]);
});

test('every name problem and rename error has words', () => {
  for (const p of ['empty', 'chars', 'end', 'reserved', 'long', 'dup', 'exists', 'same', 'off']) assert.ok(WORDS.en['st_' + p], p);
  for (const e of ['exists', 'missing', 'denied', 'inUse', 'invalid', 'dup']) assert.ok(WORDS.en['err_' + e], e);
});

test('words with something in them', () => {
  assert.equal(tr('renameN', 5), 'Rename 5 files');
  setLanguage('zh-TW');
  assert.equal(tr('renameN', 5), '改名 5 個檔案');
  setLanguage('en');
});

test('cleanRules', () => {
  assert.deepEqual(plain(cleanRules(null)), plain(DEFAULT_RULES));
  const r = plain(cleanRules({ find: 'a', regex: true, start: -5, step: 0, digits: 20, dateFormat: 'nope', nameCase: 'upper', order: 'size', template: '' }));
  assert.equal(r.find, 'a');
  assert.equal(r.regex, true);
  assert.equal(r.start, 0);
  assert.equal(r.step, 1);
  assert.equal(r.digits, 9);
  assert.equal(r.dateFormat, 'YYYY-MM-DD');
  assert.equal(r.nameCase, 'upper');
  assert.equal(r.order, 'size');
  assert.equal(r.template, '{name}');
  assert.equal(cleanRules({ regex: 'yes' }).regex, false);
});

test('splitName', () => {
  assert.deepEqual(plain(splitName('photo.final.JPG')), ['photo.final', '.JPG']);
  assert.deepEqual(plain(splitName('.gitignore')), ['.gitignore', '']);
  assert.deepEqual(plain(splitName('README')), ['README', '']);
  assert.deepEqual(plain(splitName('a.')), ['a', '.']);
});

test('findReplace: plain text', () => {
  assert.equal(findReplace('IMG_001 img', rules({ find: 'img', replace: 'Photo' })).text, 'Photo_001 Photo');
  assert.equal(findReplace('IMG_001 img', rules({ find: 'img', replace: 'Photo', matchCase: true })).text, 'IMG_001 Photo');
  assert.equal(findReplace('a.b.c', rules({ find: '.', replace: '-' })).text, 'a-b-c');  // not a pattern
  assert.equal(findReplace('price', rules({ find: 'price', replace: '$1 $&' })).text, '$1 $&');  // taken as it is
  assert.equal(findReplace('same', rules({ find: '' })).text, 'same');
});

test('findReplace: regular expressions', () => {
  assert.equal(findReplace('IMG_0042', rules({ find: '^IMG_(\\d+)$', replace: 'photo-$1', regex: true })).text, 'photo-0042');
  assert.equal(findReplace('a1b22c', rules({ find: '\\d+', replace: '#', regex: true })).text, 'a#b#c');
  assert.equal(findReplace('ABC abc', rules({ find: 'abc', replace: 'x', regex: true, matchCase: true })).text, 'ABC x');
  const bad = findReplace('x', rules({ find: '(', regex: true }));
  assert.ok(bad.error);
  assert.equal(bad.text, 'x');
});

test('formatDate', () => {
  const s = '2026-12-17 14:30:05';
  assert.equal(formatDate(s, 'YYYY-MM-DD'), '2026-12-17');
  assert.equal(formatDate(s, 'YYYYMMDD'), '20261217');
  assert.equal(formatDate(s, 'YYYY-MM-DD HH.mm.ss'), '2026-12-17 14.30.05');
  assert.equal(formatDate(s, 'YYYYMMDD_HHmmss'), '20261217_143005');
  assert.equal(formatDate(s, 'YYYY-MM'), '2026-12');
  assert.equal(formatDate('', 'YYYY-MM-DD'), '');
  assert.equal(formatDate('junk', 'YYYY-MM-DD'), '');
});

test('changeCase', () => {
  assert.equal(changeCase('Hello World', 'lower'), 'hello world');
  assert.equal(changeCase('Hello World', 'upper'), 'HELLO WORLD');
  assert.equal(changeCase('my HOLIDAY_photo-one (two)', 'title'), 'My Holiday_Photo-One (Two)');
  assert.equal(changeCase('élan vital', 'title'), 'Élan Vital');
  assert.equal(changeCase('As Is', ''), 'As Is');
});

test('newName: template, numbers, dates, folder', () => {
  const f = file('IMG_7.jpg', { taken: '2025-06-07 08:09:10', folder: 'D:\\Trips\\Japan' });
  assert.equal(newName(f, 0, rules({})).name, 'IMG_7.jpg');
  assert.equal(newName(f, 0, rules({ template: 'Trip {n}' })).name, 'Trip 001.jpg');
  assert.equal(newName(f, 4, rules({ template: '{n}', start: 10, step: 5, digits: 2 })).name, '30.jpg');
  assert.equal(newName(f, 0, rules({ template: '{date} {name}' })).name, '2025-06-07 IMG_7.jpg');
  assert.equal(newName(f, 0, rules({ template: '{modified}', dateFormat: 'YYYYMMDD_HHmmss' })).name, '20261217_100000.jpg');
  assert.equal(newName(f, 0, rules({ template: '{folder}-{n}', digits: 1 })).name, 'Japan-1.jpg');
  assert.equal(newName(file('x.txt', { folder: 'C:\\' }), 0, rules({ template: '{folder}' })).name, 'C.txt');
  // No photo date: the date the file was changed.
  assert.equal(newName(file('a.png'), 0, rules({ template: '{date}' })).name, '2026-12-17.png');
  // Unknown braces stay as they are.
  assert.equal(newName(f, 0, rules({ template: '{name}{x}' })).name, 'IMG_7{x}.jpg');
});

test('newName: case and the extension', () => {
  const f = file('My Photo.JPG');
  assert.equal(newName(f, 0, rules({ nameCase: 'lower', extCase: 'lower' })).name, 'my photo.jpg');
  assert.equal(newName(f, 0, rules({ nameCase: 'upper' })).name, 'MY PHOTO.JPG');
  assert.equal(newName(f, 0, rules({ find: 'jpg', replace: 'png', withExt: true })).name, 'My Photo.png');
  assert.equal(newName(f, 0, rules({ find: 'jpg', replace: 'png' })).name, 'My Photo.JPG');  // the extension is left alone
  assert.equal(newName(f, 0, rules({ find: '(', regex: true })).error !== undefined, true);
});

test('nameProblem is core.h NameProblem', () => {
  for (const ok of ['photo.jpg', '.gitignore', 'a b', '中文名稱.txt', 'COM0', 'COM10', 'CONSOLE', 'icon.png', 'LPT', 'a'.repeat(255)])
    assert.equal(nameProblem(ok), '', ok);
  const bad = { '': 'empty', 'a:b': 'chars', 'a?': 'chars', 'a/b': 'chars', 'a\\b': 'chars', 'x\ty': 'chars', 'a<b>': 'chars', '"q"': 'chars',
    'a|b': 'chars', 'a*': 'chars', 'name.': 'end', 'name ': 'end', '...': 'end', 'CON': 'reserved', 'con.txt': 'reserved', 'Nul': 'reserved',
    'aux .log': 'reserved', 'COM1': 'reserved', 'lpt9.doc': 'reserved', ['a'.repeat(256)]: 'long' };
  for (const [name, why] of Object.entries(bad)) assert.equal(nameProblem(name), why, JSON.stringify(name));
});

test('sortFiles', () => {
  const fs_ = [file('b10.txt', { size: 3, modified: '2026-01-03 00:00:00' }), file('b9.txt', { size: 1, modified: '2026-01-01 00:00:00', taken: '2026-02-01 00:00:00' }),
    file('A.txt', { size: 2, modified: '2026-01-02 00:00:00' })];
  assert.deepEqual(plain(sortFiles(fs_, 'added')).map(f => f.name), ['b10.txt', 'b9.txt', 'A.txt']);
  assert.deepEqual(plain(sortFiles(fs_, 'name')).map(f => f.name), ['A.txt', 'b9.txt', 'b10.txt']);
  assert.deepEqual(plain(sortFiles(fs_, 'size')).map(f => f.name), ['b9.txt', 'A.txt', 'b10.txt']);
  assert.deepEqual(plain(sortFiles(fs_, 'modified')).map(f => f.name), ['b9.txt', 'A.txt', 'b10.txt']);
  assert.deepEqual(plain(sortFiles(fs_, 'date')).map(f => f.name), ['A.txt', 'b10.txt', 'b9.txt']);  // b9 was taken later
  assert.equal(fs_[0].name, 'b10.txt');  // not sorted in place
});

test('preview: numbering skips files left out', () => {
  const list = [file('a.txt'), file('b.txt', { on: false }), file('c.txt')];
  assert.deepEqual(names(list, { template: '{n}', digits: 1 }), ['1.txt', 'b.txt', '2.txt']);
  assert.deepEqual(statuses(list, { template: '{n}', digits: 1 }), ['ok', 'off', 'ok']);
});

test('preview: unchanged, invalid and rule errors', () => {
  assert.deepEqual(statuses([file('a.txt')], {}), ['same']);
  const bad = plain(preview([file('a.txt')], rules({ template: 'a:b' }), {}));
  assert.equal(bad[0].status, 'bad');
  assert.equal(bad[0].why, 'chars');
  assert.deepEqual(statuses([file('a.txt'), file('b.txt')], { find: '[', regex: true }), ['error', 'error']);
  assert.deepEqual(statuses([file('a.txt')], { nameCase: 'upper' }), ['ok']);  // a change of case is a change
});

test('preview: two files getting one name', () => {
  assert.deepEqual(statuses([file('a.txt'), file('b.txt')], { template: 'same' }), ['dup', 'dup']);
  // In different folders it's fine.
  assert.deepEqual(statuses([file('a.txt'), file('b.txt', { folder: 'C:\\q', path: 'C:\\q\\b.txt' })], { template: 'same' }), ['ok', 'ok']);
  // Case doesn't make names different in Windows.
  assert.deepEqual(statuses([file('a.txt'), file('B.txt')], { template: 'b' }), ['dup', 'dup']);
  assert.deepEqual(statuses([file('x1.txt'), file('X2.txt')], { find: '\\d', replace: '', regex: true }), ['dup', 'dup']);
});

test('preview: names already in the folder', () => {
  const sib = { 'c:\\p': new Set(['a.txt', 'b.txt', 'taken.txt']) };
  assert.deepEqual(statuses([file('a.txt')], { template: 'taken' }, sib), ['exists']);
  assert.deepEqual(statuses([file('a.txt')], { template: 'TAKEN' }, sib), ['exists']);  // whatever the case
  assert.deepEqual(statuses([file('a.txt')], { template: 'free' }, sib), ['ok']);
  // b.txt stays (left out), so a.txt can't take its name.
  assert.deepEqual(statuses([file('a.txt'), file('b.txt', { on: false })], { find: 'a', replace: 'b' }, sib), ['dup', 'off']);
  // A change of case only: the name "in the folder" is this file's own.
  assert.deepEqual(statuses([file('a.txt')], { nameCase: 'upper' }, sib), ['ok']);
});

test('preview: a name given up by a file of the list is free', () => {
  // 1 -> 2 while 2 -> 3: both fine.
  const sib = { 'c:\\p': new Set(['1.txt', '2.txt']) };
  const list = [file('1.txt'), file('2.txt')];
  assert.deepEqual(names(list, { template: '{n}', start: 2, digits: 1 }, sib), ['2.txt', '3.txt']);
  assert.deepEqual(statuses(list, { template: '{n}', start: 2, digits: 1 }, sib), ['ok', 'ok']);
});

test('preview: a file that can\'t be renamed keeps its name, which can block another', () => {
  // 2 -> 3 fails (3.txt is another file in the folder), so 2.txt stays, and 1 -> 2 clashes with it.
  const sib = { 'c:\\p': new Set(['1.txt', '2.txt', '3.txt']) };
  const list = [file('1.txt'), file('2.txt')];
  assert.deepEqual(statuses(list, { template: '{n}', start: 2, digits: 1 }, sib), ['dup', 'exists']);
  // A file that keeps its name (unchanged) blocks one that wants it.
  const r2 = { find: '^a$', replace: 'b', regex: true };
  assert.deepEqual(statuses([file('a.txt'), file('b.txt', { on: true })], r2, { 'c:\\p': new Set(['a.txt', 'b.txt']) }), ['dup', 'same']);
});

test('mergeFiles skips paths already listed', () => {
  const a = [{ path: 'C:\\p\\A.txt', name: 'A.txt', on: true }];
  const m = plain(mergeFiles(a, [{ path: 'c:\\p\\a.txt', name: 'a.txt' }, { path: 'C:\\p\\b.txt', name: 'b.txt' }, { path: 'C:\\p\\b.txt', name: 'b.txt' }]));
  assert.equal(m.added, 1);
  assert.deepEqual(m.files.map(f => f.name), ['A.txt', 'b.txt']);
  assert.equal(m.files[1].on, true);
});

test('applyMoves', () => {
  const list = [file('a.txt'), file('b.txt')];
  const out = plain(applyMoves(list, [{ from: 'c:\\p\\a.txt', to: 'C:\\p\\x.txt', error: '' }, { from: 'C:\\p\\b.txt', to: 'C:\\p\\y.txt', error: 'denied' }]));
  assert.equal(out[0].path, 'C:\\p\\x.txt');
  assert.equal(out[0].name, 'x.txt');
  assert.equal(out[1].name, 'b.txt');
});

console.log(`${passed} passed, ${failed} failed`);
process.exitCode = failed ? 1 : 0;
