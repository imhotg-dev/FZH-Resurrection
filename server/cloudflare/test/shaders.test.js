import { beforeAll, beforeEach, describe, expect, it } from "vitest";
import { checkEntry, deflate, inflate, parseFormat, readEntries, writeEntries } from "../src/shaders/pack.js";
import { ACCOUNT_QUOTA, MAX_ENTRY, MAX_UPLOAD_ENTRIES } from "../src/shaders/store.js";
import { newAccount, resetLimits, sql, userIdOf } from "./helpers.js";
import { http, inHub, tokenOf, uniqueIp } from "./http-helpers.js";

const FORMAT = "7.7.4";
const ADMIN_KEY = "a".repeat(40);
let gameCounter = 0;
let hashCounter = 0x1000;
const newGame = () => `TEST${String(++gameCounter).padStart(5, "0")}`;
const hash = () => (++hashCounter).toString(16).padStart(16, "0");

// A meta of the format: versions, its permutation hash, then the rest of its bytes.
function meta(h, { format = FORMAT, fill = 1, size = 64 } = {}) {
    const f = parseFormat(format);
    const data = new Uint8Array(size).fill(fill);
    const view = new DataView(data.buffer);
    view.setUint32(0, f.meta, true);
    view.setUint32(4, f.binary, true);
    view.setBigUint64(8, BigInt(`0x${h}`), true);
    return { name: `0x${h}.meta`, data };
}

function graphicsKey(h, stages, { format = FORMAT, fill = 7 } = {}) {
    const data = new Uint8Array(8 + 48 + 40).fill(fill);
    const view = new DataView(data.buffer);
    view.setUint32(0, parseFormat(format).key, true);
    view.setUint32(4, 0, true);
    for (let i = 0; i < 6; i++) view.setBigUint64(8 + i * 8, i < stages.length ? BigInt(`0x${stages[i]}`) : 0n, true);
    return { name: `g_0x${h}.key`, data };
}

function computeKey(h, { format = FORMAT } = {}) {
    const data = new Uint8Array(16);
    const view = new DataView(data.buffer);
    view.setUint32(0, parseFormat(format).key, true);
    view.setUint32(4, 1, true);
    view.setBigUint64(8, BigInt(`0x${h}`), true);
    return { name: `c_0x${h}.key`, data };
}

// A graphics pipeline with two stages: [key, vertex meta, fragment meta].
function pipeline(options = {}) {
    const [vs, fs] = [hash(), hash()];
    return [graphicsKey(hash(), [fs, "0", "0", vs].map((x) => (x === "0" ? "0".repeat(16) : x)), options), meta(vs, options), meta(fs, options)];
}

const pack = (entries) => deflate(writeEntries(entries));

// The plain bytes of `entries` in this order, without the profile.bin writeEntries puts first.
function raw(entries) {
    const encoder = new TextEncoder();
    const parts = [encoder.encode("FZHSP1\n")];
    for (const { name, data } of entries) {
        const n = encoder.encode(name);
        const head = new Uint8Array(6 + n.length);
        const view = new DataView(head.buffer);
        view.setUint16(0, n.length, true);
        head.set(n, 2);
        view.setUint32(2 + n.length, data.length, true);
        parts.push(head, data);
    }
    parts.push(new Uint8Array(2));
    return new Uint8Array(parts.flatMap((p) => [...p]));
}

async function player() {
    const account = await newAccount();
    const userId = await userIdOf(account.npid);
    return { ...account, userId, token: await tokenOf(userId), ip: uniqueIp() };
}

const send = async (who, game, entries, format = FORMAT) =>
    http("POST", `/shaders/v1/${game}/${format}/entries`, { body: await pack(entries), headers: { Authorization: `Bearer ${who.token}` }, ip: who.ip });
const manifest = (game, format = FORMAT) => http("GET", `/shaders/v1/${game}/${format}/manifest`, { ip: uniqueIp() });
const admin = (method, path) => http(method, path, { headers: { Authorization: `Bearer ${ADMIN_KEY}` } });

