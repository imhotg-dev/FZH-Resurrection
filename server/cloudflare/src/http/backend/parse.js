import { pyDumps, pyLen, pySlice } from "../pyjson.js";
import { catalogueReply, freeReceipts, missions, products } from "./catalogue.js";
import { nowIso } from "./store.js";

// backend.py's Parse server: login, player stats, preferences, the catalogue and purchases,
// missions and match results.

export const GAME_LOGIN_LIMIT = [20, 600];
// FWXP01 is where the game would keep when a double-XP entitlement was first used (minutes) and
// ends the bonus 24 hours later; never stored, every session of a doubleXp event starts afresh.
export const PROTECTED_FIELDS = new Set(["objectId", "uniqueNetId", "nickname", "createdAt", "updatedAt", "userPrefs", "FWXP01"]);
const MAX_FIELDS = 256;
const MAX_FIELD_NAME = 64;
const MAX_VALUE = 4096;
const MAX_PREFS = 256 * 1024;
const MAX_INCREMENT = 100000;
const MAX_SESSION_ID = 256;
const SQUAD_SESSION_SECONDS = 4 * 3600;
const INVALID_SESSION = { status: 403, payload: { code: 209, error: "invalid session" } };
const OBJECT_ID_ALPHABET = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

const isNumber = (v) => typeof v === "number";
const isDict = (v) => v !== null && typeof v === "object" && !Array.isArray(v);
const rankOf = (p) => (isNumber(p.Rank) ? p.Rank : 1);
const coinsOf = (p) => (isNumber(p.Coins) ? Math.trunc(p.Coins) : 0);
const has = (o, k) => Object.prototype.hasOwnProperty.call(o, k);

// Python's truth value of a JSON value.
const truthy = (v) =>
    !(v === null || v === undefined || v === false || v === 0 || v === "" || (Array.isArray(v) && v.length === 0) || (isDict(v) && Object.keys(v).length === 0));

// str() of a JSON value, as far as Python and JSON agree.
const pyStr = (v) => (typeof v === "string" ? v : typeof v === "boolean" ? (v ? "True" : "False") : pyDumps(v));

function randomString(alphabet, length) {
    const bytes = crypto.getRandomValues(new Uint8Array(length * 2));
    let out = "";
    for (const b of bytes) {
        if (b >= 248) continue;
        out += alphabet[b % alphabet.length];
        if (out.length === length) return out;
    }
    return out + randomString(alphabet, length - out.length);
}

export const newObjectId = () => randomString(OBJECT_ID_ALPHABET, 10);
const tokenHex = (n) => Array.from(crypto.getRandomValues(new Uint8Array(n)), (b) => b.toString(16).padStart(2, "0")).join("");

// apply_ops. A match host also reports other players' results, so those (incrementsOnly) may
// only add bounded amounts. `boosts` multiplies what a stat gains (doubleCoins, privateRewards),
// rounded down: never a loss, and never a value that is set.
export function applyOps(player, changes, incrementsOnly = false, boosts = {}) {
    for (const [k, v] of Object.entries(changes)) {
        if (PROTECTED_FIELDS.has(k) || pyLen(k) > MAX_FIELD_NAME || (!has(player, k) && Object.keys(player).length >= MAX_FIELDS)) continue;
        if (isDict(v) && v.__op === "Increment") {
            const amount = has(v, "amount") ? v.amount : 0;
            if (!isNumber(amount) || (incrementsOnly && !(amount >= 0 && amount <= MAX_INCREMENT))) continue;
            const current = has(player, k) ? player[k] : 0;
            player[k] = (isNumber(current) ? current : 0) + (amount > 0 && has(boosts, k) ? Math.floor(amount * boosts[k]) : amount);
            continue;
        }
        if (incrementsOnly) continue;
        const value = isDict(v) && v.__op === "Set" ? (has(v, "amount") ? v.amount : null) : v;
        if (pyLen(pyDumps(value)) <= MAX_VALUE) player[k] = value;
    }
}

// The player whose session this address holds, or null.
function ownPlayer(hub, ctx, pid) {
    if (typeof pid !== "string" || !hub.backend.session(pid, ctx.ip)) return null;
    return hub.backend.playerByObjectId(pid);
}

function touch(hub, p) {
    p.updatedAt = nowIso();
    hub.backend.savePlayer(p);
}

