import { qtInt, qtLongLong, splitList, trimmed } from "../query.js";
import {
    DEFAULT_REGION,
    UP_INVALID_QUERY_PARAM,
    UP_QUERY_PARAM_REQUIRED,
    WEBAPI_RESOURCE_NOT_FOUND,
    accessDenied,
    clientOf,
    compareCI,
    encodeNpId,
    isSelf,
    jsonError,
    jsonOk,
    localizedStatus,
    lookupId,
    makePresence,
    parsePaging,
    resolveUserKey,
    visibleClientOf,
} from "./common.js";

// webapi_routes_users.cpp

const invalidParam = (name) => jsonError(400, UP_INVALID_QUERY_PARAM, `Invalid parameter in query string (parameter: '${name}')`);

const avatarOf = (hub, userId) =>
    hub.ctx.storage.sql.exec("SELECT avatar_url FROM account WHERE user_id=?", userId).toArray()[0]?.avatar_url ?? "";

function fieldsOf(query) {
    const fields = splitList(query.value("fields") || "@default");
    return { fields, isDefault: fields.includes("@default") };
}

function insertFlatIdentity(entry, fields, onlineId, accountId) {
    if (fields.includes("onlineId")) entry.onlineId = onlineId;
    if (fields.includes("accountId")) entry.accountId = String(accountId);
}

function buildAccountIdList(users, key, offset, limit) {
    const total = users.length;
    const arr = [];
    for (let i = offset; i < total && arr.length < limit; i++) arr.push(String(users[i].userId));
    return {
        [key]: arr,
        totalItemCount: total,
        nextOffset: offset + arr.length < total ? offset + arr.length : 0,
        previousOffset: Math.max(0, offset - Math.max(1, limit)),
    };
}

function buildUserList(users, key, fields, wantUser, wantNpId, offset, limit) {
    const total = users.length;
    const arr = [];
    for (let i = offset; i < total && arr.length < limit; i++) {
        const u = users[i];
        const entry = {};
        if (wantUser) entry.user = { onlineId: u.npid, accountId: String(u.userId) };
        insertFlatIdentity(entry, fields, u.npid, u.userId);
        if (wantNpId) entry.npId = encodeNpId(u.npid);
        arr.push(entry);
    }
    return { [key]: arr, start: offset, size: arr.length, totalResults: total };
}

function stableSort(list, cmp) {
    return list
        .map((v, i) => ({ v, i }))
        .sort((a, b) => cmp(a.v, b.v) || a.i - b.i)
        .map((x) => x.v);
}

