import { expect } from "vitest";
import { Command, ErrorType, Notification } from "../src/protocol.js";
import { shadnet, uniqueName } from "./client.js";
import { call, expectNotification, newAccount, ok, signIn } from "./helpers.js";

export const Event = Object.freeze({
    MemberJoined: 0x1101,
    MemberLeft: 0x1102,
    KickedOut: 0x1103,
    RoomDestroyed: 0x1104,
    OwnerChanged: 0x1105,
    RoomDataInternal: 0x1106,
    MemberDataInternal: 0x1107,
});

export const OWNER = 0x80000000;
export const AUTO_GRANT = 0x80000000;
export const FULL = 0x20000000;
export const HIDDEN = 0x10000000;

// A title id of its own, so each test has its own room pool.
export const newTitle = () => uniqueName("T");

// A signed-in player of `titleId` with a started matching context `ctxId`. `features` is the
// login's ClientFeature bits.
export async function player(titleId, { ctxId = 7, headers = {}, start = true, features = 0 } = {}) {
    const account = await newAccount();
    const client = await signIn(account, { titleId, features }, headers);
    if (start) await ok(client, Command.ContextStart, shadnet.ContextStartRequest, { ctxId });
    client.npid = account.npid;
    return client;
}

export const createRoom = (client, fields = {}) =>
    ok(client, Command.CreateRoom, shadnet.CreateRoomRequest, { maxSlots: 4, worldId: 1, ...fields }, shadnet.CreateRoomReply);

export const joinRoom = (client, roomId, fields = {}) =>
    ok(client, Command.JoinRoom, shadnet.JoinRoomRequest, { roomId, ...fields }, shadnet.JoinRoomReply);

export const joinError = async (client, roomId, fields = {}) =>
    (await call(client, Command.JoinRoom, shadnet.JoinRoomRequest, { roomId, ...fields })).error;

export const leaveRoom = (client, roomId) =>
    ok(client, Command.LeaveRoom, shadnet.LeaveRoomRequest, { roomId }, shadnet.LeaveRoomReply);

export const search = (client, fields = {}) =>
    ok(client, Command.SearchRoom, shadnet.SearchRoomRequest, { worldId: 1, ...fields }, shadnet.SearchRoomReply);

export const roomEvent = (client) => expectNotification(client, Notification.RoomEvent, shadnet.NotifyRoomEvent);

export const num = (v) => Number(v);

export { ErrorType };

export function expectEvent(n, fields) {
    expect({ ...n.body, roomId: num(n.body.roomId) }).toMatchObject(fields);
}