const b64 = (text) => Uint8Array.from(atob(text), (c) => c.charCodeAt(0));
let keys;

// A key pair made here: the secret as the Worker reads it, the public key to check with.
async function makeKeys() {
    const pair = await crypto.subtle.generateKey({ name: "Ed25519" }, true, ["sign", "verify"]);
    const pkcs8 = new Uint8Array(await crypto.subtle.exportKey("pkcs8", pair.privateKey));
    const keyId = crypto.getRandomValues(new Uint8Array(8));
    const secret = btoa(String.fromCharCode(...keyId, ...pkcs8.slice(-32)));
    return { secret, keyId, publicKey: pair.publicKey };
}

// The checks the launcher makes: the file's signature, the trusted comment's, the key id.
async function verified(signature, bytes, publicKey, keyId) {
    const lines = signature.split("\n");
    const first = b64(lines[1]);
    const comment = lines[2].slice("trusted comment: ".length);
    const sig = first.slice(10);
    const ok =
        first[0] === 0x45 &&
        first[1] === 0x64 &&
        first.slice(2, 10).every((b, i) => b === keyId[i]) &&
        (await crypto.subtle.verify({ name: "Ed25519" }, publicKey, sig, bytes)) &&
        (await crypto.subtle.verify({ name: "Ed25519" }, publicKey, b64(lines[3]), new Uint8Array([...sig, ...new TextEncoder().encode(comment)])));
    return ok ? comment : null;
}

async function published(game, format = FORMAT) {
    const m = await manifest(game, format);
    if (m.status !== 200) return { status: m.status };
    const file = await http("GET", `/shaders/v1/${game}/${format}/${m.json.id}.fzhpack`, { ip: uniqueIp() });
    const names = readEntries(await inflate(file.bytes, 64 << 20)).map((e) => e.name);
    return { status: 200, manifest: m.json, file, names, comment: await verified(m.json.signature, file.bytes, keys.publicKey, keys.keyId) };
}

beforeAll(async () => {
    keys = await makeKeys();
});

beforeEach(async () => {
    await resetLimits();
    await inHub((hub) => {
        hub.shaders.setSecret(keys.secret);
        hub.env.IMPORT_KEY = ADMIN_KEY;
    });
});

