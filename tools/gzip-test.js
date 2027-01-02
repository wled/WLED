'use strict';

const assert = require('node:assert');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { describe, it } = require('node:test');
const zlib = require('node:zlib');

const script = path.join(__dirname, 'gzip.js');

describe('tools/gzip.js', () => {
  it('compresses a file into a valid gzip archive', () => {
    const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'wled-gzip-'));
    try {
      const input = path.join(tmpDir, 'firmware.bin');
      const output = path.join(tmpDir, 'firmware.bin.gz');
      const payload = Buffer.from('WLED firmware test payload '.repeat(100));
      fs.writeFileSync(input, payload);

      execFileSync(process.execPath, [script, '--input', input, '--output', output]);

      const compressed = fs.readFileSync(output);
      const decompressed = zlib.gunzipSync(compressed);
      assert.ok(compressed.length < payload.length);
      assert.deepStrictEqual(decompressed, payload);
    } finally {
      fs.rmSync(tmpDir, { recursive: true, force: true });
    }
  });

  it('exits non-zero when required arguments are missing', () => {
    assert.throws(() => {
      // Run gzip.js with no arguments and suppress its expected Usage error output.
      execFileSync(process.execPath, [script], { stdio: 'ignore' });
    });
  });
});
