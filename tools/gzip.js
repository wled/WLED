/**
 * Compresses a binary file into a .gz file using @gfx/zopfli.
 * Usage: node tools/gzip.js --input <source> --output <target>
 */

const fs = require("node:fs/promises");
const { parseArgs } = require("node:util");
const zopfli = require("@gfx/zopfli");

async function main() {
  const { values } = parseArgs({
    options: {
      input: { type: "string" },
      output: { type: "string" },
    },
  });

  if (!values.input || !values.output) {
    console.error("Usage: node tools/gzip.js --input <source> --output <target>");
    process.exit(1);
  }

  const data = await fs.readFile(values.input);
  // Match tools/cdata.js: more than 10 iterations have diminishing returns and slow down builds.
  const compressed = await zopfli.gzipAsync(data, { numiterations: 10 });
  await fs.writeFile(values.output, compressed);
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
