import { describe, expect, it } from "vitest";
import { Command, ErrorType } from "../src/protocol.js";
import { shadnet } from "./client.js";
import { closeAll, errorOf, expectQuiet, ok, waitOffline } from "./helpers.js";
import { AUTO_GRANT, Event, OWNER, createRoom, expectEvent, joinError, joinRoom, leaveRoom, newTitle, num, player, roomEvent } from "./matching-helpers.js";

const LIFECYCLE = 1;
const members = (roomId, client) =>
    ok(client, Command.GetRoomMemberDataExternalList, shadnet.GetRoomMemberDataExternalListRequest, { roomId }, shadnet.GetRoomMemberDataExternalListReply);

// A squad: `leader` owns a room `flags` that `followers` joined, every join event consumed.
async function squad(title, flags, followers) {
    const leader = followers[0];
    const { roomId } = await createRoom(leader, { flags });
    for (let i = 1; i < followers.length; i++) {
        await joinRoom(followers[i], roomId);
        for (let j = 0; j < i; j++) await roomEvent(followers[j]);
    }
    return roomId;
}

describe("disconnect cleanup", () => {
    it("leaves every room the user is in, not only the last one entered", async () => {
        const title = newTitle();
        const leader = await player(title, { ctxId: 1 });
        const member = await player(title, { ctxId: 1 });
        const host = await player(title, { ctxId: 1 });
        const squadRoom = await squad(title, 0, [leader, member]);
        const { roomId: lobby } = await createRoom(host);
        await joinRoom(leader, lobby);
        await roomEvent(host);

        leader.close();
        const inSquad = await roomEvent(member);
        expectEvent(inSquad, { roomId: num(squadRoom), event: Event.MemberLeft, eventCause: 5 });
        expect(inSquad.body.member.npid).toBe(leader.npid);
        const inLobby = await roomEvent(host);
        expectEvent(inLobby, { roomId: num(lobby), event: Event.MemberLeft, eventCause: 5 });
        await waitOffline(leader.npid);

        expect((await members(squadRoom, member)).members.map((m) => [m.npid, m.role])).toEqual([[member.npid, 2]]);
        expect((await members(lobby, host)).members.map((m) => m.npid)).toEqual([host.npid]);
        await expectQuiet(member);
        closeAll(member, host);
    });
});

describe("owner leaving, with clients that handle the room lifecycle events", () => {
    it("ends a room without OWNER_AUTO_GRANT and tells the members it is destroyed", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1, features: LIFECYCLE });
        const b = await player(title, { ctxId: 2, features: LIFECYCLE });
        const c = await player(title, { ctxId: 3, features: LIFECYCLE });
        const roomId = await squad(title, 0x44000000, [a, b, c]);

        await leaveRoom(a, roomId);
        for (const peer of [b, c]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 1, roomId: num(roomId), event: Event.RoomDestroyed, eventCause: 1 });
            expect(ev.body.member ?? null).toBeNull();
            await expectQuiet(peer);
        }
        await expectQuiet(a);
        expect(await errorOf(b, Command.LeaveRoom, shadnet.LeaveRoomRequest, { roomId })).toBe(ErrorType.RoomMissing);
        expect(await joinError(c, roomId)).toBe(ErrorType.RoomMissing);
        closeAll(a, b, c);
    });

    it("ends it with the MemberDisappeared cause when the owner's socket drops", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1, features: LIFECYCLE });
        const b = await player(title, { ctxId: 1, features: LIFECYCLE });
        const roomId = await squad(title, 0x44000000, [a, b]);

        a.close();
        expectEvent(await roomEvent(b), { roomId: num(roomId), event: Event.RoomDestroyed, eventCause: 5 });
        await waitOffline(a.npid);
        expect(await joinError(b, roomId)).toBe(ErrorType.RoomMissing);
        b.close();
    });

    it("hands a room with OWNER_AUTO_GRANT on and announces the new owner after MemberLeft", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1, features: LIFECYCLE });
        const b = await player(title, { ctxId: 2, features: LIFECYCLE });
        const c = await player(title, { ctxId: 3, features: LIFECYCLE });
        const roomId = await squad(title, AUTO_GRANT, [a, b, c]);

        await leaveRoom(a, roomId);
        for (const peer of [b, c]) {
            expectEvent(await roomEvent(peer), { event: Event.MemberLeft, eventCause: 1 });
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 1, roomId: num(roomId), event: Event.OwnerChanged, eventCause: 1, prevOwnerMemberId: 0x11 });
            expect(ev.body.member).toMatchObject({ npid: b.npid, memberId: 0x22, isOwner: true, flagAttr: OWNER });
        }
        expect((await members(roomId, c)).members.map((m) => [m.npid, m.role])).toEqual([
            [b.npid, 2],
            [c.npid, 1],
        ]);

        // A member that is not the owner leaves as before.
        await leaveRoom(c, roomId);
        expectEvent(await roomEvent(b), { event: Event.MemberLeft });
        await expectQuiet(b);
        closeAll(a, b, c);
    });
});

describe("owner leaving, with an older client in the room", () => {
    it("keeps the room and passes the owner's role on, announcing it only to clients that handle it", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1, features: LIFECYCLE });
        const b = await player(title, { ctxId: 2 });
        const c = await player(title, { ctxId: 3, features: LIFECYCLE });
        const roomId = await squad(title, 0x44000000, [a, b, c]);

        await leaveRoom(a, roomId);
        expectEvent(await roomEvent(b), { event: Event.MemberLeft, eventCause: 1 });
        await expectQuiet(b);
        expectEvent(await roomEvent(c), { event: Event.MemberLeft, eventCause: 1 });
        expectEvent(await roomEvent(c), { event: Event.OwnerChanged, prevOwnerMemberId: 0x11 });
        expect((await members(roomId, c)).members.map((m) => [m.npid, m.role])).toEqual([
            [b.npid, 2],
            [c.npid, 1],
        ]);
        closeAll(a, b, c);
    });

    it("keeps the old behaviour for clients that send no features", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1 });
        const b = await player(title, { ctxId: 2 });
        const roomId = await squad(title, 0x44000000, [a, b]);

        await leaveRoom(a, roomId);
        expectEvent(await roomEvent(b), { event: Event.MemberLeft, eventCause: 1 });
        await expectQuiet(b);
        expect((await members(roomId, b)).members.map((m) => [m.npid, m.role])).toEqual([[b.npid, 2]]);
        closeAll(a, b);
    });
});
