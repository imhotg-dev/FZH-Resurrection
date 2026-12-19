import { unixSeconds } from "../../clock.js";
import { isObject, parseJsonBody } from "../qjson.js";
import { qtInt, splitList, trimmed } from "../query.js";
import { callerTitleId, isSelf, jsonError, jsonOk, rfc3339 } from "./common.js";

// webapi_routes_entitlements.cpp and entitlement_db.cpp

const ENT_INVALID_REQUEST = 3161857;
const ENT_INTERNAL_ERROR = 3161858;
const ENT_INVALID_PARAMETER = 3161861;
const ENT_INVALID_JSON = 3161912;
const ENT_NOT_FOUND = 3161955;
const ENT_NOT_AUTHORIZED = 3161956;
const DEFAULT_PAGE_SIZE = 20;
const MAX_PAGE_SIZE = 1000;
const INT_MAX = 0x7fffffff;

const COLUMNS = "title_id, label, entitlement_type, active_date, inactive_date, is_consumable, use_count, use_limit";

const invalidParameter = (name) => jsonError(400, ENT_INVALID_PARAMETER, `Invalid Parameter (${name})`);
const notFound = () => jsonError(404, ENT_NOT_FOUND, "Entitlement not found.");
const notAuthorized = () => jsonError(403, ENT_NOT_AUTHORIZED, "Not authorized");

export const isActive = (e, now) => e.active_date <= now && (e.inactive_date === null || now < e.inactive_date);

function toJson(e, now, withActiveFlag) {
    const o = { active_date: rfc3339(e.active_date) };
    if (withActiveFlag) o.active_flag = isActive(e, now);
    o.entitlement_type = e.entitlement_type;
    o.id = e.label;
    if (e.inactive_date !== null) o.inactive_date = rfc3339(e.inactive_date);
    o.is_consumable = e.is_consumable !== 0;
    o.use_count = e.use_count;
    o.use_limit = e.use_limit;
    return o;
}

// ParseInt: the fallback when absent, else an int in [min, max] or null.
function parseInt(query, name, fallback, min, max) {
    if (!query.has(name)) return fallback;
    const v = qtInt(query.value(name));
    return v !== null && v >= min && v <= max ? v : null;
}

function splitValues(query, name) {
    return query
        .all(name)
        .flatMap((v) => splitList(v))
        .map(trimmed)
        .filter((s) => s !== "");
}

export function listVisible(hub, userId, titleId, serviceLabel) {
    const rows = hub.ctx.storage.sql
        .exec(`SELECT ${COLUMNS} FROM entitlement WHERE user_id=? AND service_label=? AND title_id IN (?, '')`, userId, serviceLabel, titleId)
        .toArray();
    const byLabel = new Map();
    for (const e of rows) {
        const seen = byLabel.get(e.label);
        if (!seen || (seen.title_id === "" && e.title_id !== "")) byLabel.set(e.label, e);
    }
    for (const e of granted(hub, serviceLabel)) byLabel.set(e.label, e);
    return [...byLabel.values()].sort((a, b) =>
        a.active_date !== b.active_date ? a.active_date - b.active_date : a.label < b.label ? -1 : a.label > b.label ? 1 : 0,
    );
}

// What the operator's switches (flags.js) hand every player, on the game's service label only.
const granted = (hub, serviceLabel) => (serviceLabel === 0 ? hub.flags.grantedEntitlements(unixSeconds()) : []);

function getVisible(hub, userId, titleId, serviceLabel, label) {
    const flagged = granted(hub, serviceLabel).find((e) => e.label === label);
    if (flagged) return flagged;
    const rows = hub.ctx.storage.sql
        .exec(
            `SELECT ${COLUMNS} FROM entitlement WHERE user_id=? AND service_label=? AND label=? AND title_id IN (?, '') ORDER BY title_id`,
            userId,
            serviceLabel,
            label,
            titleId,
        )
        .toArray();
    return rows.length > 0 ? rows[rows.length - 1] : null;
}