describe("shared shader list: container and entries", () => {
    it("reads back what it writes, profile.bin first and the rest sorted", async () => {
        const [k, a, b] = pipeline();
        const entries = readEntries(await inflate(await pack([b, k, a]), 1 << 20));
        expect(entries.map((e) => e.name)).toEqual(["profile.bin", a.name, b.name, k.name].sort((x, y) => (x === "profile.bin" ? -1 : y === "profile.bin" ? 1 : x < y ? -1 : 1)));
        expect(entries[0].data.length).toBe(0);
    });

    it("checks names, versions, hashes and the metas a key names", () => {
        const f = parseFormat(FORMAT);
        const [k, vs] = pipeline();
        expect(checkEntry(vs.name, vs.data, f, MAX_ENTRY)).toEqual({ kind: "meta" });
        expect(checkEntry(k.name, k.data, f, MAX_ENTRY).refs.length).toBe(2);
        const c = computeKey(hash());
        expect(checkEntry(c.name, c.data, f, MAX_ENTRY).refs).toEqual([`0x${c.name.slice(4, 20)}.meta`]);
        const bad = (name, data, why) => expect(() => checkEntry(name, data, f, MAX_ENTRY)).toThrow(why);
        bad("0x01.meta", vs.data, "neither");
        bad(meta(hash()).name, vs.data, "names another shader");
        bad(vs.name, meta(vs.name.slice(2, 18), { format: "8.6.3" }).data, "another cache format");
        bad(vs.name, vs.data.slice(0, 12), "too short");
        bad(k.name.replace("g_", "c_"), k.data, "another kind");
        bad(k.name, graphicsKey(k.name.slice(4, 20), []).data, "names no shader");
        bad(c.name, new Uint8Array([...c.data, 0]), "compute");
        bad(k.name, new Uint8Array(MAX_ENTRY + 1), "bytes");
    });

    it("refuses lists that are not acceptable at all", async () => {
        const who = await player();
        const game = newGame();
        const post = (body, headers = { Authorization: `Bearer ${who.token}` }) => http("POST", `/shaders/v1/${game}/${FORMAT}/entries`, { body, headers, ip: who.ip });
        const refused = async (entries, why) => {
            const r = await post(await deflate(entries));
            expect([r.status, r.json.error], why).toEqual([400, "invalid_list"]);
            expect(r.json.message).toContain(why);
        };
        const [k, a, b] = pipeline();
        expect((await post(await pack([k, a, b]), {})).status).toBe(401);
        expect((await post(await pack([k, a, b]), { Authorization: "Bearer nope" })).status).toBe(401);
        expect((await post(new TextEncoder().encode("not zlib"))).json.message).toContain("zlib");
        await refused(writeEntries([]), "empty");
        const plain = writeEntries([a]);
        await refused(new Uint8Array([...plain, 1]), "after the end marker");
        const profile = { name: "profile.bin", data: new Uint8Array(0) };
        await refused(raw([{ ...profile, data: new Uint8Array(1) }, a]), "not empty");
        await refused(raw([a, profile]), "is not first");
        await refused(raw([profile, a, a]), "twice");
        await refused(raw([profile, { name: "../x.key", data: a.data }]), "bad name");
        await refused(writeEntries([{ name: "0x0000000000000001_0.spv", data: new Uint8Array(4) }]), "neither");
        await refused(writeEntries([meta(hash(), { format: "7.5.3" })]), "another cache format");
        const many = Array.from({ length: MAX_UPLOAD_ENTRIES + 1 }, () => meta(hash(), { size: 16 }));
        await refused(writeEntries(many), "more than");
        const big = new Uint8Array(2 << 20);
        expect((await post(big)).status).toBe(413);
        expect((await sql("SELECT COUNT(*) AS n FROM shader_vote WHERE game=?", game))[0].n).toBe(0);
    });
});

