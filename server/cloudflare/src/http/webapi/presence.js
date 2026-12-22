import { notifyUser } from "../../notify.js";
import { Notification } from "../../protocol.js";
import { webApiPushPayload } from "../../webapi.js";
import { isObject, noContent, parseJsonBody, qtStringify, qv } from "../qjson.js";
import { qtLongLong } from "../query.js";
import {
    UP_INVALID_QUERY_PARAM,
    UP_NON_FRIEND_NOT_ALLOWED,
    UP_QUERY_PARAM_REQUIRED,
    accessDenied,
    clientOf,
    encodeNpId,
    isSelf,
    jsonError,
    jsonOk,
    localizedStatus,
    lookupId,
    makePresence,
    presenceRecipients,
    visibleClientOf,
} from "./common.js";

// webapi_routes_presence.cpp

const IN_GAME_PRESENCE = "inGamePresence";
const GAME_STATUS = "np:service:presence:gameStatus";
const GAME_DATA = "np:service:presence:gameData";
const encoder = new TextEncoder();

function push(hub, auth, recipients, dataType, body) {
    for (const r of recipients) {
        notifyUser(
            hub,
            r.userId,
            Notification.WebApiPushEvent,
            webApiPushPayload({
                serviceName: IN_GAME_PRESENCE,
                dataType,
                data: body,
                fromNpid: auth.npid,
                toNpid: r.npid,
                fromAccountId: auth.userId,
                toAccountId: r.userId,
            }),
        );
    }
}

function presenceWrite(leaf) {
    return (hub, ctx, auth, query, [userKey]) => {
        if (!isSelf(userKey, auth)) return accessDenied();
        const parsed = parseJsonBody(ctx.body);
        const obj = isObject(parsed) ? parsed : {};
        const has = (k) => qv.has(obj, k);
        if (leaf === "gameStatus" && !has("gameStatus")) {
            return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'gameStatus' is required in the request body");
        }
        if (has("localizedGameStatus") && !has("gameStatus")) {
            return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'gameStatus' (default) is required when 'localizedGameStatus' is specified");
        }

        const client = clientOf(hub, auth.userId);
        let notify = false;
        if (client) {
            const p = hub.presence.get(auth.userId);
            if (query.value("notificationWithData") === "true") p.notifyWithData = true;
            notify = p.notifyWithData;
            if (has("gameStatus")) p.gameStatus = qv.str(obj.gameStatus);
            if (has("gameData")) p.gameData = qv.str(obj.gameData);
            if (has("localizedGameStatus")) {
                p.localized = {};
                for (const v of qv.arr(obj.localizedGameStatus)) {
                    const le = qv.obj(v);
                    const lang = qv.str(le.npLanguage);
                    if (lang !== "") p.localized[lang] = qv.str(le.gameStatus);
                }
            }
            hub.presence.put(auth.userId, p);
            if (client.appearOffline) return noContent();
        }

        const recipients = client ? presenceRecipients(hub, auth.userId) : [];
        const bodyOf = (key) => (notify ? encoder.encode(qtStringify({ [key]: obj[key] })) : new Uint8Array(0));
        if (has("gameStatus")) push(hub, auth, recipients, GAME_STATUS, bodyOf("gameStatus"));
        if (has("gameData")) push(hub, auth, recipients, GAME_DATA, bodyOf("gameData"));
        return noContent();
    };
}

function presenceDelete(field, dataType) {
    return (hub, ctx, auth, query, [userKey]) => {
        if (!isSelf(userKey, auth)) return accessDenied();
        const client = clientOf(hub, auth.userId);
        if (!client) return noContent();
        const p = hub.presence.get(auth.userId);
        if (field === "gameData") {
            p.gameData = "";
            p.notifyWithData = false;
        } else {
            p.gameStatus = "";
            p.localized = {};
        }
        hub.presence.put(auth.userId, p);
        if (client.appearOffline) return noContent();
        push(hub, auth, presenceRecipients(hub, auth.userId), dataType, new Uint8Array(0));
        return noContent();
    };
}

function presenceRead(hub, ctx, auth, query, [userKey]) {
    const type = query.value("type");
    if (type === "") return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'type' parameter required in query string");
    if (!["primary", "platform", "incontext"].includes(type)) {
        return jsonError(400, UP_INVALID_QUERY_PARAM, "Invalid parameter in query string (parameter: 'type')");
    }
    const platReq = query.value("platform");
    if (platReq !== "" && type === "primary") {
        return jsonError(400, UP_INVALID_QUERY_PARAM, "Invalid parameter in query string (parameter: 'platform')");
    }
    const detail = query.value("presenceDetail") === "true";

    const self = isSelf(userKey, auth);
    let targetId = 0;
    if (self) {
        targetId = auth.userId;
    } else {
        const asId = qtLongLong(userKey);
        if (asId !== null) targetId = lookupId(asId);
        else targetId = hub.db.getUserId(userKey) ?? 0;
    }
    const allowed = self || (targetId !== 0 && hub.db.getRelationships(auth.userId).friends.some((f) => f.userId === targetId));
    if (!allowed) return jsonError(403, UP_NON_FRIEND_NOT_ALLOWED, "Non-friend not allowed");

    const target = self ? clientOf(hub, targetId) : visibleClientOf(hub, targetId);
    const onlineId = hub.db.getUsername(targetId) ?? (self ? auth.npid : userKey);
    let inSameGame = false;
    if (target) {
        const callerComId = clientOf(hub, auth.userId)?.comId ?? "";
        inSameGame = callerComId !== "" && callerComId === target.comId;
    }
    const gameStatus = target ? localizedStatus(target.gameStatus, target.localized, query.value("npLanguages")) : "";
    const presence = makePresence(
        type,
        Boolean(target),
        target?.platform ?? "",
        inSameGame ? gameStatus : "",
        inSameGame ? target.gameData : "",
        target?.npTitleId ?? "",
        target?.titleName ?? "",
        detail,
        inSameGame,
        platReq,
    );
    return jsonOk({ npId: encodeNpId(onlineId), presence });
}

export function register(router, withAuth) {
    router.add("PUT", "/v1/users/<arg>/presence/inGamePresence", withAuth(presenceWrite("inGamePresence")));
    router.add("PUT", "/v1/users/<arg>/presence/gameStatus", withAuth(presenceWrite("gameStatus")));
    router.add("PUT", "/v1/users/<arg>/presence/gameData", withAuth(presenceWrite("gameData")));
    router.add("DELETE", "/v1/users/<arg>/presence/gameData", withAuth(presenceDelete("gameData", GAME_DATA)));
    router.add("DELETE", "/v1/users/<arg>/presence/gameStatus", withAuth(presenceDelete("gameStatus", GAME_STATUS)));
    router.add(null, "/v1/users/<arg>/presence", withAuth(presenceRead));
}
