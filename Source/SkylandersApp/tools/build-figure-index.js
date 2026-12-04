#!/usr/bin/env node
/*
 * Builds www/assets/dump/figure_index.json, which maps a figure's
 * "characterId:variantId" (read from block 1 of the tag) to the library
 * .dump path(s) it corresponds to. Used by the NFC import to identify
 * a scanned physical figure.
 *
 * Run after adding/removing dumps:  node tools/build-figure-index.js
 */
const fs = require('fs');
const path = require('path');

const WWW = path.join(__dirname, '..', 'www');
const DUMP_DIR = path.join(WWW, 'assets', 'dump');
const IMAGE_LIST = path.join(WWW, 'assets', 'SkylandersImages', 'file_list.json');
const OUT = path.join(DUMP_DIR, 'figure_index.json');

// Same traversal StorageManager.init() uses, so the index only points at
// files that actually show up in the library.
const libraryFiles = new Set();
(function parse(node, cur) {
    if (node.type === 'directory' || node.children) {
        const p = node.name !== 'SkylandersImages' ? [...cur, node.name] : cur;
        (node.children || []).forEach(c => parse(c, p));
    } else if (node.name.endsWith('.png')) {
        libraryFiles.add([...cur, node.name.replace('.png', '.dump')].join('/'));
    }
})(JSON.parse(fs.readFileSync(IMAGE_LIST, 'utf8')), []);

const index = {};
let count = 0;
for (const rel of libraryFiles) {
    const abs = path.join(DUMP_DIR, ...rel.split('/'));
    if (!fs.existsSync(abs)) continue;
    const buf = fs.readFileSync(abs);
    if (buf.length !== 1024) continue;
    const key = buf.readUInt16LE(0x10) + ':' + buf.readUInt16LE(0x1C);
    (index[key] = index[key] || []).push(rel);
    count++;
}
// Shortest name first: "Fire Reactor.dump" before "Fire Reactor 3.dump".
for (const k of Object.keys(index)) index[k].sort((a, b) => a.length - b.length || a.localeCompare(b));

fs.writeFileSync(OUT, JSON.stringify(index));
const multi = Object.entries(index).filter(([, v]) => v.length > 1);
console.log(`Indexed ${count} library dumps into ${Object.keys(index).length} figure IDs (${multi.length} shared).`);
multi.forEach(([k, v]) => console.log('  ' + k + ' -> ' + v.join(' | ')));

// figure_block0.json: "characterId:variantId" -> block 0 (hex) of every .dump
// shipped with the app, library or not. Cards people flash themselves don't
// always take the dump's UID, so their keys only match the original's; the
// NFC reader tries these to find which dump a card was written from.
const blocks = {};
let dumps = 0;
(function walk(dir) {
    for (const e of fs.readdirSync(dir, { withFileTypes: true })) {
        const abs = path.join(dir, e.name);
        if (e.isDirectory()) { walk(abs); continue; }
        if (!e.name.endsWith('.dump')) continue;
        const buf = fs.readFileSync(abs);
        if (buf.length !== 1024) continue;
        const key = buf.readUInt16LE(0x10) + ':' + buf.readUInt16LE(0x1C);
        const hex = buf.subarray(0, 16).toString('hex').toUpperCase();
        const list = (blocks[key] = blocks[key] || []);
        if (!list.includes(hex)) list.push(hex);
        dumps++;
    }
})(DUMP_DIR);
fs.writeFileSync(path.join(DUMP_DIR, 'figure_block0.json'), JSON.stringify(blocks));
const uids = Object.values(blocks).reduce((n, l) => n + l.length, 0);
console.log(`Saved ${uids} distinct block 0s from ${dumps} dumps for copied-card lookups.`);