function friendList(hub, auth, query, fields, isDefault, offset, limit, presenceType, presenceDetail) {
    const wantPresence = presenceType !== "";
    const wantUser = isDefault || fields.includes("user") || fields.includes("onlineId") || fields.includes("accountId");
    const wantRegion = isDefault || fields.includes("region");
    const wantNpId = isDefault || fields.includes("npId");
    const wantDetail = fields.includes("personalDetail") || fields.includes("personalDetail.displayName");
    const wantAvatar = fields.includes("avatarUrl") || fields.includes("avatarUrls");
    const wantVerified = fields.includes("isOfficiallyVerified");
    const filter = query.value("filter");
    const sortKey = query.value("sort");
    const direction = query.value("direction");
    const npLanguages = query.value("npLanguages");

    let friends = hub.db.getRelationships(auth.userId).friends;
    const snaps = new Map();
    let callerComId = "";
    if (wantPresence) {
        for (const f of friends) {
            const c = visibleClientOf(hub, f.userId);
            if (c) snaps.set(f.userId, c);
        }
        callerComId = clientOf(hub, auth.userId)?.comId ?? "";
    }
    const sameGameOf = (snap) => Boolean(snap) && callerComId !== "" && snap.comId === callerComId;

    if (wantPresence && (filter === "online" || filter === "incontext")) {
        friends = friends.filter((f) => (filter === "online" ? Boolean : sameGameOf)(snaps.get(f.userId)));
    }
    if (sortKey !== "") {
        const desc = direction === "desc";
        const byStatus = sortKey.startsWith("onlineStatus");
        const thenId = sortKey === "onlineStatus+onlineId";
        const rank = (id) => (snaps.has(id) ? 0 : 1);
        friends = stableSort(friends, (a, b) => {
            if (byStatus) {
                const d = rank(a.userId) - rank(b.userId);
                if (d !== 0) return desc ? -d : d;
                if (!thenId) return 0;
            }
            const c = compareCI(a.npid, b.npid);
            return desc ? -c : c;
        });
    }

    const total = friends.length;
    const arr = [];
    for (let i = offset; i < total && arr.length < limit; i++) {
        const { userId, npid } = friends[i];
        const entry = {};
        if (wantUser) entry.user = { onlineId: npid, accountId: String(userId) };
        insertFlatIdentity(entry, fields, npid, userId);
        if (wantNpId) entry.npId = encodeNpId(npid);
        if (wantRegion) entry.region = DEFAULT_REGION;
        if (wantDetail) entry.personalDetail = { displayName: npid };
        if (wantAvatar) {
            const avatar = avatarOf(hub, userId);
            if (avatar !== "") entry.avatarUrl = avatar;
        }
        if (wantVerified) entry.isOfficiallyVerified = false;
        if (wantPresence) {
            const snap = snaps.get(userId);
            const sameGame = sameGameOf(snap);
            if (snap) {
                const gameStatus = localizedStatus(snap.gameStatus, snap.localized, npLanguages);
                entry.presence = makePresence(
                    presenceType,
                    true,
                    snap.platform,
                    sameGame ? gameStatus : "",
                    sameGame ? snap.gameData : "",
                    snap.npTitleId,
                    snap.titleName,
                    presenceDetail,
                    sameGame,
                    "",
                );
            } else {
                entry.presence = makePresence(presenceType, false, "", "", "", "", "", presenceDetail, false, "");
            }
        }
        arr.push(entry);
    }
    return { friendList: arr, start: offset, size: arr.length, totalResults: total };
}

function buildVerifiedUser(hub, userId, onlineId, avatarSizes, pictureSizes) {
    const avatarUrl = avatarOf(hub, userId);
    const entry = { accountId: String(userId), onlineId, isOfficiallyVerified: true };
    if (avatarUrl !== "") entry.avatarUrls = avatarSizes.map((size) => ({ size, avatarUrl }));
    const pd = { displayName: onlineId };
    if (avatarUrl !== "") pd.profilePictureUrls = pictureSizes.map((size) => ({ size, profilePictureUrl: avatarUrl }));
    entry.personalDetail = pd;
    return entry;
}

function parseSizes(query, param, allowed, fallback) {
    const out = [];
    for (const size of splitList(query.value(param))) {
        const s = trimmed(size);
        if (allowed.includes(s) && !out.includes(s)) out.push(s);
    }
    return out.length ? out : [fallback];
}

