import fs from "node:fs";
import path from "node:path";
import { Resvg } from "@resvg/resvg-js";

function renderSvg(svg, outPath, widthPx) {
  const resvg = new Resvg(svg, {
    fitTo: { mode: "width", value: widthPx },
    background: "rgba(0,0,0,0)",
  });
  const png = resvg.render().asPng();
  fs.mkdirSync(path.dirname(outPath), { recursive: true });
  fs.writeFileSync(outPath, png);
  console.log(`Generated ${outPath} (${png.length} bytes, width=${widthPx}px)`);
}

// 1. Blue ink brush stroke for active sidebar item (2x+ resolution: 480x112)
const sidebarBrushSvg = `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 56" width="240" height="56">
  <path d="M12,14 C34,9 92,10 156,11 C190,11 214,8 228,13
           C234,15 232,18 225,21 C234,24 236,30 227,34
           C222,36 228,41 219,44 C190,48 134,47 72,46
           C36,45 18,47 10,42 C4,38 8,32 5,27
           C3,21 6,16 12,14 Z"
        fill="#7B91FF" opacity="0.28"/>
  <path d="M16,17 C54,13 128,13 216,15 C224,18 223,28 214,35
           C178,42 108,43 22,41 C12,38 11,26 16,17 Z"
        fill="#7B91FF" opacity="0.22"/>
  <path d="M222,19 L235,18 C237,19 236,21 232,21 L220,22 Z
           M218,35 L231,36 C233,37 232,39 227,39 L216,38 Z"
        fill="#7B91FF" opacity="0.18"/>
</svg>`;

// 2. Blue ink underline stroke beneath page title (2x+: 560x40)
const titleBrushSvg = `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 280 20" width="280" height="20">
  <path d="M4,10 C32,7 96,6 176,7 C218,8 250,9 274,10
           C277,11 275,13 266,13 C232,12 184,13 118,14
           C64,15 24,15 6,13 C2,12 2,11 4,10 Z"
        fill="#7B91FF" opacity="0.72"/>
  <path d="M224,13 L268,14 C272,14 272,16 266,16 L220,15 Z"
        fill="#7B91FF" opacity="0.32"/>
</svg>`;

// 3. Blue ink brush fill for primary OK button (2x+: 280x104)
const okBrushSvg = `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 140 52" width="140" height="52">
  <path d="M12,10 C36,5 86,5 122,8 C131,9 135,14 132,20
           C136,26 135,34 128,40 C123,44 114,46 98,46
           C64,47 32,46 14,43 C6,41 4,34 7,28
           C4,22 6,13 12,10 Z"
        fill="#7B91FF" opacity="0.96"/>
  <path d="M8,16 L19,14 L18,18 L7,19 Z
           M124,11 L136,12 L134,15 L122,14 Z
           M122,38 L135,37 L133,41 L121,41 Z"
        fill="#7B91FF" opacity="0.55"/>
</svg>`;

// 4. Faint cream ink painting of mountains & pagoda for lower-left sidebar (2x+: 640x520)
const mountainsLeftSvg = `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 320 260" width="320" height="260">
  <!-- Far misty ridge -->
  <path d="M0,165 C28,142 54,118 82,126 C112,134 132,102 162,110
           C190,118 222,158 262,172 C286,180 306,196 320,210 L320,260 L0,260 Z"
        fill="#F2EBDD" opacity="0.06"/>
  <!-- Mid mountain slope -->
  <path d="M0,192 C36,162 72,144 108,168 C142,190 176,178 214,204
           C246,226 280,236 320,242 L320,260 L0,260 Z"
        fill="#F2EBDD" opacity="0.09"/>
  <!-- Pine tree silhouette left -->
  <g fill="#F2EBDD" opacity="0.13">
    <rect x="44" y="138" width="5" height="66" rx="2"/>
    <path d="M46,96 C32,116 20,126 10,134 C28,132 42,126 46,120
             C52,128 66,134 82,136 C70,124 58,112 46,96 Z"/>
    <path d="M46,118 C28,136 16,148 6,156 C26,152 40,146 46,140
             C54,148 70,152 86,154 C72,142 60,130 46,118 Z"/>
    <path d="M46,140 C32,158 20,168 12,176 C28,172 40,168 46,162
             C54,168 68,172 80,174 C68,162 58,152 46,140 Z"/>
  </g>
  <!-- Pagoda silhouette -->
  <g fill="#F2EBDD" opacity="0.14">
    <!-- Base -->
    <rect x="134" y="210" width="44" height="24" rx="1"/>
    <!-- Lower roof -->
    <path d="M118,212 C136,208 176,208 194,212 C184,202 174,196 166,192 L146,192 C138,196 128,202 118,212 Z"/>
    <!-- Mid tier -->
    <rect x="140" y="178" width="32" height="16" rx="1"/>
    <!-- Mid roof -->
    <path d="M126,180 C142,176 170,176 186,180 C176,170 168,164 162,160 L150,160 C144,164 136,170 126,180 Z"/>
    <!-- Top tier -->
    <rect x="146" y="148" width="20" height="13" rx="1"/>
    <!-- Top roof + spire -->
    <path d="M134,150 C146,146 166,146 178,150 C168,140 162,134 156,126 C150,134 144,140 134,150 Z"/>
    <rect x="155" y="112" width="2.5" height="16"/>
  </g>
  <!-- Foreground rock bank -->
  <path d="M0,224 C42,208 82,218 118,226 C158,234 202,226 244,240
           C276,250 300,254 320,256 L320,260 L0,260 Z"
        fill="#F2EBDD" opacity="0.11"/>
</svg>`;

// 5. Faint cream mountain silhouette for top-right content area (2x+: 680x320)
const mountainsRightSvg = `
<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 340 160" width="340" height="160">
  <path d="M40,160 C82,126 116,96 150,86 C174,78 192,44 218,32
           C236,24 252,48 272,62 C292,76 318,74 340,90 L340,160 Z"
        fill="#F2EBDD" opacity="0.065"/>
  <path d="M96,160 C138,132 174,104 212,92 C238,84 260,54 282,66
           C304,78 324,96 340,110 L340,160 Z"
        fill="#F2EBDD" opacity="0.08"/>
  <path d="M150,160 C192,138 232,120 272,114 C298,110 320,122 340,130 L340,160 Z"
        fill="#F2EBDD" opacity="0.055"/>
</svg>`;

const outDir = process.argv[2] || "build/icons";
renderSvg(sidebarBrushSvg, path.join(outDir, "art_brush_sidebar.png"), 480);
renderSvg(titleBrushSvg, path.join(outDir, "art_brush_title.png"), 560);
renderSvg(okBrushSvg, path.join(outDir, "art_brush_ok.png"), 280);
renderSvg(mountainsLeftSvg, path.join(outDir, "art_mountains_left.png"), 640);
renderSvg(mountainsRightSvg, path.join(outDir, "art_mountains_right.png"), 680);
