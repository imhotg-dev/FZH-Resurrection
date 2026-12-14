import { fromBlob, joinParts, splitParts, toBlob } from "../blobparts.js";
import { checkEntry, deflate, inflate, PackError, PROFILE, readEntries, sha256Hex, writeEntries } from "./pack.js";
import { signerOf, trustedComment } from "./sign.js";

// The shared shader list (docs/launcher-contract.md, "Shared shader list"). Players' launchers send
// the .key and .meta files their cache has and the lists do not; each file is kept by its bytes with
// the accounts that sent the same bytes. A file is published once PUBLISH_MIN accounts sent
// identical bytes, a pipeline once its key and every meta it names are published. One list per
// game and cache format, rebuilt and signed when what is published changes.

export const PUBLISH_MIN = 2;
export const MAX_ENTRY = 64 * 1024;
export const MAX_UPLOAD_BODY = 1 << 20;
export const MAX_UPLOAD_UNPACKED = 4 << 20;
export const MAX_UPLOAD_ENTRIES = 1000;
// Files one account may have sent per game and format, and files kept per game and format.
export const ACCOUNT_QUOTA = 10000;
export const MAX_STORED = 100000;
// The emulator imports at most 32,768 files, and the launcher adds the list it ships.
export const MAX_LIST_FILES = 24000;

const SCHEMA = [
    `CREATE TABLE IF NOT EXISTS shader_entry(
        game     TEXT    NOT NULL,
        format   TEXT    NOT NULL,
        name     TEXT    NOT NULL,
        sha      TEXT    NOT NULL,
        refs     TEXT    NOT NULL,
        data     BLOB    NOT NULL,
        added_at INTEGER NOT NULL,
        PRIMARY KEY(game, format, name, sha))`,
    `CREATE TABLE IF NOT EXISTS shader_vote(
        game    TEXT    NOT NULL,
        format  TEXT    NOT NULL,
        name    TEXT    NOT NULL,
        sha     TEXT    NOT NULL,
        account INTEGER NOT NULL,
        at      INTEGER NOT NULL,
        PRIMARY KEY(game, format, name, sha, account))`,
    "CREATE INDEX IF NOT EXISTS shader_vote_account ON shader_vote(account, game, format)",
    `CREATE TABLE IF NOT EXISTS shader_ban(
        account   INTEGER NOT NULL PRIMARY KEY,
        online_id TEXT    NOT NULL,
        at        INTEGER NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS shader_blocked(
        game   TEXT NOT NULL,
        format TEXT NOT NULL,
        name   TEXT NOT NULL,
        sha    TEXT NOT NULL,
        PRIMARY KEY(game, format, name, sha))`,
    `CREATE TABLE IF NOT EXISTS shader_list(
        game      TEXT    NOT NULL,
        format    TEXT    NOT NULL,
        revision  INTEGER NOT NULL,
        id        TEXT    NOT NULL,
        sha256    TEXT    NOT NULL,
        size      INTEGER NOT NULL,
        pipelines INTEGER NOT NULL,
        files     INTEGER NOT NULL,
        content   TEXT    NOT NULL,
        key_id    TEXT    NOT NULL,
        signature TEXT    NOT NULL,
        built_at  INTEGER NOT NULL,
        PRIMARY KEY(game, format))`,
    `CREATE TABLE IF NOT EXISTS shader_list_part(
        game   TEXT    NOT NULL,
        format TEXT    NOT NULL,
        part   INTEGER NOT NULL,
        data   BLOB    NOT NULL,
        PRIMARY KEY(game, format, part))`,
];

const now = () => Math.floor(Date.now() / 1000);

export class ShaderStore {
    constructor(storage, secret) {
        this.storage = storage;
        this.sql = storage.sql;
        this.secret = secret;
        this.signer = undefined;
        this.queue = Promise.resolve();
        for (const s of SCHEMA) this.sql.exec(s);
    }

    // The signer of the configured key, or null: without one nothing is collected or published.
    async key() {
        if (this.signer === undefined) this.signer = await signerOf(this.secret);
        return this.signer;
    }

    setSecret(secret) {
        this.secret = secret;
        this.signer = undefined;
    }

    banned(account) {
        return this.sql.exec("SELECT 1 FROM shader_ban WHERE account=?", account).toArray().length > 0;
    }

