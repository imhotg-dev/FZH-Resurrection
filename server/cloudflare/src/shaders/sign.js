// Signatures of the shared shader lists, in minisign's format (legacy "Ed": Ed25519 over the file
// itself), which the launcher checks with the public key it was built with. The secret is the
// Worker secret SHADER_LIST_KEY: base64 of the key id (8 bytes) and the Ed25519 seed (32 bytes),
// as tools/shader-list-key.mjs writes it.

// PKCS #8 of an Ed25519 private key, before its 32-byte seed (RFC 8410).
const PKCS8_PREFIX = Uint8Array.from([0x30, 0x2e, 0x02, 0x01, 0x00, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x04, 0x22, 0x04, 0x20]);
const ALGORITHM = Uint8Array.from([0x45, 0x64]);
const encoder = new TextEncoder();

const base64 = (bytes) => btoa(String.fromCharCode(...bytes));

function unbase64(text) {
    try {
        return Uint8Array.from(atob(text.trim()), (c) => c.charCodeAt(0));
    } catch {
        return null;
    }
}

const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");

// { keyId (hex), sign(bytes) } for the secret, or null when it is missing or not one.
export async function signerOf(secret) {
    const raw = typeof secret === "string" ? unbase64(secret) : null;
    if (raw === null || raw.length !== 40) return null;
    const keyId = raw.slice(0, 8);
    let key;
    try {
        key = await crypto.subtle.importKey("pkcs8", new Uint8Array([...PKCS8_PREFIX, ...raw.slice(8)]), { name: "Ed25519" }, false, ["sign"]);
    } catch {
        return null;
    }
    const sign = async (bytes) => new Uint8Array(await crypto.subtle.sign({ name: "Ed25519" }, key, bytes));
    return {
        keyId: hex(keyId),
        // The signature file of `bytes`, with `comment` as its trusted comment (one line).
        async signature(bytes, comment) {
            const signature = await sign(bytes);
            const global = await sign(new Uint8Array([...signature, ...encoder.encode(comment)]));
            return [
                "untrusted comment: FZH shared shader list",
                base64(new Uint8Array([...ALGORITHM, ...keyId, ...signature])),
                `trusted comment: ${comment}`,
                base64(global),
                "",
            ].join("\n");
        },
    };
}

// What the trusted comment binds: the list is for this game and cache format, at this revision.
export const trustedComment = ({ game, format, revision, id, pipelines }) =>
    `fzh-shader-list game=${game} format=${format} revision=${revision} id=${id} pipelines=${pipelines}`;
