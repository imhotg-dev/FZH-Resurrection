import { FriendFlag } from "../../database.js";
import { qtLongLong, splitList } from "../query.js";
import {
    DEFAULT_REGION,
    UP_INVALID_QUERY_PARAM,
    UP_QUERY_PARAM_REQUIRED,
    WEBAPI_RESOURCE_NOT_FOUND,
    accessDenied,
    clientOf,
    encodeNpId,
    isSelf,
    jsonError,
    jsonOk,
    lookupId,
    makePresenceEntry,
    resolveUserKey,
    visibleClientOf,
} from "./common.js";

// webapi_routes_profile.cpp

function computeRelation(hub, callerId, targetId) {
    if (callerId === targetId) return "me";
    const rel = hub.db.getRelStatus(callerId, targetId);
    if (rel) {
        if (rel.caller & FriendFlag.Blocked) return "blocked";
        if (rel.caller & FriendFlag.Friend && rel.other & FriendFlag.Friend) return "friend";
        if (rel.caller & FriendFlag.Friend) return "requesting friend";
        if (rel.other & FriendFlag.Friend) return "requested friend";
    }
    const callerFriends = new Set(hub.db.getRelationships(callerId).friends.map((f) => f.userId));
    return hub.db.getRelationships(targetId).friends.some((f) => callerFriends.has(f.userId)) ? "friend of friends" : "no relationship";
}

function buildProfile(hub, userId, onlineId, fields, isDefault, callerUserId) {
    const has = (f) => fields.includes(f);
    const wantPresence = has("presence");
    const wantRelation = has("relation");
    const relation = wantRelation || wantPresence ? computeRelation(hub, callerUserId, userId) : "";

    const p = {};
    if (isDefault || has("user")) p.user = { onlineId, accountId: String(userId) };
    if (isDefault || has("region")) p.region = DEFAULT_REGION;
    if (isDefault || has("npId")) p.npId = encodeNpId(onlineId);
    if (isDefault || has("avatarUrl") || has("avatarUrls")) {
        const avatar = hub.ctx.storage.sql.exec("SELECT avatar_url FROM account WHERE user_id=?", userId).toArray()[0]?.avatar_url ?? "";
        if (avatar !== "") p.avatarUrl = avatar;
    }
    if (isDefault || has("aboutMe")) p.aboutMe = "";
    if (isDefault || has("languagesUsed")) p.languagesUsed = [];
    if ((has("personalDetail") || has("personalDetail.displayName")) && callerUserId === userId) {
        p.personalDetail = { displayName: onlineId };
    }
    if (has("isOfficiallyVerified")) p.isOfficiallyVerified = false;
    if (wantRelation) p.relation = relation;
    if (wantPresence && (relation === "me" || relation === "friend")) {
        const self = callerUserId === userId;
        const target = self ? clientOf(hub, userId) : visibleClientOf(hub, userId);
        let sameGame = false;
        if (target && !self) {
            const callerComId = clientOf(hub, callerUserId)?.comId ?? "";
            sameGame = callerComId !== "" && callerComId === target.comId;
        }
        p.presence = {
            primaryInfo: makePresenceEntry(
                Boolean(target),
                target?.platform ?? "",
                self || sameGame ? (target?.gameStatus ?? "") : "",
                "",
                target?.npTitleId ?? "",
                target?.titleName ?? "",
                true,
                false,
            ),
        };
    }
    return p;
}

function fieldsOf(query) {
    const fields = splitList(query.value("fields") || "@default");
    return { fields, isDefault: fields.includes("@default") };
}

export function register(router, withAuth) {
    router.add(
        null,
        "/v1/profiles",
        withAuth((hub, ctx, auth, query) => {
            let accountIds = [];
            if (query.has("accountIds")) {
                accountIds = splitList(query.value("accountIds"));
                if (accountIds.length === 0 || accountIds.length > 50) {
                    return jsonError(400, UP_INVALID_QUERY_PARAM, "Invalid parameter in query string (parameter: 'accountIds')");
                }
            } else if (query.has("onlineId")) {
                const onlineIds = splitList(query.value("onlineId"));
                if (onlineIds.length === 0 || onlineIds.length > 50) {
                    return jsonError(400, UP_INVALID_QUERY_PARAM, "Invalid parameter in query string (parameter: 'onlineId')");
                }
                for (const oid of onlineIds) {
                    const uid = hub.db.getUserId(oid);
                    if (uid !== null) accountIds.push(String(uid));
                }
            } else {
                return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'accountIds' or 'onlineId' parameter required in query string");
            }
            const { fields, isDefault } = fieldsOf(query);
            const profiles = [];
            for (const idStr of accountIds) {
                const accId = qtLongLong(idStr);
                if (accId === null) continue;
                const id = lookupId(accId);
                const name = hub.db.getUsername(id);
                if (name === null) continue;
                profiles.push(buildProfile(hub, id, name, fields, isDefault, auth.userId));
            }
            return jsonOk({ profiles, size: profiles.length });
        }),
    );

    router.add(
        null,
        "/v1/users/<arg>/profile",
        withAuth((hub, ctx, auth, query, [userKey]) => {
            const userId = resolveUserKey(hub, userKey, auth);
            if (userId === null) return jsonError(404, WEBAPI_RESOURCE_NOT_FOUND, "The specified user does not exist");
            const onlineId = hub.db.getUsername(userId) ?? auth.npid;
            const { fields, isDefault } = fieldsOf(query);
            return jsonOk(buildProfile(hub, userId, onlineId, fields, isDefault, auth.userId));
        }),
    );

    router.add(
        null,
        "/v1/users/<arg>/profile/personalDetail/isAvailable",
        withAuth((hub, ctx, auth, query, [userKey]) => (isSelf(userKey, auth) ? jsonOk({}) : accessDenied())),
    );
}
