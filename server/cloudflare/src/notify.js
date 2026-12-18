import { buildNotification } from "./framing.js";
import { socketOfNpid, socketsOfUser } from "./session.js";

function send(ws, packet) {
    try {
        ws.send(packet);
    } catch {
        // The peer is already gone; its close handler cleans up.
    }
}

// shadNet queues a notification for another session on that session's event loop, so one aimed
// at the socket whose request is being handled leaves after the reply. Only SendSelfNotification
// (notifySelf) writes before the reply.
export function deliver(hub, ws, packet) {
    if (ws === hub.replyingTo) {
        hub.afterReply.push(packet);
    } else if (hub.notifyDelayMs > 0) {
        // Tests on one PC: a notification reaches the other players as late as over the internet.
        setTimeout(() => send(ws, packet), hub.notifyDelayMs);
    } else {
        send(ws, packet);
    }
}

export function notifySelf(ws, type, payload) {
    send(ws, buildNotification(type, payload));
}

// ClientSession::SendNotification: to a user by id, if online.
export function notifyUser(hub, userId, type, payload) {
    const packet = buildNotification(type, payload);
    for (const ws of socketsOfUser(hub.ctx, userId)) {
        deliver(hub, ws, packet);
    }
}

// ClientSession::SendMatchingNotification: to a user by npid, if online.
export function notifyNpid(hub, npid, type, payload) {
    const ws = socketOfNpid(hub.ctx, npid);
    if (ws) {
        deliver(hub, ws, buildNotification(type, payload));
    }
}