function list(hub, ctx, auth, query, [userKey]) {
    if (!isSelf(userKey, auth)) return notAuthorized();
    const types = splitValues(query, "entitlement_type");
    const ids = splitValues(query, "id");
    if (types.length === 0 && ids.length === 0) return invalidParameter("entitlement_type");
    if (types.some((t) => t !== "service" && t !== "unified")) return invalidParameter("entitlement_type");
    if (query.has("sort") && query.value("sort") !== "active_date") return invalidParameter("sort");
    const direction = query.value("direction");
    if (query.has("direction") && direction !== "asc" && direction !== "desc") return invalidParameter("direction");
    const serviceLabel = parseInt(query, "service_label", 0, 0, INT_MAX);
    if (serviceLabel === null) return invalidParameter("service_label");
    const start = parseInt(query, "start", 0, 0, INT_MAX);
    if (start === null) return invalidParameter("start");
    const size = parseInt(query, "size", DEFAULT_PAGE_SIZE, 1, MAX_PAGE_SIZE);
    if (size === null) return invalidParameter("size");
    const withActiveFlag = splitValues(query, "fields").includes("active_flag");

    let rows = listVisible(hub, auth.userId, callerTitleId(hub, auth.userId), serviceLabel).filter(
        (e) => (types.length === 0 || types.includes(e.entitlement_type)) && (ids.length === 0 || ids.includes(e.label)),
    );
    if (direction === "desc") rows = rows.reverse();
    const total = rows.length;
    // The game sends the index of the first entry it wants (start=64 after a page of 64). shadNet
    // multiplies start by size instead and answers that second request with nothing, which the
    // game repeats without end.
    const first = Math.min(start, total);
    const last = Math.min(first + size, total);
    const now = unixSeconds();
    const entitlements = rows.slice(first, last).map((e) => toJson(e, now, withActiveFlag));
    return jsonOk({ entitlements, size: entitlements.length, start, total_results: total });
}

function getOne(hub, ctx, auth, query, [userKey, label]) {
    if (!isSelf(userKey, auth)) return notAuthorized();
    const serviceLabel = parseInt(query, "service_label", 0, 0, INT_MAX);
    if (serviceLabel === null) return invalidParameter("service_label");
    const withActiveFlag = splitValues(query, "fields").includes("active_flag");
    const e = getVisible(hub, auth.userId, callerTitleId(hub, auth.userId), serviceLabel, label);
    if (!e) return notFound();
    return jsonOk(toJson(e, unixSeconds(), withActiveFlag));
}

function consume(hub, ctx, auth, query, [userKey, label]) {
    if (!isSelf(userKey, auth)) return notAuthorized();
    const serviceLabel = parseInt(query, "service_label", 0, 0, INT_MAX);
    if (serviceLabel === null) return invalidParameter("service_label");
    const obj = parseJsonBody(ctx.body);
    if (!isObject(obj)) return jsonError(400, ENT_INVALID_JSON, "Invalid JSON");
    const count = obj.use_count;
    if (typeof count !== "number" || count < 1 || count > INT_MAX || !Number.isInteger(count)) {
        return invalidParameter("use_count");
    }
    const now = unixSeconds();
    const row = getVisible(hub, auth.userId, callerTitleId(hub, auth.userId), serviceLabel, label);
    if (!row) return notFound();
    if (row.is_consumable === 0) return jsonError(400, ENT_INVALID_REQUEST, "Entitlement is not consumable.");
    if (!isActive(row, now)) return jsonError(400, ENT_INVALID_REQUEST, "Entitlement is not active.");
    try {
        const remaining =
            hub.ctx.storage.sql
                .exec(
                    `UPDATE entitlement SET use_count=use_count+?, use_limit=use_limit-?
                     WHERE user_id=? AND title_id=? AND service_label=? AND label=?
                     AND is_consumable=1 AND use_limit>=? AND active_date<=? AND (inactive_date IS NULL OR inactive_date>?)
                     RETURNING use_limit`,
                    count,
                    count,
                    auth.userId,
                    row.title_id,
                    serviceLabel,
                    label,
                    count,
                    now,
                    now,
                )
                .toArray()[0]?.use_limit ?? null;
        if (remaining === null) return jsonError(400, ENT_INVALID_REQUEST, "Not enough uses remaining.");
        return jsonOk({ use_limit: remaining });
    } catch {
        return jsonError(500, ENT_INTERNAL_ERROR, "Internal server error");
    }
}

export function register(router, withAuth) {
    router.add("GET", "/v1/users/<arg>/entitlements", withAuth(list));
    router.add("GET", "/v1/users/<arg>/entitlements/<arg>", withAuth(getOne));
    router.add("PUT", "/v1/users/<arg>/entitlements/<arg>", withAuth(consume));
}