    // Checks a sent list and records the account's votes. Returns { added, duplicates, refused,
    // reasons } or throws a PackError for a list that is not acceptable at all.
    async submit(account, game, format, body) {
        const entries = readEntries(await inflate(body, MAX_UPLOAD_UNPACKED));
        const [profile, ...files] = entries;
        if (profile.data.length !== 0) throw new PackError(`${PROFILE} is not empty`);
        if (files.length === 0) throw new PackError("the list is empty");
        if (files.length > MAX_UPLOAD_ENTRIES) throw new PackError(`more than ${MAX_UPLOAD_ENTRIES} files`);
        const checked = [];
        for (const { name, data } of files) {
            checked.push({ name, data, ...checkEntry(name, data, format, MAX_ENTRY), sha: await sha256Hex(data) });
        }
        const g = game;
        const f = format.text;
        const voted = (name, sha) => this.sql.exec("SELECT 1 FROM shader_vote WHERE game=? AND format=? AND name=? AND sha=? AND account=?", g, f, name, sha, account).toArray().length > 0;
        const fresh = checked.filter((e) => !voted(e.name, e.sha));
        const mine = this.sql.exec("SELECT COUNT(*) AS n FROM shader_vote WHERE account=? AND game=? AND format=?", account, g, f).one().n;
        if (mine + fresh.length > ACCOUNT_QUOTA) throw new QuotaError("this account has sent as many shader files as it may");
        const stored = this.sql.exec("SELECT COUNT(*) AS n FROM shader_entry WHERE game=? AND format=?", g, f).one().n;
        if (stored + fresh.length > MAX_STORED) throw new QuotaError("the server keeps no more shader files");

        const metas = new Set(checked.filter((e) => e.kind === "meta").map((e) => e.name));
        const sentBefore = (name) => this.sql.exec("SELECT 1 FROM shader_vote WHERE game=? AND format=? AND name=? AND account=? LIMIT 1", g, f, name, account).toArray().length > 0;
        const result = { added: 0, duplicates: checked.length - fresh.length, refused: 0, reasons: [] };
        const refuse = (why) => {
            result.refused += 1;
            if (result.reasons.length < 5) result.reasons.push(why);
        };
        const at = now();
        this.storage.transactionSync(() => {
            for (const e of fresh) {
                if (this.sql.exec("SELECT 1 FROM shader_blocked WHERE game=? AND format=? AND name=? AND sha=?", g, f, e.name, e.sha).toArray().length) {
                    refuse(`${e.name} was removed from the list`);
                    continue;
                }
                if (e.kind === "key") {
                    const missing = e.refs.find((m) => !metas.has(m) && !sentBefore(m));
                    if (missing) {
                        refuse(`${e.name} needs ${missing}`);
                        continue;
                    }
                }
                this.sql.exec(
                    "INSERT OR IGNORE INTO shader_entry(game, format, name, sha, refs, data, added_at) VALUES(?, ?, ?, ?, ?, ?, ?)",
                    g, f, e.name, e.sha, e.kind === "key" ? e.refs.join(",") : "", toBlob(e.data), at,
                );
                this.sql.exec("INSERT OR IGNORE INTO shader_vote(game, format, name, sha, account, at) VALUES(?, ?, ?, ?, ?, ?)", g, f, e.name, e.sha, account, at);
                result.added += 1;
            }
        });
        if (result.added > 0) await this.publish(g, f);
        return result;
    }

    // The entries to publish: for each name the bytes most accounts agree on (at least
    // PUBLISH_MIN), then the pipelines whose key and metas are all among them.
    published(game, format) {
        const rows = this.sql
            .exec(
                `SELECT v.name, v.sha, COUNT(*) AS votes, MIN(v.at) AS first FROM shader_vote v
                 WHERE v.game=? AND v.format=? AND NOT EXISTS (SELECT 1 FROM shader_blocked b WHERE b.game=v.game AND b.format=v.format AND b.name=v.name AND b.sha=v.sha)
                 GROUP BY v.name, v.sha HAVING votes >= ?`,
                game, format, PUBLISH_MIN,
            )
            .toArray();
        const best = new Map();
        for (const r of rows) {
            const b = best.get(r.name);
            if (!b || r.votes > b.votes || (r.votes === b.votes && (r.first < b.first || (r.first === b.first && r.sha < b.sha)))) best.set(r.name, r);
        }
        const chosen = [];
        const metas = new Set();
        const keys = [...best.values()].filter((r) => r.name.endsWith(".key")).sort((a, b) => (a.name < b.name ? -1 : 1));
        for (const k of keys) {
            const refs = this.sql.exec("SELECT refs FROM shader_entry WHERE game=? AND format=? AND name=? AND sha=?", game, format, k.name, k.sha).one().refs.split(",");
            if (!refs.every((m) => best.has(m))) continue;
            if (chosen.length + 1 + refs.filter((m) => !metas.has(m)).length > MAX_LIST_FILES) break;
            chosen.push(k);
            for (const m of refs) {
                if (!metas.has(m)) {
                    metas.add(m);
                    chosen.push(best.get(m));
                }
            }
        }
        return { entries: chosen.map((r) => ({ name: r.name, sha: r.sha })), pipelines: chosen.length - metas.size };
    }

    list(game, format) {
        return this.sql.exec("SELECT * FROM shader_list WHERE game=? AND format=?", game, format).toArray()[0] ?? null;
    }

    listBytes(game, format) {
        return joinParts(this.sql.exec("SELECT data FROM shader_list_part WHERE game=? AND format=? ORDER BY part", game, format).toArray());
    }

