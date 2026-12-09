// Renders one appstore banner per platform. The store shows each watch the banner of its own
// platform, so each banner frames that platform's cooking step screenshot.
//
// Run from the project root after updating appstore/screenshots:
//   node appstore/banners.cjs [platform ...]
// It writes appstore/banners/<platform>.png (720×320) with rsvg-convert.
const { spawnSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

const OUT = path.join(__dirname, 'banners');
const SHOTS = path.join(__dirname, 'screenshots');
const PLATFORMS = ['emery', 'gabbro'];
// Centre of the watch screen; screen sizes on the banner keep emery's 200×228 at its real size.
const CX = 568;
const CY = 160;
const RECT_HEIGHT = 228;
const ROUND_DIAMETER = 236;

const LOGO_AND_TEXT = `
  <rect width="720" height="320" fill="#d9480f"/>
  <g transform="translate(48 40) scale(0.6)">
    <rect width="144" height="144" rx="32" fill="#161616"/>
    <path d="M74 12C80 38 116 54 116 92C116 118 97 134 72 134C47 134 28 118 28 92C28 72 40 58 50 48C50 62 56 70 63 72C58 46 62 28 74 12Z" fill="#ff6f00"/>
    <path d="M72 70C76 84 94 92 94 108C94 120 84 128 72 128C60 128 50 120 50 108C50 98 58 92 64 86C66 92 69 95 72 95C70 88 69 78 72 70Z" fill="#ffd100"/>
  </g>
  <g fill="#fff" font-family="Noto Sans, DejaVu Sans, sans-serif">
    <text x="48" y="208" font-size="44" font-weight="700">Tandoor</text>
    <text x="48" y="246" font-size="21">Cook your Tandoor recipes</text>
    <text x="48" y="274" font-size="21">step by step, with timers</text>
  </g>`;

function watch(png) {
  const width = png.readUInt32BE(16);
  const height = png.readUInt32BE(20);
  const href = `data:image/png;base64,${png.toString('base64')}`;
  if (width === height) {
    const r = ROUND_DIAMETER / 2;
    return `
  <circle cx="${CX}" cy="${CY}" r="${r + 14}" fill="#1d1d1f"/>
  <clipPath id="screen"><circle cx="${CX}" cy="${CY}" r="${r}"/></clipPath>
  <image x="${CX - r}" y="${CY - r}" width="${ROUND_DIAMETER}" height="${ROUND_DIAMETER}" clip-path="url(#screen)" xlink:href="${href}"/>`;
  }
  const w = (width * RECT_HEIGHT) / height;
  const h = RECT_HEIGHT;
  return `
  <rect x="${CX - w / 2 - 12}" y="${CY - h / 2 - 14}" width="${w + 24}" height="${h + 28}" rx="18" fill="#1d1d1f"/>
  <image x="${CX - w / 2}" y="${CY - h / 2}" width="${w}" height="${h}" xlink:href="${href}"/>`;
}

fs.mkdirSync(OUT, { recursive: true });
for (const platform of process.argv.length > 2 ? process.argv.slice(2) : PLATFORMS) {
  const png = fs.readFileSync(path.join(SHOTS, `${platform}_3-step.png`));
  const svg = `<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 720 320" width="720" height="320">${LOGO_AND_TEXT}${watch(png)}
</svg>
`;
  const out = path.join(OUT, `${platform}.png`);
  const run = spawnSync('rsvg-convert', ['-o', out], { input: svg, stdio: ['pipe', 'inherit', 'inherit'] });
  if (run.status !== 0) throw new Error(`rsvg-convert failed for ${platform}`);
  console.log(out);
}
