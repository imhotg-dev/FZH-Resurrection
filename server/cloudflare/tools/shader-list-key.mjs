// Makes the key pair of the shared shader lists (docs/releasing.md, "Shared shader list key").
//
//   node tools/shader-list-key.mjs
//
// Prints the Worker secret (SHADER_LIST_KEY: base64 of a random key id and the Ed25519 seed) and
// the public key in minisign's form, which the launcher is built with. Nothing is written to disk.
import { generateKeyPairSync, randomBytes } from "node:crypto";

const { publicKey, privateKey } = generateKeyPairSync("ed25519");
const seed = privateKey.export({ format: "der", type: "pkcs8" }).subarray(-32);
const raw = publicKey.export({ format: "der", type: "spki" }).subarray(-32);
const keyId = randomBytes(8);

console.log(`SHADER_LIST_KEY=${Buffer.concat([keyId, seed]).toString("base64")}`);
console.log(`public key: ${Buffer.concat([Buffer.from("Ed"), keyId, raw]).toString("base64")}`);
