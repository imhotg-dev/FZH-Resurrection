// The shader list container (tools/shader-pack.py): one zlib stream holding b"FZHSP1\n", then per
// file a u16 LE name length (1..64), the name, a u32 LE size and the data, then a u16 LE 0.
// profile.bin comes first. A code-free list holds .key and .meta files and an empty profile.bin.

export const MAGIC = new TextEncoder().encode("FZHSP1\n");
export const PROFILE = "profile.bin";
const NAME = /^[0-9A-Za-z_]+\.(key|meta|spv|bin)$/;
const MAX_NAME = 64;
const encoder = new TextEncoder();
const decoder = new TextDecoder();

export class PackError extends Error {}

export function concat(chunks) {
    const out = new Uint8Array(chunks.reduce((n, c) => n + c.length, 0));
    let offset = 0;
    for (const c of chunks) {
        out.set(c, offset);
        offset += c.length;
    }
    return out;
}

// The zlib stream inflated, refused past `max` bytes or with anything after its end.
export async function inflate(bytes, max) {
    const reader = new Blob([bytes]).stream().pipeThrough(new DecompressionStream("deflate")).getReader();
    const chunks = [];
    let size = 0;
    try {
        for (;;) {
            const { done, value } = await reader.read();
            if (done) break;
            size += value.length;
            if (size > max) throw new PackError(`more than ${max} bytes unpacked`);
            chunks.push(value);
        }
    } catch (e) {
        await reader.cancel().catch(() => {});
        throw e instanceof PackError ? e : new PackError("bad zlib data");
    }
    return concat(chunks);
}

export async function deflate(bytes) {
    const stream = new Blob([bytes]).stream().pipeThrough(new CompressionStream("deflate"));
    return new Uint8Array(await new Response(stream).arrayBuffer());
}

// [{ name, data }] of an unpacked list, checked as shader-pack.py unpack checks it.
export function readEntries(plain) {
    const view = new DataView(plain.buffer, plain.byteOffset, plain.byteLength);
    if (plain.length < MAGIC.length || !MAGIC.every((b, i) => plain[i] === b)) throw new PackError("not a shader list");
    let at = MAGIC.length;
    const need = (n) => {
        if (at + n > plain.length) throw new PackError("the list ends too early");
    };
    const entries = [];
    const seen = new Set();
    for (;;) {
        need(2);
        const length = view.getUint16(at, true);
        at += 2;
        if (length === 0) break;
        if (length > MAX_NAME) throw new PackError(`a name of ${length} bytes`);
        need(length);
        const name = decoder.decode(plain.subarray(at, at + length));
        at += length;
        if (!NAME.test(name) || encoder.encode(name).length !== length) throw new PackError(`bad name ${JSON.stringify(name)}`);
        if (entries.length === 0 && name !== PROFILE) throw new PackError(`${PROFILE} is not first`);
        if (seen.has(name.toLowerCase())) throw new PackError(`${name} twice`);
        seen.add(name.toLowerCase());
        need(4);
        const size = view.getUint32(at, true);
        at += 4;
        need(size);
        entries.push({ name, data: plain.subarray(at, at + size) });
        at += size;
    }
    if (entries.length === 0) throw new PackError(`${PROFILE} is missing`);
    if (at !== plain.length) throw new PackError("data after the end marker");
    return entries;
}

// The plain bytes of a list: profile.bin (empty) first, then `entries` sorted by name.
export function writeEntries(entries) {
    const sorted = [...entries].sort((a, b) => (a.name < b.name ? -1 : a.name > b.name ? 1 : 0));
    const chunks = [MAGIC];
    for (const { name, data } of [{ name: PROFILE, data: new Uint8Array(0) }, ...sorted]) {
        const raw = encoder.encode(name);
        const head = new Uint8Array(2 + raw.length + 4);
        const view = new DataView(head.buffer);
        view.setUint16(0, raw.length, true);
        head.set(raw, 2);
        view.setUint32(2 + raw.length, data.length, true);
        chunks.push(head, data);
    }
    chunks.push(new Uint8Array(2));
    return concat(chunks);
}

// What a format "<binary>.<meta>.<key>" (as the emulator logs "Shader cache format 7.7.4") says
// the headers of its files hold; null for anything else.
export function parseFormat(text) {
    const m = /^(\d{1,4})\.(\d{1,4})\.(\d{1,4})$/.exec(text);
    return m ? { binary: Number(m[1]), meta: Number(m[2]), key: Number(m[3]), text } : null;
}

const META = /^0x([0-9a-f]{16})\.meta$/;
const KEY = /^(g|c)_0x([0-9a-f]{16})\.key$/;
// GraphicsPipelineKey starts with one u64 per logical stage (Shader::LogicalStage, 6), each the
// permutation hash of the stage's meta or 0.
const STAGES = 6;
const KEY_HEADER = 8;

const hex64 = (view, at) => view.getBigUint64(at, true).toString(16).padStart(16, "0");
export const metaName = (hash) => `0x${hash}.meta`;

// A .key or .meta as far as it can be checked without the emulator: its name, its versions, and
// for a key the metas it names. Returns { kind: "meta" } or { kind: "key", refs }, or throws.
export function checkEntry(name, data, format, maxSize) {
    if (data.length > maxSize) throw new PackError(`${name}: ${data.length} bytes`);
    const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
    const meta = META.exec(name);
    if (meta) {
        if (data.length < 16) throw new PackError(`${name} is too short`);
        if (view.getUint32(0, true) !== format.meta || view.getUint32(4, true) !== format.binary) {
            throw new PackError(`${name} is of another cache format`);
        }
        if (hex64(view, 8) !== meta[1]) throw new PackError(`${name} names another shader`);
        return { kind: "meta" };
    }
    const key = KEY.exec(name);
    if (!key) throw new PackError(`${name} is neither a pipeline key nor a shader meta`);
    if (data.length < KEY_HEADER || view.getUint32(0, true) !== format.key) throw new PackError(`${name} is of another cache format`);
    const compute = view.getUint32(4, true);
    if (compute !== (key[1] === "c" ? 1 : 0)) throw new PackError(`${name} is of another kind of pipeline`);
    if (compute) {
        if (data.length !== KEY_HEADER + 8 || hex64(view, KEY_HEADER) !== key[2]) throw new PackError(`${name} is not a compute pipeline's key`);
        return { kind: "key", refs: [metaName(key[2])] };
    }
    if (data.length < KEY_HEADER + STAGES * 8) throw new PackError(`${name} is too short`);
    const refs = [];
    for (let i = 0; i < STAGES; i++) {
        const hash = hex64(view, KEY_HEADER + i * 8);
        if (hash !== "0000000000000000") refs.push(metaName(hash));
    }
    if (refs.length === 0) throw new PackError(`${name} names no shader`);
    return { kind: "key", refs };
}

export async function sha256Hex(bytes) {
    const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", bytes));
    return Array.from(digest, (b) => b.toString(16).padStart(2, "0")).join("");
}