function gameLogin(hub, ctx, body) {
    const wait = hub.limiter.take(`login|${ctx.ip}`, ...GAME_LOGIN_LIMIT);
    if (wait) {
        ctx.headers.push(["Retry-After", String(wait)]);
        return { status: 429, payload: { code: 155, error: "too many logins from this address" } };
    }
    const uid = body.uniqueNetId;
    if (typeof uid !== "string" || !(pyLen(uid) > 0 && pyLen(uid) <= 64)) {
        return { status: 400, payload: { code: 142, error: "uniqueNetId missing" } };
    }
    let nickname = typeof body.nickname === "string" ? body.nickname : uid;
    const grantMode = hub.backendConfig.gameLogin === "grant";
    if (grantMode) {
        nickname = hub.backend.granted(uid, ctx.ip);
        if (nickname === null) {
            return { status: 403, payload: { code: 209, error: "no play grant for this account from this address" } };
        }
    }
    let p = hub.backend.player(uid);
    if (p === null) {
        let objectId;
        do objectId = newObjectId();
        while (hub.backend.objectIdTaken(objectId));
        p = { objectId, uniqueNetId: uid, nickname: pySlice(nickname, 64), createdAt: nowIso() };
    }
    if (grantMode) p.nickname = nickname;
    touch(hub, p);
    hub.backend.openSession(p.objectId, uid, ctx.ip, hub.backendConfig.sessionSeconds);
    return {
        status: 200,
        payload: { result: { playerStatsId: p.objectId, objectId: p.objectId, sessionToken: `r:${tokenHex(16)}`, properties: {} } },
    };
}

// Buys a product with the player's coins. The game checks only the rank before asking and takes
// "coins" as the new balance.
function purchase(hub, ctx, fields) {
    const p = ownPlayer(hub, ctx, fields.playerStatsId);
    if (p === null) return INVALID_SESSION;
    const product = fields.productId;
    const entry = typeof product === "string" ? products.get(product.toLowerCase()) : undefined;
    if (!entry) return { status: 400, payload: { code: 141, error: "unknown product" } };
    const owned = hub.backend.purchases(p.objectId);
    let coins = coinsOf(p);
    if (!entry.free && !owned.includes(entry.productId)) {
        if (entry.unlockLevel > rankOf(p)) return { status: 400, payload: { code: 141, error: "rank too low for this product" } };
        if (entry.cost > coins) return { status: 400, payload: { code: 141, error: "not enough coins" } };
        coins -= entry.cost;
        p.Coins = coins;
        hub.backend.transaction(() => {
            touch(hub, p);
            hub.backend.addPurchase(p.objectId, entry.productId);
        });
    }
    return { status: 200, payload: { result: { coins, productId: product } } };
}

// The game's own request for the rewards of complete missions: their products at no cost.
function claim(hub, ctx, fields) {
    const p = ownPlayer(hub, ctx, fields.playerStatsId);
    if (p === null) return INVALID_SESSION;
    const ids = fields.productIds;
    const wanted = new Set(Array.isArray(ids) && ids.every((i) => typeof i === "string") ? ids.map((i) => i.toLowerCase()) : []);
    const earned = missions.filter((m) => m.rank <= rankOf(p)).flatMap((m) => m.products);
    const earnedLower = new Set(earned.map((i) => i.toLowerCase()));
    if (wanted.size === 0 || ![...wanted].every((i) => earnedLower.has(i))) {
        return { status: 400, payload: { code: 141, error: "not the reward of a complete mission" } };
    }
    const owned = hub.backend.purchases(p.objectId);
    hub.backend.transaction(() => {
        for (const i of earned) {
            if (wanted.has(i.toLowerCase()) && !owned.includes(i)) {
                owned.push(i);
                hub.backend.addPurchase(p.objectId, i);
            }
        }
    });
    return { status: 200, payload: { result: { coins: coinsOf(p), productIds: ids } } };
}

