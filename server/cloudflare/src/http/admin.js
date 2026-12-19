import { socketsOfUser } from "../session.js";
import { newObjectId, PROTECTED_FIELDS } from "./backend/parse.js";
import { nowIso } from "./backend/store.js";
import { FLAG_NAMES, validFlagValue } from "../flags.js";
import { sameText } from "./import.js";

// /admin/v1/accounts/<onlineId>: an operator's view of one account, under the same gate as
// /admin/v1/import (IMPORT_KEY set, else 404). Names are matched in any casing.
//
//   GET     the account and its game player record
//   DELETE  the shadNet account, its backend rows, player record and purchases; no password asked
//   PUT     .../player with a JSON object: sets those fields of the player record, creating it
//           as the game's first login would

export const ADMIN_ACCOUNTS_PATH = "/admin/v1/accounts";
// /admin/v1/flags, under the same gate: GET the flags, PUT a JSON object of the ones to change
// ({"doubleXp": true}, {"privateRewards": 0.5}); both answer with all of them. doubleXp and
// doubleCoins are switches (true or false, off at first); privateRewards is the share of the XP
// and Coins of a private match that players keep, from 0 to 1 (1 at first: all of it).
export const ADMIN_FLAGS_PATH = "/admin/v1/flags";
const PATH = /^\/admin\/v1\/accounts\/([^/]+)(\/player)?$/;

const json = (status, body) => new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", "Cache-Control": "no-store" } });
const isDict = (v) => v !== null && typeof v === "object" && !Array.isArray(v);

function lookUp(hub, name) {
    const userId = hub.db.getUserId(name);
    const username = userId === null ? null : hub.db.getUsername(userId);
    const backendAccount = hub.backend.account(name);
    return { userId, username, backendAccount, onlineId: username ?? backendAccount?.onlineId ?? name };
}

function show(hub, name) {
    const a = lookUp(hub, name);
    if (a.userId === null && a.backendAccount === null) return json(404, { error: "not_found" });
    const player = a.userId === null ? null : hub.backend.player(String(a.userId));
    return json(200, {
        onlineId: a.onlineId,
        userId: a.userId,
        backendAccount: a.backendAccount !== null,
        player,
        purchases: player ? hub.backend.purchaseCount(player.objectId) : 0,
    });
}

function remove(hub, name) {
    const a = lookUp(hub, name);
    if (a.userId === null && a.backendAccount === null) return json(404, { error: "not_found" });
    const result = { onlineId: a.onlineId, account: a.userId !== null, backendAccount: false, player: false, purchases: 0 };
    hub.ctx.storage.transactionSync(() => {
        result.backendAccount = hub.backend.deleteAccount(a.onlineId);
        if (a.userId === null) return;
        Object.assign(result, hub.backend.deletePlayer(String(a.userId)));
        if (!hub.db.deleteAccount(a.userId)) throw new Error("deleteAccount failed");
    });
    if (a.userId !== null) {
        hub.scores.forgetCachedBoards();
        for (const ws of socketsOfUser(hub.ctx, a.userId)) hub.closeSocket(ws, 1000, "account deleted");
    }
    return json(200, result);
}

async function setPlayer(hub, name, request) {
    let fields = null;
    try {
        fields = await request.json();
    } catch {
        fields = null;
    }
    if (!isDict(fields)) return json(400, { error: "invalid_request" });
    const refused = Object.keys(fields).filter((k) => PROTECTED_FIELDS.has(k));
    if (refused.length) return json(400, { error: "protected_field", fields: refused });
    const userId = hub.db.getUserId(name);
    if (userId === null) return json(404, { error: "not_found" });
    const uid = String(userId);
    let p = hub.backend.player(uid);
    if (p === null) {
        let objectId;
        do objectId = newObjectId();
        while (hub.backend.objectIdTaken(objectId));
        p = { objectId, uniqueNetId: uid, nickname: hub.db.getUsername(userId), createdAt: nowIso() };
    }
    Object.assign(p, fields);
    p.updatedAt = nowIso();
    hub.backend.savePlayer(p);
    return json(200, p);
}

// The reply that turns a request away, or null when it carries the operator's key.
function refused(hub, request) {
    const key = hub.env.IMPORT_KEY;
    if (typeof key !== "string" || key.length < 32) return json(404, { error: "not_found" });
    if (!sameText(request.headers.get("Authorization") ?? "", `Bearer ${key}`)) return json(401, { error: "unauthorized" });
    return null;
}

export async function adminFlags(hub, request) {
    const no = refused(hub, request);
    if (no) return no;
    if (request.method === "GET") return json(200, hub.flags.all());
    if (request.method !== "PUT") return json(405, { error: "method_not_allowed" });
    let changes;
    try {
        changes = await request.json();
    } catch {
        changes = null;
    }
    const names = isDict(changes) ? Object.keys(changes) : [];
    if (names.length === 0 || !names.every((n) => validFlagValue(n, changes[n]))) {
        return json(400, { error: "invalid_request", message: `Send a JSON object of values for: ${FLAG_NAMES.join(", ")} (doubleXp and doubleCoins true or false, privateRewards from 0 to 1).` });
    }
    for (const name of names) hub.flags.set(name, changes[name]);
    return json(200, hub.flags.all());
}

export async function adminAccounts(hub, request) {
    const no = refused(hub, request);
    if (no) return no;
    const match = PATH.exec(new URL(request.url).pathname);
    let name = null;
    try {
        name = match ? decodeURIComponent(match[1]) : null;
    } catch {
        name = null;
    }
    if (name === null) return json(404, { error: "not_found" });
    if (match[2]) return request.method === "PUT" ? setPlayer(hub, name, request) : json(405, { error: "method_not_allowed" });
    if (request.method === "GET") return show(hub, name);
    if (request.method === "DELETE") return remove(hub, name);
    return json(405, { error: "method_not_allowed" });
}
