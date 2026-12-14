import { AUTH_CODE_LIFETIME } from "../authcodes.js";
import { DbError } from "../database.js";
import { reply } from "../dispatcher.js";
import { constantTimeEqual, generateSalt, generateToken, hashPassword } from "../password.js";
import { onSessionOffline, onSessionOnline } from "../presence.js";
import { decodeProto, encodeProto, shadnet, u64 } from "../proto.js";
import { ErrorType } from "../protocol.js";
import { freshMatching, getSession, setSession, signedInSession, signOut, socketsOfUser } from "../session.js";
import { matchingKeyFor } from "../worlds.js";

const DEFAULT_AVATAR_URL = "https://shadps4.net/shad_net/assets/avatar/default_01.png";

// ClientSession::IsValidNpid. Qt walks UTF-16 code units, so a surrogate half is never a letter.
export function isValidNpid(npid) {
    if (npid.length < 3 || npid.length > 16) {
        return false;
    }
    for (let i = 0; i < npid.length; i++) {
        const unit = npid.charCodeAt(i);
        if (unit >= 0xd800 && unit <= 0xdfff) {
            return false;
        }
        const ch = npid[i];
        if (ch !== "-" && ch !== "_" && !/[\p{L}\p{N}]/u.test(ch)) {
            return false;
        }
    }
    return npid !== "DeletedUser";
}

// Database::CheckUser without the e-mail token check (EmailValidated is off by default).
function checkUser(db, npid, password) {
    const account = db.findAccount(npid);
    if (!account) {
        return null;
    }
    return constantTimeEqual(hashPassword(password, account.salt), account.hash) ? account : null;
}

function isRegistrationAllowed(secretKey, key) {
    return secretKey === "" || (key !== "" && key === secretKey);
}

export function create({ hub, reader }) {
    const req = decodeProto(shadnet.RegistrationRequest, reader);
    if (!req) {
        return reply(ErrorType.Malformed);
    }
    if (!isRegistrationAllowed(hub.config.registrationSecretKey, req.secretKey)) {
        return reply(ErrorType.Unauthorized);
    }
    return reply(registerAccount(hub, req));
}

// The checks and the insert of Create once the registration key is accepted; the ErrorType.
export function registerAccount(hub, { npid, password, email, avatarUrl }) {
    if (!isValidNpid(npid)) {
        return ErrorType.InvalidInput;
    }
    if (password === "" || email === "") {
        return ErrorType.InvalidInput;
    }

    const salt = generateSalt();
    const err = hub.db.createAccount({
        npid,
        hash: hashPassword(password, salt),
        salt,
        avatarUrl: avatarUrl === "" ? DEFAULT_AVATAR_URL : avatarUrl,
        email,
        token: generateToken(),
    });
    switch (err) {
        case null:
            return ErrorType.NoError;
        case DbError.ExistingUsername:
            return ErrorType.CreationExistingUsername;
        case DbError.ExistingEmail:
            return ErrorType.CreationExistingEmail;
        default:
            return ErrorType.CreationError;
    }
}

// A session left behind by a client that went away without closing (a crash, a PC put to sleep)
// would keep its account "already logged in" until the network noticed. A login from the same
// address takes its place, unless it is the launcher's (no title) and a game holds the session:
// the launcher must never sign the player's own game out.
function supersedes(titleId, peerAddr, held) {
    if (peerAddr === "" || peerAddr !== held.peerAddr) return false;
    return titleId !== "" || (held.titleId ?? "") === "";
}