// A squad leader publishes the online session it hosts or joins ({"netId", "sessionId"}, an empty
// id when it leaves); a member that lost the leader asks for it ({"netId"}) every few seconds and
// joins the session in result.sessionId, or tries again when it is missing or empty. The game
// ignores the answer to setSessionId.
function setSquadSession(hub, ctx, fields) {
    const { netId, sessionId } = fields;
    if (typeof netId !== "string" || !(pyLen(netId) > 0 && pyLen(netId) <= 64) || typeof sessionId !== "string" || pyLen(sessionId) > MAX_SESSION_ID) {
        return { status: 400, payload: { code: 142, error: `netId and a sessionId of at most ${MAX_SESSION_ID} bytes expected` } };
    }
    // Only the player of that net id may set it; one the server has never seen needs a session from
    // the address.
    const p = hub.backend.player(netId);
    if (p === null ? !hub.backend.anySessionFrom(ctx.ip) : !hub.backend.session(p.objectId, ctx.ip)) return INVALID_SESSION;
    hub.backend.setSquadSession(netId, sessionId, SQUAD_SESSION_SECONDS);
    return { status: 200, payload: { result: { success: true } } };
}

function getSquadSession(hub, ctx, fields) {
    if (!hub.backend.anySessionFrom(ctx.ip)) return INVALID_SESSION;
    const netId = fields.netId;
    if (typeof netId !== "string" || !(pyLen(netId) > 0 && pyLen(netId) <= 64)) return { status: 400, payload: { code: 142, error: "netId missing" } };
    return { status: 200, payload: { result: { sessionId: hub.backend.squadSession(netId) } } };
}

// Every task of the missions the player's rank completes, at its target.
export function missionsProgress(p) {
    const done = p === null ? [] : missions.filter((m) => m.rank <= rankOf(p));
    return {
        daily: { active: [], completed: [], deleted: [] },
        seasonal: done.flatMap((m) => Object.entries(m.tasks).map(([id, value]) => ({ id, value }))),
        rewards: done.map((m) => ({ id: m.reward })),
    };
}

function whereOf(query) {
    try {
        return JSON.parse((query.get("where") ?? ["{}"])[0]);
    } catch {
        return {};
    }
}

function playerStats(hub, ctx, resource, query, fields) {
    const parts = resource.split("/");
    let pid = parts.length >= 3 ? parts[2] : null;
    if (pid === null) {
        const where = whereOf(query);
        const fromWhere = isDict(where) && has(where, "objectId") ? where.objectId : null;
        pid = truthy(fromWhere) ? fromWhere : (query.get("objectId") ?? [null])[0];
    }
    const p = ownPlayer(hub, ctx, pid);
    if (p === null) {
        // A host reads the stats of the players that join it. Anyone playing may read another
        // player's record, without the preferences; only its owner changes it.
        const other = ctx.method === "GET" && typeof pid === "string" && hub.backend.anySessionFrom(ctx.ip) ? hub.backend.playerByObjectId(pid) : null;
        if (other === null) return INVALID_SESSION;
        const { userPrefs, ...shown } = other;
        return { status: 200, payload: { results: [shown], count: 1 } };
    }
    if (ctx.method === "PUT") {
        applyOps(p, fields, false, hub.flags.boosts());
        touch(hub, p);
        return { status: 200, payload: { updatedAt: p.updatedAt } };
    }
    return { status: 200, payload: { results: [p], count: 1 } };
}

// Whether the match a host reports from `ip` was private: one of the reported players who posts
// from that address is in a private game session. The game keeps two NP sessions: the match's
// (owner-bind, index 1; "Training Run" and public in solo training) and the squad's
// (owner-migration, index 2), which is always private and says nothing about the match.
function privateMatch(hub, ip, pids) {
    const hosts = new Set();
    for (const pid of pids) {
        const p = hub.backend.session(pid, ip) ? hub.backend.playerByObjectId(pid) : null;
        if (p !== null && typeof p.uniqueNetId === "string") hosts.add(p.uniqueNetId);
    }
    if (hosts.size === 0) return false;
    return hub.sessions
        .all()
        .some((s) => s.sessionType === "owner-bind" && s.sessionPrivacy === "private" && s.members.some((m) => hosts.has(String(m.userId))));
}

