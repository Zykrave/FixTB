import crypto from "node:crypto";
import fs from "node:fs";
import path from "node:path";

function sha256Hex(filePath) {
  const data = fs.readFileSync(filePath);
  return crypto.createHash("sha256").update(data).digest("hex");
}

const [version, installerPath, portableExePath, outDir] = process.argv.slice(2);
if (!version || !installerPath || !portableExePath || !outDir) {
  console.error("Usage: node scripts/sign-manifest.mjs <version> <installerPath> <portableExePath> <outDir>");
  process.exit(1);
}

const keyB64 = process.env.FIXTB_UPDATE_SIGNING_KEY;
if (!keyB64) {
  console.error("ERROR: FIXTB_UPDATE_SIGNING_KEY secret is not set.");
  process.exit(1);
}

const manifest = {
  version,
  installerFile: path.basename(installerPath),
  installerSha256: sha256Hex(installerPath),
  portableExeFile: path.basename(portableExePath),
  portableExeSha256: sha256Hex(portableExePath),
};

const manifestJson = JSON.stringify(manifest, null, 2) + "\n";
const manifestBytes = Buffer.from(manifestJson, "utf8");

const privateKey = crypto.createPrivateKey({
  key: Buffer.from(keyB64.trim(), "base64"),
  format: "der",
  type: "pkcs8",
});

// Raw 64-byte IEEE P1363 (r || s) matches Windows CNG BCryptVerifySignature directly.
const signature = crypto.sign("sha256", manifestBytes, {
  key: privateKey,
  dsaEncoding: "ieee-p1363",
});

if (signature.length !== 64) {
  console.error(`ERROR: Expected 64-byte ECDSA P-256 signature, got ${signature.length}.`);
  process.exit(1);
}

fs.mkdirSync(outDir, { recursive: true });
fs.writeFileSync(path.join(outDir, "update-manifest.json"), manifestBytes);
fs.writeFileSync(path.join(outDir, "update-manifest.json.sig"), signature);
console.log(`Signed update-manifest.json for v${version} (${signature.length}-byte ECDSA P-256 signature).`);