export function login({ hub, ws, session, reader }) {
    const req = decodeProto(shadnet.LoginRequest, reader);
    if (!req) {
        return reply(ErrorType.Malformed);
    }
    const account = checkUser(hub.db, req.npid, req.password);
    if (!account) {
        return reply(ErrorType.LoginInvalidPassword);
    }
    if (account.banned) {
        return reply(ErrorType.LoginError);
    }
    const held = socketsOfUser(hub.ctx, account.userId);
    if (held.some((other) => other === ws || !supersedes(req.titleId, session.peerAddr ?? "", getSession(other)))) {
        return reply(ErrorType.LoginAlreadyLoggedIn);
    }
    for (const other of held) hub.closeSocket(other, 1000, "signed in again", "takeover");

    hub.db.updateLoginTime(account.userId);

    if (session.authenticated) {
        // Signing in again on the same socket as somebody else: the old identity goes offline.
        hub.logSessionEnd(session, "replaced");
        onSessionOffline(hub, session);
    }
    // The matching state belongs to the connection in shadNet: a new login only changes its key.
    const keyId = hub.matching.keyId(matchingKeyFor(req.titleId, hub.worlds));
    const matching = session.matching ? { ...session.matching, keyId } : freshMatching(keyId);
    const signedIn = signedInSession(account, req.appearOffline, session.peerAddr ?? "", matching, {
        titleId: req.titleId,
        titleName: req.titleName,
        features: req.features,
    });
    setSession(ws, signedIn);
    // A new clients entry starts without the WebAPI presence of an earlier session.
    hub.presence.clear(account.userId);
    // shadNet's lastLoginTitleId: outlives the session, though only in memory.
    if (signedIn.titleId !== "") hub.lastLoginTitleId.set(account.userId, signedIn.titleId);

    const rels = hub.db.getRelationships(account.userId);
    const friends = rels.friends.map(({ userId, npid }) => ({
        npid,
        online: socketsOfUser(hub.ctx, userId).some((s) => !getSession(s).appearOffline),
    }));
    const body = encodeProto(shadnet.LoginReply, {
        avatarUrl: account.avatarUrl,
        userId: account.userId,
        friends,
        friendRequestsSent: rels.requestsSent.map((r) => r.npid),
        friendRequestsReceived: rels.requestsReceived.map((r) => r.npid),
        blocked: rels.blocked.map((r) => r.npid),
    });

    onSessionOnline(hub, signedIn);
    return reply(ErrorType.NoError, body);
}

export function terminate() {
    return reply(ErrorType.NoError, null, true);
}

// Delete takes two NUL-terminated strings, not a protobuf message.
export function deleteAccount({ hub, ws, session, reader }) {
    const npid = reader.cstring(false);
    const password = reader.cstring(false);
    if (reader.error) {
        return reply(ErrorType.Malformed);
    }
    const account = checkUser(hub.db, npid, password);
    if (!account) {
        return reply(ErrorType.LoginInvalidPassword);
    }
    if (account.userId !== session.userId && !session.admin) {
        return reply(ErrorType.Unauthorized);
    }
    if (!hub.db.deleteAccount(account.userId)) {
        return reply(ErrorType.DbFail);
    }
    hub.scores.forgetCachedBoards();

    if (account.userId === session.userId) {
        // shadNet drops the session without telling friends it went offline.
        signOut(ws);
    } else {
        for (const other of socketsOfUser(hub.ctx, account.userId)) {
            hub.closeSocket(other, 1000, "account deleted");
        }
    }
    return reply(ErrorType.NoError, null, true);
}

export function getToken({ hub, session }) {
    const token = hub.db.getToken(session.userId);
    if (!token) {
        return reply(ErrorType.DbFail);
    }
    return reply(
        ErrorType.NoError,
        encodeProto(shadnet.GetTokenReply, { token, userId: u64(session.userId), npid: session.npid }),
    );
}

const MAX_CLIENT_ID_BYTES = 128;
const MAX_SCOPE_BYTES = 1024;
const utf8Length = (s) => new TextEncoder().encode(s).length;

// Issues a one-time code the WebAPI redeems (authcodes.js). Every signed-in session here is
// shown online, so shadNet's "not registered yet" refusal never applies.
export function getAuthorizationCode({ hub, session, reader }) {
    const req = decodeProto(shadnet.GetAuthorizationCodeRequest, reader);
    if (!req) {
        return reply(ErrorType.Malformed);
    }
    const clientIdBytes = utf8Length(req.clientId);
    if (clientIdBytes === 0 || clientIdBytes > MAX_CLIENT_ID_BYTES || utf8Length(req.scope) > MAX_SCOPE_BYTES) {
        return reply(ErrorType.InvalidInput);
    }
    const code = hub.authCodes.issue({
        userId: session.userId,
        clientId: req.clientId,
        scope: req.scope,
        npTitleId: session.titleId || (hub.lastLoginTitleId.get(session.userId) ?? ""),
    });
    if (code === null) {
        return reply(ErrorType.TooSoon);
    }
    return reply(ErrorType.NoError, encodeProto(shadnet.GetAuthorizationCodeReply, { code, expiresIn: AUTH_CODE_LIFETIME }));
}