function gameStats(hub, ctx, body, fields) {
    if (ctx.method !== "POST") return { status: 200, payload: { results: [], count: 0 } };
    if (!hub.backend.anySessionFrom(ctx.ip)) return INVALID_SESSION;
    if (Array.isArray(body)) {
        // [{<playerStatsId>: {<stat>: {"__op": "Increment", "amount": n}}}], one entry per player of
        // the match, sent by the match host.
        const pids = body.filter(isDict).flatMap((entry) => Object.keys(entry));
        const boosts = hub.flags.boosts(hub.flags.all().privateRewards !== 1 && privateMatch(hub, ctx.ip, pids));
        hub.backend.transaction(() => {
            for (const entry of body) {
                if (!isDict(entry)) continue;
                for (const [pid, stats] of Object.entries(entry)) {
                    const p = hub.backend.playerByObjectId(pid);
                    if (p === null || !isDict(stats) || !hub.backend.session(pid)) continue;
                    applyOps(p, stats, !hub.backend.session(pid, ctx.ip), boosts);
                    touch(hub, p);
                }
            }
        });
        return { status: 201, payload: { objectId: newObjectId(), createdAt: nowIso() } };
    }
    if (pyLen(pyDumps(fields)) > MAX_VALUE) return { status: 400, payload: { code: 142, error: `entry larger than ${MAX_VALUE} bytes` } };
    const objectId = newObjectId();
    hub.backend.addGameStat({ ...fields, objectId, createdAt: nowIso() });
    return { status: 201, payload: { objectId, createdAt: nowIso() } };
}

function missionsReply(hub, query) {
    const where = whereOf(query);
    const fromWhere = isDict(where) && has(where, "objectId") ? where.objectId : null;
    const raw = truthy(fromWhere) ? fromWhere : (query.get("objectId") ?? [""])[0];
    const pid = pySlice(pyStr(raw), 64);
    // Not wrapped in "result": the game reads the first key as the player.
    return { status: 200, payload: { [pid]: missionsProgress(hub.backend.playerByObjectId(pid)) } };
}

// The parse routes that touch no state; the Worker answers them by itself.
export function statelessParse(method, resource) {
    if (resource.startsWith("functions/getTuningParams")) return { status: 200, payload: { result: { misc: {} } } };
    if (resource.startsWith("functions/getProductCatalog")) return { status: 200, payload: { result: catalogueReply } };
    // Progress reports; the game takes only 204 as success.
    if (resource.startsWith("functions/missions") && method !== "GET") return { status: 204, payload: null };
    return null;
}

export function parse(hub, ctx, resource, query, body) {
    const fields = isDict(body) ? body : {};
    if (resource.startsWith("functions/login")) return gameLogin(hub, ctx, fields);
    if (resource.startsWith("functions/getUserPrefs") || resource.startsWith("functions/setUserPrefs")) {
        const p = ownPlayer(hub, ctx, fields.playerStatsId);
        if (p === null) return INVALID_SESSION;
        if (resource.startsWith("functions/setUserPrefs")) {
            const prefs = has(fields, "data") ? fields.data : "";
            if (typeof prefs !== "string" || pyLen(prefs) > MAX_PREFS) {
                return { status: 400, payload: { code: 142, error: `data must be a string of at most ${MAX_PREFS} bytes` } };
            }
            p.userPrefs = prefs;
            touch(hub, p);
            return { status: 200, payload: { result: { success: true, updatedAt: p.updatedAt } } };
        }
        // The game reads "result" as the base64 string itself; an object makes it fall back to defaults.
        return { status: 200, payload: { result: truthy(p.userPrefs) ? p.userPrefs : "" } };
    }
    const stateless = statelessParse(ctx.method, resource);
    if (stateless) return stateless;
    if (resource.startsWith("functions/getReceiptsByCategory")) {
        const p = ownPlayer(hub, ctx, fields.playerStatsId);
        if (p === null) return INVALID_SESSION;
        const bought = hub.backend.purchases(p.objectId).map((productId) => ({ productId }));
        return { status: 200, payload: { result: [...freeReceipts, ...bought] } };
    }
    if (resource.startsWith("functions/setSessionId")) return setSquadSession(hub, ctx, fields);
    if (resource.startsWith("functions/getSessionId")) return getSquadSession(hub, ctx, fields);
    if (resource.startsWith("functions/purchaseProducts")) return claim(hub, ctx, fields);
    if (resource.startsWith("functions/purchaseProduct")) return purchase(hub, ctx, fields);
    if (resource.startsWith("functions/missions")) return missionsReply(hub, query);
    if (resource.startsWith("classes/PlayerStats")) return playerStats(hub, ctx, resource, query, fields);
    if (resource.startsWith("classes/GameStats")) return gameStats(hub, ctx, body, fields);
    return { status: 404, payload: { code: 141, error: `function not implemented: ${resource}` } };
}
