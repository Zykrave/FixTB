import fs from "node:fs";
import path from "node:path";
import { Resvg } from "@resvg/resvg-js";

function buildIco(pngBuffers, sizes) {
  const count = pngBuffers.length;
  const headerSize = 6;
  const entrySize = 16;
  let offset = headerSize + entrySize * count;

  const header = Buffer.alloc(headerSize);
  header.writeUInt16LE(0, 0); // reserved
  header.writeUInt16LE(1, 2); // type = ICO
  header.writeUInt16LE(count, 4);

  const entries = [];
  for (let i = 0; i < count; i++) {
    const size = sizes[i];
    const buf = pngBuffers[i];
    const entry = Buffer.alloc(entrySize);
    entry.writeUInt8(size >= 256 ? 0 : size, 0); // width
    entry.writeUInt8(size >= 256 ? 0 : size, 1); // height
    entry.writeUInt8(0, 2); // color palette
    entry.writeUInt8(0, 3); // reserved
    entry.writeUInt16LE(1, 4); // planes
    entry.writeUInt16LE(32, 6); // bpp
    entry.writeUInt32LE(buf.length, 8); // size
    entry.writeUInt32LE(offset, 12); // offset
    entries.push(entry);
    offset += buf.length;
  }

  return Buffer.concat([header, ...entries, ...pngBuffers]);
}

function svgToIco(svgPath, icoPath, sizes) {
  const svg = fs.readFileSync(svgPath, "utf8");
  const pngBuffers = sizes.map((size) => {
    const resvg = new Resvg(svg, {
      fitTo: { mode: "width", value: size },
      background: "rgba(0,0,0,0)",
    });
    return Buffer.from(resvg.render().asPng());
  });
  const ico = buildIco(pngBuffers, sizes);
  fs.mkdirSync(path.dirname(icoPath), { recursive: true });
  fs.writeFileSync(icoPath, ico);
  console.log(`Generated ${icoPath} (${ico.length} bytes)`);
}

const outDir = process.argv[2] || "build/icons";
svgToIco("Icon/fixtb_color.svg", path.join(outDir, "fixtb_app.ico"), [16, 24, 32, 48, 64, 256]);
svgToIco("Icon/fixtb_small.svg", path.join(outDir, "fixtb_tray.ico"), [16, 24, 32, 48]);
