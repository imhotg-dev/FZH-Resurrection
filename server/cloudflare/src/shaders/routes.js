import { authenticate } from "../http/webapi/auth.js";
import { sameText } from "../http/import.js";
import { clientIp } from "../http/backend/index.js";
import { PackError, parseFormat } from "./pack.js";
import { MAX_UPLOAD_BODY, QuotaError } from "./store.js";

// /shaders/v1/<game>/<format>/...: the shared shader list (docs/launcher-contract.md, "Shared
// shader list"). A server without SHADER_LIST_KEY answers 404 to all of it, as one older than it.
//
//   GET  .../manifest           { game, format, revision, id, size, sha256, pipelines, signature }
//   GET  .../<id>.fzhpack       the list
//   POST .../entries            a list of .key and .meta files, as the signed-in account's
//
// /admin/v1/shaders (IMPORT_KEY bearer, as /admin/v1/import):
//   GET                                     counts per list
//   DELETE /admin/v1/shaders/<game>/<format>/<name>   removes a file and keeps it out
//   PUT | DELETE /admin/v1/shaders/bans/<onlineId>    drops and refuses an account's files

export const SHADERS_PATH = "/shaders/";
export const ADMIN_SHADERS_PATH = "/admin/v1/shaders";
const LIST_PATH = /^\/shaders\/v1\/([A-Z]{4}\d{5})\/(\d{1,4}\.\d{1,4}\.\d{1,4})\/(manifest|entries|([0-9a-f]{16})\.fzhpack)$/;
const ADMIN_FILE = /^\/admin\/v1\/shaders\/([A-Z]{4}\d{5})\/(\d{1,4}\.\d{1,4}\.\d{1,4})\/([0-9A-Za-z_]+\.(?:key|meta))$/;
const ADMIN_BAN = /^\/admin\/v1\/shaders\/bans\/([^/]+)$/;
// Per client address: the lists are fetched at each launcher start and after a sign-in.
const READ_LIMIT = [120, 600];
const SEND_ADDRESS_LIMIT = [30, 600];
// Per account, kept across evictions.
const SENDS_PER_DAY = 24;

const json = (status, body, headers = {}) =>
    new Response(JSON.stringify(body), { status, headers: { "Content-Type": "application/json", "Cache-Control": "no-store", ...headers } });
const fail = (status, error, message, headers = {}) => json(status, { error, message }, headers);
const notFound = () => fail(404, "not_found", "No such endpoint.");
const tooMany = (wait) => json(429, { error: "rate_limited", message: `Too many requests. Try again in ${wait} seconds.`, retryAfter: wait }, { "Retry-After": String(wait) });

async function body(request) {
    const declared = request.headers.get("Content-Length");
    if (declared !== null && !(/^\d+$/.test(declared) && Number(declared) <= MAX_UPLOAD_BODY)) return null;
    const bytes = new Uint8Array(await request.arrayBuffer());
    return bytes.length <= MAX_UPLOAD_BODY ? bytes : null;
}

async function send(hub, request, game, format) {
    const wait = hub.limiter.take(`shaders-send|${clientIp(request)}`, ...SEND_ADDRESS_LIMIT);
    if (wait) return tooMany(wait);
    const auth = (request.headers.get("Authorization") ?? "").startsWith("Bearer ") ? authenticate(hub, request) : { error: true };
    if (auth.error) return fail(401, "unauthorized", "Sign in with a registered account.");
    const store = hub.shaders;
    if (store.banned(auth.userId)) return fail(403, "banned", "This account may not send shaders.");
    const key = `shaders|${auth.userId}`;
    const later = hub.limiter.retryAfter(key, SENDS_PER_DAY, 86400);
    if (later) return tooMany(later);
    const bytes = await body(request);
    if (bytes === null) return fail(413, "too_large", `The list is larger than ${MAX_UPLOAD_BODY} bytes.`);
    hub.limiter.record(key);
    try {
        return json(200, await store.submit(auth.userId, game, format, bytes));
    } catch (e) {
        if (e instanceof PackError) return fail(400, "invalid_list", e.message);
        if (e instanceof QuotaError) return fail(403, "quota_exceeded", e.message);
        throw e;
    }
}

async function manifest(hub, game, format) {
    let list = hub.shaders.list(game, format.text);
    const signer = await hub.shaders.key();
    if (list && signer && list.key_id !== signer.keyId) list = await hub.shaders.publish(game, format.text);
    if (!list) return fail(404, "not_found", "No shared shader list for this game and cache format.", { "Cache-Control": "max-age=60" });
    const { revision, id, size, sha256, pipelines, signature } = list;
    return json(200, { game, format: format.text, revision, id, size, sha256, pipelines, signature }, { "Cache-Control": "max-age=60" });
}

function file(hub, game, format, id) {
    const list = hub.shaders.list(game, format.text);
    if (!list || list.id !== id) return fail(404, "not_found", "No such list.");
    return new Response(hub.shaders.listBytes(game, format.text), {
        status: 200,
        headers: { "Content-Type": "application/octet-stream", "Cache-Control": "public, max-age=31536000, immutable" },
    });
}

export async function handleShaders(hub, request, url) {
    const match = LIST_PATH.exec(url.pathname);
    const format = match ? parseFormat(match[2]) : null;
    if (!match || !format || !(await hub.shaders.key())) return notFound();
    const [, game, , what, id] = match;
    const method = what === "entries" ? "POST" : "GET";
    if (request.method !== method) return fail(405, "method_not_allowed", `Use ${method}.`, { Allow: method });
    if (method === "POST") return send(hub, request, game, format);
    const wait = hub.limiter.take(`shaders-read|${clientIp(request)}`, ...READ_LIMIT);
    if (wait) return tooMany(wait);
    return id ? file(hub, game, format, id) : manifest(hub, game, format);
}

export async function adminShaders(hub, request) {
    const key = hub.env.IMPORT_KEY;
    if (typeof key !== "string" || key.length < 32) return json(404, { error: "not_found" });
    if (!sameText(request.headers.get("Authorization") ?? "", `Bearer ${key}`)) return json(401, { error: "unauthorized" });
    const path = new URL(request.url).pathname;
    const store = hub.shaders;
    if (path === ADMIN_SHADERS_PATH) return request.method === "GET" ? json(200, store.stats()) : json(405, { error: "method_not_allowed" });
    const file = ADMIN_FILE.exec(path);
    if (file) {
        if (request.method !== "DELETE") return json(405, { error: "method_not_allowed" });
        return json(200, { removed: await store.remove(file[1], file[2], file[3]) });
    }
    const ban = ADMIN_BAN.exec(path);
    if (!ban) return json(404, { error: "not_found" });
    let name;
    try {
        name = decodeURIComponent(ban[1]);
    } catch {
        return json(404, { error: "not_found" });
    }
    const userId = hub.db.getUserId(name);
    if (userId === null) return json(404, { error: "not_found" });
    const onlineId = hub.db.getUsername(userId);
    if (request.method === "PUT") return json(200, { onlineId, banned: true, dropped: await store.ban(userId, onlineId) });
    if (request.method === "DELETE") return json(200, { onlineId, banned: false, lifted: store.unban(userId) });
    return json(405, { error: "method_not_allowed" });
}
