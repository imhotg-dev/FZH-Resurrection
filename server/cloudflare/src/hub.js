import { DurableObject } from "cloudflare:workers";
import { AuthCodeStore } from "./authcodes.js";
import { dispatcher } from "./commands/index.js";
import { cleanupMatchingOnDisconnect } from "./commands/matching.js";
import { Database } from "./database.js";
import { FlagStore } from "./flags.js";
import { FramingError, buildReply, buildServerInfo, parsePacket } from "./framing.js";
import { PayloadReader } from "./payload.js";
import { onSessionOffline } from "./presence.js";
import { ErrorType, PacketType } from "./protocol.js";
import { MatchingStore } from "./matching/store.js";
import { ScoreStore } from "./scores.js";
import { getSession, setSession, signOut, signedOutSession } from "./session.js";
import { SessionLog } from "./sessionlog.js";
import { TrophyStore } from "./trophies.js";
import { TssStore } from "./tss.js";
import { TusStore } from "./tus.js";
import { worldsConfig } from "./worlds.js";
import { backendConfig } from "./http/backend/config.js";
import { Limiter } from "./http/backend/limiter.js";
import { staticRelaySource } from "./http/backend/relays.js";
import { RequestLog } from "./http/backend/requestlog.js";
import { BackendStore } from "./http/backend/store.js";
import { handleHttp } from "./http/index.js";
import { PresenceStore } from "./http/webapi/presencestore.js";
import { purgeUserFromSessions } from "./http/webapi/sessions.js";
import { SessionStore } from "./http/webapi/sessionstore.js";
import { ShaderStore } from "./shaders/store.js";

const CLOSE_NORMAL = 1000;
const CLOSE_PROTOCOL_ERROR = 1002;
const CLOSE_UNSUPPORTED_DATA = 1003;
const CLOSE_POLICY_VIOLATION = 1008;

export class Hub extends DurableObject {
    constructor(ctx, env) {
        super(ctx, env);
        this.db = new Database(ctx.storage);
        this.matching = new MatchingStore(ctx);
        this.scores = new ScoreStore(ctx.storage);
        this.tus = new TusStore(ctx.storage);
        this.tss = new TssStore(ctx.storage);
        this.trophies = new TrophyStore(ctx.storage);
        this.authCodes = new AuthCodeStore(ctx.storage);
        this.worlds = worldsConfig;
        this.presence = new PresenceStore(ctx.storage);
        this.sessions = new SessionStore(ctx.storage);
        this.backendConfig = backendConfig(env);
        this.backend = new BackendStore(ctx.storage);
        this.limiter = new Limiter(ctx.storage);
        this.sessionLog = new SessionLog(ctx.storage);
        this.flags = new FlagStore(ctx.storage);
        this.requestLog = new RequestLog(ctx.storage, this.backendConfig.requestLogEntries);
        this.relaySource = staticRelaySource(this.backendConfig.relayList);
        this.shaders = new ShaderStore(ctx.storage, env.SHADER_LIST_KEY ?? "");
        // TrophiesEnabled is on in the shadnet.cfg we run.
        this.config = {
            registrationSecretKey: env.REGISTRATION_SECRET_KEY ?? "",
            trophiesEnabled: env.TROPHIES_ENABLED !== "false",
        };
        // userId -> title id of the last login that named one (shadNet's lastLoginTitleId).
        this.lastLoginTitleId = new Map();
        // The socket whose request is being handled, and the notifications held for it until
        // its reply has gone out (see notify.js).
        this.replyingTo = null;
        this.afterReply = [];
        this.notifyDelayMs = Math.max(0, Number.parseInt(env.TEST_NOTIFY_DELAY_MS ?? "", 10) || 0);
    }

    async fetch(request) {
        if (request.headers.get("Upgrade")?.toLowerCase() !== "websocket") {
            return handleHttp(this, request);
        }
        const [client, server] = Object.values(new WebSocketPair());
        this.ctx.acceptWebSocket(server);
        // Stands in for shadNet's TCP peer address as the signaling address fallback.
        setSession(server, signedOutSession(request.headers.get("CF-Connecting-IP") ?? ""));
        server.send(buildServerInfo());
        return new Response(null, { status: 101, webSocket: client });
    }

    webSocketMessage(ws, message) {
        if (typeof message === "string") {
            this.closeSocket(ws, CLOSE_UNSUPPORTED_DATA, "binary messages only");
            return;
        }
        let packet;
        try {
            packet = parsePacket(message);
        } catch (e) {
            if (!(e instanceof FramingError)) throw e;
            this.closeSocket(ws, CLOSE_PROTOCOL_ERROR, e.message);
            return;
        }
        // Only requests come from clients; shadNet drops the connection without a reply.
        if (packet.type !== PacketType.Request) {
            this.closeSocket(ws, CLOSE_PROTOCOL_ERROR, "unexpected packet type");
            return;
        }

        let result;
        this.replyingTo = ws;
        try {
            result = dispatcher.dispatch(packet.command, {
                hub: this,
                ws,
                session: getSession(ws),
                reader: new PayloadReader(packet.payload),
            });
        } catch (e) {
            console.error(`command ${packet.command} failed:`, e);
            result = { error: ErrorType.DbFail, body: null, close: false };
        } finally {
            this.replyingTo = null;
        }

        ws.send(buildReply(packet.command, packet.packetId, result.error, result.body));
        for (const notification of this.afterReply.splice(0)) {
            ws.send(notification);
        }
        if (result.error === ErrorType.Malformed) {
            this.closeSocket(ws, CLOSE_POLICY_VIOLATION, "malformed command");
        } else if (result.close) {
            this.closeSocket(ws, CLOSE_NORMAL, "closed by server");
        }
    }

    // Counts only, for the Status entrypoint: names and ids never leave the object.
    statusSummary() {
        const users = new Set();
        let sessions = 0;
        for (const ws of this.ctx.getWebSockets()) {
            const s = getSession(ws);
            if (s.authenticated) {
                users.add(s.userId);
                sessions += 1;
            }
        }
        this.matching.load();
        return { playersOnline: users.size, sessions, rooms: this.matching.rooms.size, at: new Date().toISOString() };
    }

    sessionStats(days) {
        return this.sessionLog.stats(days);
    }

    matchStats(days) {
        return this.matching.log.stats(days);
    }

    featureFlags() {
        return { ...this.flags.all() };
    }

    joinStats(days) {
        return this.matching.joins.stats(days);
    }

    // A failure to log never stops a session from ending.
    logSessionEnd(session, reason) {
        try {
            this.sessionLog.record(session, reason);
        } catch (e) {
            console.error("session log failed:", e);
        }
    }

    webSocketClose(ws) {
        this.endSession(ws, "close");
    }

    webSocketError(ws) {
        this.endSession(ws, "error");
    }

    // ClientSession::CleanupOnDisconnect: the room first, then friends. Safe to call more than
    // once per socket.
    endSession(ws, reason) {
        const session = getSession(ws);
        if (session.authenticated) {
            this.logSessionEnd(session, reason);
            purgeUserFromSessions(this, session.userId);
            this.presence.clear(session.userId);
            signOut(ws);
            cleanupMatchingOnDisconnect(this, session);
            onSessionOffline(this, session);
        }
    }

    closeSocket(ws, code, reason, logged = "server") {
        this.endSession(ws, logged);
        try {
            ws.close(code, reason);
        } catch {
            // Already closed by the peer.
        }
    }
}