    // Rebuilds the list of a game and format when what is published changed; one at a time.
    publish(game, format) {
        const run = this.queue.then(() => this.rebuild(game, format));
        this.queue = run.catch(() => {});
        return run;
    }

    async rebuild(game, format) {
        const signer = await this.key();
        if (!signer) return null;
        const { entries, pipelines } = this.published(game, format);
        const content = await sha256Hex(new TextEncoder().encode(entries.map((e) => `${e.name}:${e.sha}`).join("\n")));
        const current = this.list(game, format);
        if (current ? current.content === content && current.key_id === signer.keyId : pipelines === 0) return current;
        const files = entries.map((e) => ({
            name: e.name,
            data: fromBlob(this.sql.exec("SELECT data FROM shader_entry WHERE game=? AND format=? AND name=? AND sha=?", game, format, e.name, e.sha).one().data),
        }));
        const bytes = await deflate(writeEntries(files));
        const sha256 = await sha256Hex(bytes);
        const id = sha256.slice(0, 16);
        const revision = current && current.content === content ? current.revision : Math.max((current?.revision ?? 0) + 1, now());
        const signature = await signer.signature(bytes, trustedComment({ game, format, revision, id, pipelines }));
        const row = { game, format, revision, id, sha256, size: bytes.length, pipelines, files: files.length, content, key_id: signer.keyId, signature, built_at: now() };
        this.storage.transactionSync(() => {
            this.sql.exec("DELETE FROM shader_list_part WHERE game=? AND format=?", game, format);
            splitParts(bytes).forEach((part, i) => this.sql.exec("INSERT INTO shader_list_part(game, format, part, data) VALUES(?, ?, ?, ?)", game, format, i, toBlob(part)));
            this.sql.exec(
                `INSERT OR REPLACE INTO shader_list(game, format, revision, id, sha256, size, pipelines, files, content, key_id, signature, built_at)
                 VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
                ...Object.values(row),
            );
        });
        return row;
    }

    lists() {
        return this.sql.exec("SELECT DISTINCT game, format FROM shader_entry UNION SELECT game, format FROM shader_list").toArray();
    }

    async publishAll() {
        for (const { game, format } of this.lists()) await this.publish(game, format);
    }

    stats() {
        return {
            bannedAccounts: this.sql.exec("SELECT COUNT(*) AS n FROM shader_ban").one().n,
            lists: this.lists().map(({ game, format }) => {
                const list = this.list(game, format);
                const { entries, pipelines } = this.published(game, format);
                const count = (q) => this.sql.exec(q, game, format).one().n;
                const stored = count("SELECT COUNT(*) AS n FROM shader_entry WHERE game=? AND format=?");
                return {
                    game,
                    format,
                    entries: stored,
                    published: entries.length,
                    pending: stored - entries.length,
                    pipelines,
                    contributors: count("SELECT COUNT(DISTINCT account) AS n FROM shader_vote WHERE game=? AND format=?"),
                    revision: list?.revision ?? null,
                    id: list?.id ?? null,
                };
            }),
        };
    }

    // Removes every stored variant of a file and keeps them out from now on. The number removed.
    async remove(game, format, name) {
        let removed = 0;
        this.storage.transactionSync(() => {
            const shas = this.sql.exec("SELECT sha FROM shader_entry WHERE game=? AND format=? AND name=?", game, format, name).toArray();
            for (const { sha } of shas) this.sql.exec("INSERT OR IGNORE INTO shader_blocked(game, format, name, sha) VALUES(?, ?, ?, ?)", game, format, name, sha);
            this.sql.exec("DELETE FROM shader_vote WHERE game=? AND format=? AND name=?", game, format, name);
            this.sql.exec("DELETE FROM shader_entry WHERE game=? AND format=? AND name=?", game, format, name);
            removed = shas.length;
        });
        if (removed) await this.publish(game, format);
        return removed;
    }

    // Drops what an account sent and refuses what it sends from now on. The votes dropped.
    async ban(account, onlineId) {
        let dropped = 0;
        this.storage.transactionSync(() => {
            dropped = this.sql.exec("SELECT COUNT(*) AS n FROM shader_vote WHERE account=?", account).one().n;
            this.sql.exec("DELETE FROM shader_vote WHERE account=?", account);
            this.sql.exec(
                `DELETE FROM shader_entry WHERE NOT EXISTS (SELECT 1 FROM shader_vote v WHERE v.game=shader_entry.game AND v.format=shader_entry.format AND v.name=shader_entry.name AND v.sha=shader_entry.sha)`,
            );
            this.sql.exec("INSERT OR REPLACE INTO shader_ban(account, online_id, at) VALUES(?, ?, ?)", account, onlineId, now());
        });
        await this.publishAll();
        return dropped;
    }

    unban(account) {
        return this.sql.exec("DELETE FROM shader_ban WHERE account=?", account).rowsWritten > 0;
    }
}

export class QuotaError extends Error {}