export function register(router, withAuth) {
    router.add(
        null,
        "/v1/friendOnlineIdLists",
        withAuth((hub, req, auth, query) => {
            if (!query.has("accountIds")) {
                return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'accountIds' parameter required in query string");
            }
            const ids = splitList(query.value("accountIds"));
            if (ids.length === 0 || ids.length > 10) return invalidParam("accountIds");
            const lists = [];
            for (const idStr of ids) {
                const accId = qtLongLong(idStr);
                if (accId === null) continue;
                const id = lookupId(accId);
                lists.push({
                    user: { onlineId: hub.db.getUsername(id) ?? "", accountId: accId.toString() },
                    friendOnlineIdLists: hub.db
                        .getRelationships(id)
                        .friends.map((f) => ({ onlineId: f.npid, accountId: String(f.userId) })),
                });
            }
            return jsonOk({ friendOnlineIdLists: lists });
        }),
    );

    router.add(
        null,
        "/v1/users/<arg>/friendList",
        withAuth((hub, req, auth, query, [userKey]) => {
            if (!isSelf(userKey, auth)) return accessDenied();
            if (!query.has("friendStatus")) {
                return jsonError(400, UP_QUERY_PARAM_REQUIRED, "'friendStatus' parameter required in query string");
            }
            if (query.value("friendStatus") !== "friend") return invalidParam("friendStatus");
            const { fields, isDefault } = fieldsOf(query);
            const { limit, offset } = parsePaging(query, 100, 500);
            const presenceType = query.value("presenceType");
            const wantPresence = presenceType !== "";
            if (wantPresence && !["primary", "platform", "incontext"].includes(presenceType)) {
                return invalidParam("presenceType");
            }
            const presenceDetail = wantPresence && query.value("presenceDetail") === "true";
            const sortKey = query.value("sort");
            if ((sortKey === "onlineStatus" || sortKey === "onlineStatus+onlineId") && !wantPresence) {
                return invalidParam("sort");
            }
            return jsonOk(friendList(hub, auth, query, fields, isDefault, offset, limit, presenceType, presenceDetail));
        }),
    );

    for (const key of ["blockList", "blockingUsers"]) {
        router.add(
            null,
            `/v1/users/<arg>/${key}`,
            withAuth((hub, req, auth, query, [userKey]) => {
                if (!isSelf(userKey, auth)) return accessDenied();
                const { fields, isDefault } = fieldsOf(query);
                const { limit, offset } = parsePaging(query, 2000, 2000);
                const blocked = hub.db.getRelationships(auth.userId).blocked;
                return jsonOk(
                    buildUserList(blocked, key, fields, isDefault || fields.includes("user"), fields.includes("npId"), offset, limit),
                );
            }),
        );
    }

    router.add(
        null,
        "/v1/users/<arg>/friends",
        withAuth((hub, req, auth, query, [userKey]) => {
            const targetId = resolveUserKey(hub, userKey, auth);
            if (targetId === null) {
                return jsonError(404, WEBAPI_RESOURCE_NOT_FOUND, `The user does not exist (user: '${userKey}')`);
            }
            const friendStatus = query.value("friendStatus");
            if (friendStatus !== "" && friendStatus !== "friend") return invalidParam("friendStatus");
            const { limit, offset } = parsePaging(query, 500, 2000);
            let friends = hub.db.getRelationships(targetId).friends;
            if (query.value("sort") === "onlineId") {
                const desc = query.value("direction") === "desc";
                friends = stableSort(friends, (a, b) => (desc ? -1 : 1) * compareCI(a.npid, b.npid));
            }
            return jsonOk(buildAccountIdList(friends, "friends", offset, limit));
        }),
    );

    router.add(
        null,
        "/v1/users/<arg>/blocks",
        withAuth((hub, req, auth, query, [userKey]) => {
            if (!isSelf(userKey, auth)) return accessDenied();
            const { limit, offset } = parsePaging(query, 2000, 2000);
            return jsonOk(buildAccountIdList(hub.db.getRelationships(auth.userId).blocked, "blockList", offset, limit));
        }),
    );

    router.add(
        null,
        "/v1/users/<arg>/verifiedAccountsByTitle",
        withAuth((hub, req, auth, query, [userKey]) => {
            if (!isSelf(userKey, auth)) return accessDenied();
            const avatarSizes = parseSizes(query, "avatarSizes", ["s", "m", "l"], "l");
            const pictureSizes = parseSizes(query, "profilePictureSizes", ["s", "m", "l", "xl"], "xl");
            let limit = qtInt(query.value("limit"));
            if (limit === null || limit < 0) limit = 100;
            let npTitleId = clientOf(hub, auth.userId)?.npTitleId ?? "";
            if (npTitleId === "") npTitleId = hub.lastLoginTitleId.get(auth.userId) ?? "";
            const verifiedUsers = limit > 0 ? [buildVerifiedUser(hub, auth.userId, auth.npid, avatarSizes, pictureSizes)] : [];
            return jsonOk({ titleId: npTitleId, totalResults: verifiedUsers.length, verifiedUsers });
        }),
    );

    router.add(
        null,
        "/v3/users/<arg>/communication/restriction/status",
        withAuth((hub, req, auth, query, [userKey]) => {
            if (!isSelf(userKey, auth)) return accessDenied();
            return jsonOk({ restricted: false });
        }),
    );
}
