#!/usr/bin/env node
'use strict';
const fs = require('fs');

const ttcPath = process.argv[2];
const outPath = process.argv[3];
const index = parseInt(process.argv[4] || '0', 10);

const buf = fs.readFileSync(ttcPath);
if (buf.toString('ascii', 0, 4) !== 'ttcf') {
  console.error('Not a TTC file:', ttcPath);
  process.exit(1);
}

const numFonts = buf.readUInt32BE(8);
if (index >= numFonts) {
  console.error(`Index ${index} out of range (${numFonts} fonts)`);
  process.exit(1);
}

const offset = buf.readUInt32BE(12 + index * 4);
fs.writeFileSync(outPath, buf.subarray(offset));
console.log(`Extracted font ${index}/${numFonts} -> ${outPath} (${buf.length - offset} bytes)`);