describe("shared shader list: publication", () => {
    it("publishes nothing on the word of one account", async () => {
        const game = newGame();
        const a = await player();
        const r = await send(a, game, pipeline());
        expect(r.json).toEqual({ added: 3, duplicates: 0, refused: 0, reasons: [] });
        expect((await manifest(game)).status).toBe(404);
        const again = await send(a, game, (await sql("SELECT name, data FROM shader_entry WHERE game=?", game)).map((e) => ({ name: e.name, data: new Uint8Array(e.data) })));
        expect(again.json).toMatchObject({ added: 0, duplicates: 3 });
        expect((await manifest(game)).status).toBe(404);
    });

    it("publishes what two accounts sent byte for byte, signed", async () => {
        const game = newGame();
        const [a, b] = [await player(), await player()];
        const p = pipeline();
        const c = computeKey(hash());
        const cm = meta(c.name.slice(4, 20));
        await send(a, game, [...p, c, cm]);
        expect((await send(b, game, [...p, c, cm])).json.added).toBe(5);
        const list = await published(game);
        expect(list.status).toBe(200);
        expect(list.manifest).toMatchObject({ game, format: FORMAT, pipelines: 2, size: list.file.bytes.length });
        expect(list.names).toEqual(["profile.bin", ...[...p, c, cm].map((e) => e.name).sort()]);
        expect(list.comment).toBe(`fzh-shader-list game=${game} format=${FORMAT} revision=${list.manifest.revision} id=${list.manifest.id} pipelines=2`);
        expect(list.file.headers.get("Cache-Control")).toContain("immutable");
        expect(list.manifest.id).toBe(list.manifest.sha256.slice(0, 16));
        const tampered = list.file.bytes.slice();
        tampered[tampered.length - 5] ^= 1;
        expect(await verified(list.manifest.signature, tampered, keys.publicKey, keys.keyId)).toBeNull();
    });

    it("publishes no pipeline until its key and every meta are agreed on", async () => {
        const game = newGame();
        const [a, b, c] = [await player(), await player(), await player()];
        const [k, vs, fs] = pipeline();
        const other = { ...fs, data: fs.data.map((x, i) => (i > 16 ? 9 : x)) };
        await send(a, game, [k, vs, fs]);
        await send(b, game, [k, vs, other]);
        expect((await manifest(game)).status).toBe(404);
        await send(c, game, [k, vs, other]);
        const list = await published(game);
        expect(list.names).toEqual(["profile.bin", vs.name, fs.name, k.name].sort((x, y) => (x === "profile.bin" ? -1 : y === "profile.bin" ? 1 : x < y ? -1 : 1)));
        const stored = readEntries(await inflate(list.file.bytes, 1 << 20)).find((e) => e.name === fs.name);
        expect(Array.from(stored.data)).toEqual(Array.from(other.data));
    });

    it("takes a key only with the metas it names, from the same account", async () => {
        const game = newGame();
        const [a, b] = [await player(), await player()];
        const [k, vs, fs] = pipeline();
        await send(a, game, [vs, fs]);
        const alone = await send(b, game, [k]);
        expect(alone.json).toMatchObject({ added: 0, refused: 1 });
        expect(alone.json.reasons[0]).toContain("needs");
        expect((await send(a, game, [k])).json).toMatchObject({ added: 1, refused: 0 });
    });

    it("keeps lists of other cache formats and games apart", async () => {
        const [game, otherGame] = [newGame(), newGame()];
        const [a, b] = [await player(), await player()];
        const p = pipeline();
        const refused = await send(a, game, p, "7.7.5");
        expect([refused.status, refused.json.error]).toEqual([400, "invalid_list"]);
        const q = pipeline({ format: "8.6.3" });
        for (const who of [a, b]) {
            await send(who, game, p);
            await send(who, game, q, "8.6.3");
        }
        await send(a, otherGame, p);
        const seven = await published(game);
        const eight = await published(game, "8.6.3");
        expect(seven.names).toEqual(expect.arrayContaining(p.map((e) => e.name)));
        expect(seven.names).not.toEqual(expect.arrayContaining([q[0].name]));
        expect(eight.names).toEqual(expect.arrayContaining(q.map((e) => e.name)));
        expect(eight.comment).toContain("format=8.6.3");
        expect((await manifest(otherGame)).status).toBe(404);
    });

    it("bumps the revision when the list changes and serves only the current file", async () => {
        const game = newGame();
        const [a, b] = [await player(), await player()];
        const p = pipeline();
        await send(a, game, p);
        await send(b, game, p);
        const first = (await published(game)).manifest;
        const q = pipeline();
        await send(a, game, q);
        expect((await manifest(game)).json.revision).toBe(first.revision);
        await send(b, game, q);
        const second = (await published(game)).manifest;
        expect(second.revision).toBeGreaterThan(first.revision);
        expect(second.pipelines).toBe(2);
        expect((await http("GET", `/shaders/v1/${game}/${FORMAT}/${first.id}.fzhpack`)).status).toBe(404);
    });
});

describe("shared shader list: limits", () => {
    it("answers 404 everywhere without a signing key", async () => {
        await inHub((hub) => hub.shaders.setSecret(""));
        const game = newGame();
        const a = await player();
        expect((await send(a, game, pipeline())).status).toBe(404);
        expect((await manifest(game)).status).toBe(404);
        await inHub((hub) => hub.shaders.setSecret("not a key"));
        expect((await manifest(game)).status).toBe(404);
    });

    it("takes only the right methods and paths", async () => {
        const game = newGame();
        const r = await http("GET", `/shaders/v1/${game}/${FORMAT}/entries`);
        expect([r.status, r.headers.get("Allow")]).toEqual([405, "POST"]);
        expect((await http("POST", `/shaders/v1/${game}/${FORMAT}/manifest`)).status).toBe(405);
        expect((await http("GET", `/shaders/v1/${game}/7.7/manifest`)).status).toBe(404);
        expect((await http("GET", `/shaders/v1/../${FORMAT}/manifest`)).status).toBe(404);
    });

    it("limits the lists an account sends a day and what it may keep", async () => {
        const game = newGame();
        const a = await player();
        await inHub((hub) => {
            for (let i = 0; i < 24; i++) hub.limiter.record(`shaders|${a.userId}`);
        });
        const r = await send(a, game, pipeline());
        expect([r.status, r.json.error]).toEqual([429, "rate_limited"]);
        expect(Number(r.headers.get("Retry-After"))).toBeGreaterThan(0);
        await resetLimits();
        await inHub((hub) => {
            hub.ctx.storage.transactionSync(() => {
                for (let i = 0; i < ACCOUNT_QUOTA - 2; i++) {
                    hub.ctx.storage.sql.exec("INSERT INTO shader_vote(game, format, name, sha, account, at) VALUES(?, ?, ?, ?, ?, 0)", game, FORMAT, `0x${i.toString(16).padStart(16, "0")}.meta`, "x", a.userId);
                }
            });
        });
        const over = await send(a, game, pipeline());
        expect([over.status, over.json.error]).toEqual([403, "quota_exceeded"]);
        await sql("DELETE FROM shader_vote WHERE game=? AND sha='x'", game);
    });
});

describe("shared shader list: admin", () => {
    it("counts, removes a file and bans an account", async () => {
        const game = newGame();
        const [a, b, c] = [await player(), await player(), await player()];
        const p = pipeline();
        const q = pipeline();
        await send(a, game, [...p, ...q]);
        await send(b, game, [...p, ...q]);
        await send(c, game, q);
        expect((await http("GET", "/admin/v1/shaders")).status).toBe(401);
        const stats = (await admin("GET", "/admin/v1/shaders")).json.lists.find((l) => l.game === game);
        expect(stats).toMatchObject({ entries: 6, published: 6, pending: 0, pipelines: 2, contributors: 3 });

        const before = (await published(game)).manifest;
        expect((await admin("DELETE", `/admin/v1/shaders/${game}/${FORMAT}/${p[1].name}`)).json).toEqual({ removed: 1 });
        const after = await published(game);
        expect(after.manifest.revision).toBeGreaterThan(before.revision);
        expect(after.manifest.pipelines).toBe(1);
        expect(after.names).not.toContain(p[0].name);
        const back = await send(c, game, [p[1]]);
        expect(back.json).toMatchObject({ added: 0, refused: 1 });

        const ban = await admin("PUT", `/admin/v1/shaders/bans/${encodeURIComponent(b.npid)}`);
        expect(ban.json).toMatchObject({ onlineId: b.npid, banned: true, dropped: 5 });
        expect((await published(game)).manifest.pipelines).toBe(1);
        expect((await send(b, game, pipeline())).status).toBe(403);
        await admin("PUT", `/admin/v1/shaders/bans/${encodeURIComponent(c.npid)}`);
        const empty = await published(game);
        expect([empty.manifest.pipelines, empty.names]).toEqual([0, ["profile.bin"]]);
        expect((await admin("DELETE", `/admin/v1/shaders/bans/${encodeURIComponent(b.npid)}`)).json.lifted).toBe(true);
        expect((await send(b, game, pipeline())).status).toBe(200);
        expect((await admin("PUT", "/admin/v1/shaders/bans/nobody-here")).status).toBe(404);
    });
});
