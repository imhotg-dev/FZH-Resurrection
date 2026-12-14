import { describe, expect, it } from "vitest";
import { Command, ErrorType, HEADER_SIZE, Notification } from "../src/protocol.js";
import { shadnet } from "./client.js";
import { call, closeAll, errorOf, expectNotification, expectQuiet, ok, userIdOf, waitOffline } from "./helpers.js";
import {
    Event,
    FULL,
    OWNER,
    createRoom,
    expectEvent,
    joinError,
    joinRoom,
    leaveRoom,
    newTitle,
    num,
    player,
    roomEvent,
    search,
} from "./matching-helpers.js";

const bytes = (...v) => new Uint8Array(v);

const members = (roomId, client) =>
    ok(client, Command.GetRoomMemberDataExternalList, shadnet.GetRoomMemberDataExternalListRequest, { roomId }, shadnet.GetRoomMemberDataExternalListReply);

describe("matching context", () => {
    it("ContextStart and ContextStop reply with the error byte only", async () => {
        const c = await player(newTitle(), { start: false });
        const start = await call(c, Command.ContextStart, shadnet.ContextStartRequest, { ctxId: 3 });
        expect([start.error, start.size]).toEqual([ErrorType.NoError, HEADER_SIZE + 1]);
        const stop = await call(c, Command.ContextStop, shadnet.ContextStopRequest, { ctxId: 3 });
        expect([stop.error, stop.size]).toEqual([ErrorType.NoError, HEADER_SIZE + 1]);
        expect((await c.request(Command.ContextStart, new Uint8Array([3, 0, 0, 0, 8]))).error).toBe(ErrorType.Malformed);
        expect(await c.next()).toBeNull();
    });

    it("refuses matching commands before login", async () => {
        const { connect } = await import("./helpers.js");
        const c = await connect();
        for (const cmd of [Command.ContextStart, Command.CreateRoom, Command.SearchRoom, Command.SetSignalingAddr]) {
            expect((await c.request(cmd, new Uint8Array(0))).error).toBe(ErrorType.Unauthorized);
        }
        c.close();
    });
});

describe("CreateRoom", () => {
    it("replies with the room and its owner, routing attributes by id", async () => {
        const title = newTitle();
        const a = await player(title, { headers: { "CF-Connecting-IP": "203.0.113.5" } });
        const userId = await userIdOf(a.npid);
        const rep = await createRoom(a, {
            maxSlots: 4,
            worldId: 1,
            teamId: 2,
            flags: FULL | 0x8,
            externalSearchIntAttrs: [{ attrId: 0x4c, attrValue: 10 }, { attrId: 0x60, attrValue: 1 }],
            internalBinAttrs: [{ attrId: 0x57, data: bytes(1, 2) }, { attrId: 0x55, data: bytes(3) }],
            externalSearchBinAttrs: [{ attrId: 0x54, data: bytes(4) }],
            externalBinAttrs: [{ attrId: 0x58, data: bytes(5) }, { attrId: 0x70, data: bytes(6) }],
            memberBinAttrs: [{ attrId: 0x59, data: bytes(7) }],
        });
        expect(num(rep.roomId)).toBeGreaterThan(0);
        expect(rep).toMatchObject({ serverId: 1, worldId: 1, lobbyId: 0, memberId: 0x11, maxSlots: 4, flags: 0x8, curMembers: 1 });
        const d = rep.details;
        expect(d.meMemberId).toBe(0x11);
        expect(d.ownerMemberId).toBe(0x11);
        expect(d.roomData).toMatchObject({
            publicSlots: 4,
            privateSlots: 0,
            openPublicSlots: 3,
            openPrivateSlots: 0,
            maxSlot: 4,
            serverId: 1,
            worldId: 1,
            joinedSlotMask: 1,
            flags: 0x8,
        });
        expect(num(d.roomData.roomId)).toBe(num(rep.roomId));
        expect(d.roomData.binAttrsInternal.map((a) => [a.attrId, [...a.data], a.updateMemberId])).toEqual([
            [0x57, [1, 2], 0x11],
            [0x58, [5], 0x11],
        ]);
        expect(d.members).toHaveLength(1);
        const owner = d.members[0];
        expect(owner).toMatchObject({
            npid: a.npid,
            memberId: 0x11,
            teamId: 2,
            isOwner: true,
            flagAttr: OWNER,
            addr: "203.0.113.5",
            port: 0,
            platform: 3,
        });
        expect(num(owner.accountId)).toBe(userId);
        expect(Math.abs(num(owner.joinDate) / 1000 - Date.now())).toBeLessThan(60000);
        expect(owner.binAttrsInternal.map((x) => [x.attrId, [...x.data]])).toEqual([[0x59, [7]]]);

        const found = await search(a);
        expect(found.rooms).toHaveLength(1);
        const ext = found.rooms[0];
        expect(ext.externalSearchIntAttrs).toEqual([expect.objectContaining({ attrId: 0x4c, attrValue: 10 })]);
        expect(ext.externalSearchBinAttrs.map((x) => [x.attrId, [...x.data]])).toEqual([[0x54, [4]]]);
        expect(ext.externalBinAttrs.map((x) => [x.attrId, [...x.data]])).toEqual([[0x55, [3]]]);
        expect(ext).toMatchObject({ ownerNpid: a.npid, ownerPlatform: 3, curMembers: 1 });
        a.close();
    });

    it("builds groups and private slots", async () => {
        const a = await player(newTitle());
        const rep = await createRoom(a, {
            maxSlots: 6,
            groupConfigs: [
                { slotCount: 2, hasLabel: true, label: bytes(1), hasPasswd: true },
                { slotCount: 4, hasLabel: true, label: bytes(2), hasPasswd: false },
            ],
            joinGroupLabel: bytes(2),
        });
        const room = rep.details.roomData;
        expect(room.groups.map((g) => [g.groupId, g.hasPasswd, g.hasLabel, [...g.label], g.slotCount, g.numMembers])).toEqual([
            [1, true, true, [1], 2, 0],
            [2, false, true, [2], 4, 1],
        ]);
        expect(rep.details.members[0].groupId).toBe(2);
        expect(room).toMatchObject({ publicSlots: 4, privateSlots: 2, openPublicSlots: 4, openPrivateSlots: 1 });

        const counted = await createRoom(a, { maxSlots: 4, groupConfigCount: 2, roomPasswordPresent: true });
        expect(counted.details.roomData.groups.map((g) => [g.groupId, g.hasPasswd, g.hasLabel, g.slotCount])).toEqual([
            [1, true, false, 0],
            [2, true, false, 0],
        ]);

        const masked = await createRoom(a, { maxSlots: 4, hasPasswdSlotMask: true, passwdSlotMask: 0b0110 });
        expect(masked.details.roomData).toMatchObject({ publicSlots: 2, privateSlots: 2, openPublicSlots: 1, openPrivateSlots: 2 });
        expect(num(masked.details.roomData.passwdSlotMask)).toBe(6);
        a.close();
    });

    it("uses the session's world and lobby when the request has none, and clamps the slots", async () => {
        const a = await player(newTitle());
        const first = await createRoom(a, { worldId: 70000, lobbyId: 5, maxSlots: 0 });
        expect(first).toMatchObject({ worldId: 70000, lobbyId: 5, maxSlots: 1 });
        // The session keeps the world as a u16, so 70000 comes back as 4464.
        const second = await createRoom(a, { worldId: 0, lobbyId: 0 });
        expect(second).toMatchObject({ worldId: 4464, lobbyId: 5 });
        a.close();
    });
});

describe("JoinRoom", () => {
    it("adds the member, tells the others with its sender's ctx_id, and fills the room", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 7 });
        const b = await player(title, { ctxId: 9 });
        const c = await player(title);
        const rep = await createRoom(a, { maxSlots: 2 });
        const roomId = rep.roomId;

        const joined = await joinRoom(b, roomId, { teamId: 3, memberBinAttrs: [{ attrId: 0x59, data: bytes(8) }] });
        expect(joined).toMatchObject({ memberId: 0x22, maxSlots: 2, curMembers: 2, flags: FULL });
        expect(joined.details.members.map((m) => [m.npid, m.memberId, m.isOwner])).toEqual([
            [a.npid, 0x11, true],
            [b.npid, 0x22, false],
        ]);
        expect(joined.details).toMatchObject({ meMemberId: 0x22, ownerMemberId: 0x11 });
        expect(joined.details.roomData).toMatchObject({ joinedSlotMask: 3, openPublicSlots: 0 });

        const ev = await roomEvent(a);
        expectEvent(ev, { ctxId: 9, roomId: num(roomId), event: Event.MemberJoined, eventCause: 4 });
        expect(ev.body.member).toMatchObject({ npid: b.npid, memberId: 0x22, teamId: 3, isOwner: false, flagAttr: 0, platform: 3 });
        expect(ev.body.member.binAttrsInternal.map((x) => [x.attrId, [...x.data]])).toEqual([[0x59, [8]]]);
        await expectQuiet(b);

        expect(await joinError(c, roomId)).toBe(ErrorType.RoomFull);
        expect(await joinError(b, roomId)).toBe(ErrorType.RoomFull);
        await leaveRoom(b, roomId);
        await roomEvent(a);
        expect(await joinError(a, roomId)).toBe(ErrorType.RoomAlreadyJoined);
        expect(await joinError(c, 999999999)).toBe(ErrorType.RoomMissing);

        const other = await player(newTitle());
        expect(await joinError(other, roomId)).toBe(ErrorType.RoomMissing);
        closeAll(a, b, c, other);
    });

    it("applies the room's and the members' allow and block lists", async () => {
        const title = newTitle();
        const a = await player(title);
        const b = await player(title);
        const bId = await userIdOf(b.npid);
        const aId = await userIdOf(a.npid);

        const cases = [
            { allowedOnlineIds: ["someoneelse"] },
            { blockedOnlineIds: [b.npid] },
            { allowedAccountIds: [aId] },
            { blockedAccountIds: [bId] },
        ];
        for (const fields of cases) {
            const r = await createRoom(a, fields);
            expect(await joinError(b, r.roomId), JSON.stringify(fields)).toBe(ErrorType.Blocked);
        }
        const allowed = await createRoom(a, { allowedOnlineIds: [b.npid], allowedAccountIds: [bId] });
        await joinRoom(b, allowed.roomId);
        await leaveRoom(b, allowed.roomId);

        // The owner's own block list, given when it created the room, is the room's; a member's
        // block list comes from its JoinRoom.
        const open = await createRoom(a);
        expect(await joinError(b, open.roomId, { blockedOnlineIds: [a.npid] })).toBe(ErrorType.Blocked);
        expect(await joinError(b, open.roomId, { blockedAccountIds: [aId] })).toBe(ErrorType.Blocked);
        const c = await player(title);
        await joinRoom(c, open.roomId, { blockedOnlineIds: [b.npid] });
        expect(await joinError(b, open.roomId)).toBe(ErrorType.Blocked);
        closeAll(a, b, c);
    });
});

describe("leaving", () => {
    it("migrates ownership to the longest-present member and destroys the empty room", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 1 });
        const b = await player(title, { ctxId: 2 });
        const c = await player(title, { ctxId: 3 });
        const { roomId } = await createRoom(a);
        await joinRoom(b, roomId);
        await roomEvent(a);
        await joinRoom(c, roomId);
        await roomEvent(a);
        await roomEvent(b);

        const left = await leaveRoom(a, roomId);
        expect(num(left.roomId)).toBe(num(roomId));
        for (const peer of [b, c]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 1, roomId: num(roomId), event: Event.MemberLeft, eventCause: 1 });
            expect(ev.body.member).toMatchObject({ npid: a.npid, memberId: 0x11, isOwner: false, flagAttr: 0, platform: 3 });
            expect(num(ev.body.member.accountId)).toBe(0);
        }
        await expectQuiet(a);
        let list = await members(roomId, b);
        expect(list.members.map((m) => [m.npid, m.memberId, m.role])).toEqual([
            [b.npid, 0x22, 2],
            [c.npid, 0x33, 1],
        ]);
        const ext = (await search(b)).rooms[0];
        expect(ext).toMatchObject({ ownerNpid: b.npid, curMembers: 2 });

        expect(await errorOf(a, Command.LeaveRoom, shadnet.LeaveRoomRequest, { roomId })).toBe(ErrorType.RoomMissing);
        expect(await errorOf(a, Command.LeaveRoom, shadnet.LeaveRoomRequest, { roomId: 999999999 })).toBe(ErrorType.RoomMissing);

        // The freed slot 1 is reused, with the next counter value.
        expect((await joinRoom(a, roomId)).memberId).toBe(0x14);
        await roomEvent(b);
        await roomEvent(c);
        await leaveRoom(a, roomId);
        await roomEvent(b);
        await roomEvent(c);

        await leaveRoom(b, roomId);
        expectEvent(await roomEvent(c), { event: Event.MemberLeft, ctxId: 2 });
        list = await members(roomId, c);
        expect(list.members.map((m) => [m.npid, m.role])).toEqual([[c.npid, 2]]);

        await leaveRoom(c, roomId);
        expect((await search(c)).rooms).toEqual([]);
        expect(await joinError(a, roomId)).toBe(ErrorType.RoomMissing);
        expect(await errorOf(c, Command.GetRoomMemberDataExternalList, shadnet.GetRoomMemberDataExternalListRequest, { roomId })).toBe(
            ErrorType.NotFound,
        );
        await expectQuiet(c);
        closeAll(a, b, c);
    });

    it("leaves the room when a member's socket drops, migrating ownership", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 4 });
        const b = await player(title);
        const c = await player(title);
        const { roomId } = await createRoom(a);
        await joinRoom(b, roomId);
        await roomEvent(a);
        await joinRoom(c, roomId);
        await roomEvent(a);
        await roomEvent(b);

        a.close();
        for (const peer of [b, c]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 4, event: Event.MemberLeft, eventCause: 5 });
            expect(ev.body.member.npid).toBe(a.npid);
        }
        const list = await members(roomId, b);
        expect(list.members.map((m) => [m.npid, m.role])).toEqual([
            [b.npid, 2],
            [c.npid, 1],
        ]);

        c.close();
        expectEvent(await roomEvent(b), { event: Event.MemberLeft });
        b.close();
        await waitOffline(b.npid);
        const d = await player(title);
        expect(await joinError(d, roomId)).toBe(ErrorType.RoomMissing);
        d.close();
    });

    it("keeps a member whose context was stopped when its socket drops, as shadNet does", async () => {
        const title = newTitle();
        const a = await player(title);
        const b = await player(title);
        const { roomId } = await createRoom(a);
        await joinRoom(b, roomId);
        await roomEvent(a);
        await ok(b, Command.ContextStop, shadnet.ContextStopRequest, { ctxId: 7 });
        b.close();
        await waitOffline(b.npid);
        await expectQuiet(a);
        expect((await members(roomId, a)).members.map((m) => m.npid)).toEqual([a.npid, b.npid]);
        a.close();
    });
});

describe("KickoutRoomMember", () => {
    it("kicks, tells the target and the rest, and can block the target", async () => {
        const title = newTitle();
        const a = await player(title, { ctxId: 11 });
        const b = await player(title);
        const c = await player(title);
        const { roomId } = await createRoom(a);
        await joinRoom(b, roomId);
        await roomEvent(a);
        await joinRoom(c, roomId);
        await roomEvent(a);
        await roomEvent(b);

        const kick = (client, targetMemberId, blockKickFlag = 0) =>
            call(client, Command.KickoutRoomMember, shadnet.KickoutRoomMemberRequest, { roomId, targetMemberId, blockKickFlag });
        expect((await kick(b, 0x33)).error).toBe(ErrorType.Unauthorized);
        expect((await kick(a, 0)).error).toBe(ErrorType.InvalidInput);
        expect((await kick(a, 0x11)).error).toBe(ErrorType.InvalidInput);
        expect((await kick(a, 0x99)).error).toBe(ErrorType.NotFound);
        const outsider = await player(title);
        expect((await kick(outsider, 0x22)).error).toBe(ErrorType.RoomMissing);

        const r = await kick(a, 0x22, 1);
        expect(r.error).toBe(ErrorType.NoError);
        const kicked = await roomEvent(b);
        expectEvent(kicked, { ctxId: 11, roomId: num(roomId), event: Event.KickedOut, eventCause: 2, errorCode: 0xff000019 | 0 });
        expect(kicked.body.member).toBeNull();
        for (const peer of [a, c]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 11, event: Event.MemberLeft, eventCause: 2 });
            expect(ev.body.member).toMatchObject({ npid: b.npid, memberId: 0x22 });
            if (peer === a) expect(ev.seq).toBeGreaterThan(r.seq);
        }
        await expectQuiet(b);
        expect(await joinError(b, roomId)).toBe(ErrorType.Blocked);

        expect((await kick(a, 0x33)).error).toBe(ErrorType.NoError);
        await roomEvent(c);
        await roomEvent(a);
        await joinRoom(c, roomId);
        closeAll(a, b, c, outsider);
    });
});

describe("room data", () => {
    async function room3() {
        const title = newTitle();
        const a = await player(title, { ctxId: 21 });
        const b = await player(title, { ctxId: 22 });
        const c = await player(title, { ctxId: 23 });
        const { roomId } = await createRoom(a, { maxSlots: 3, flags: 0x1 });
        await joinRoom(b, roomId);
        await roomEvent(a);
        await joinRoom(c, roomId);
        await roomEvent(a);
        await roomEvent(b);
        return { a, b, c, roomId };
    }

    it("SetRoomDataInternal updates flags and attributes and tells the other members", async () => {
        const { a, b, c, roomId } = await room3();
        const r = await ok(
            a,
            Command.SetRoomDataInternal,
            shadnet.SetRoomDataInternalRequest,
            {
                roomId,
                flagFilter: 0x3 | FULL,
                flagAttr: 0x2,
                binAttrs: [{ attrId: 0x58, data: bytes(9, 9) }, { attrId: 0x99, data: bytes(1) }],
                hasPasswdMask: true,
                passwdSlotMask: 0b100,
            },
            shadnet.SetRoomDataInternalReply,
        );
        expect(num(r.roomId)).toBe(num(roomId));
        for (const peer of [b, c]) {
            const ev = await roomEvent(peer);
            // FULL is protected: the room is full and stays so.
            expectEvent(ev, { ctxId: 21, event: Event.RoomDataInternal, eventCause: 4, flags: 0x2 | FULL, hasPasswdMask: true });
            expect(num(ev.body.passwdSlotMask)).toBe(4);
            expect(ev.body.binAttrs.map((x) => [x.attrId, [...x.data], x.updateMemberId])).toEqual([[0x58, [9, 9], 0x11]]);
        }
        await expectQuiet(a);

        const outsider = await player(newTitle());
        expect(await errorOf(outsider, Command.SetRoomDataInternal, shadnet.SetRoomDataInternalRequest, { roomId })).toBe(
            ErrorType.RoomMissing,
        );
        const list = await ok(c, Command.GetRoomDataExternalList, shadnet.GetRoomDataExternalListRequest, { roomIds: [roomId] }, shadnet.GetRoomDataExternalListReply);
        expect(list.rooms[0]).toMatchObject({ flags: 0x2 | FULL, privateSlots: 1, publicSlots: 2 });
        closeAll(a, b, c, outsider);
    });

    it("SetRoomMemberDataInternal updates a member and tells the other members", async () => {
        const { a, b, c, roomId } = await room3();
        await ok(b, Command.SetRoomMemberDataInternal, shadnet.SetRoomMemberDataInternalRequest, {
            roomId,
            memberId: 0x22,
            teamId: 5,
            flagFilter: 0xffffffff,
            flagAttr: OWNER | 0x10,
            binAttrs: [{ attrId: 0x57, data: bytes(1) }, { attrId: 0x59, data: bytes(6) }],
        });
        for (const peer of [a, c]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { ctxId: 22, event: Event.MemberDataInternal, eventCause: 4 });
            expect(ev.body.member).toMatchObject({ npid: b.npid, memberId: 0x22, teamId: 5, flagAttr: 0x10, isOwner: false });
            expect(ev.body.member.binAttrsInternal.map((x) => [x.attrId, [...x.data]])).toEqual([[0x59, [6]]]);
        }
        await expectQuiet(b);
        expect(
            await errorOf(a, Command.SetRoomMemberDataInternal, shadnet.SetRoomMemberDataInternalRequest, { roomId, memberId: 0x99 }),
        ).toBe(ErrorType.RoomMissing);
        expect(
            await errorOf(a, Command.SetRoomMemberDataInternal, shadnet.SetRoomMemberDataInternalRequest, { roomId: 999999999, memberId: 0x11 }),
        ).toBe(ErrorType.RoomMissing);
        closeAll(a, b, c);
    });

    it("SetRoomDataExternal changes what searches return, without notifications", async () => {
        const { a, b, c, roomId } = await room3();
        await ok(b, Command.SetRoomDataExternal, shadnet.SetRoomDataExternalRequest, {
            roomId,
            searchIntAttrs: [{ attrId: 0x4d, attrValue: 3 }, { attrId: 0x10, attrValue: 1 }],
            searchBinAttrs: [{ attrId: 0x54, data: bytes(1) }],
            extBinAttrs: [{ attrId: 0x56, data: bytes(2) }],
        });
        const ext = (await search(a)).rooms[0];
        expect(ext.externalSearchIntAttrs.map((x) => [x.attrId, x.attrValue])).toEqual([[0x4d, 3]]);
        expect(ext.externalSearchBinAttrs.map((x) => [x.attrId, [...x.data]])).toEqual([[0x54, [1]]]);
        expect(ext.externalBinAttrs.map((x) => [x.attrId, [...x.data]])).toEqual([[0x56, [2]]]);
        for (const p of [a, b, c]) await expectQuiet(p);
        expect(await errorOf(a, Command.SetRoomDataExternal, shadnet.SetRoomDataExternalRequest, { roomId: 999999999 })).toBe(
            ErrorType.RoomMissing,
        );
        closeAll(a, b, c);
    });

    it("SendRoomMessage delivers by cast type", async () => {
        const { a, b, c, roomId } = await room3();
        const aId = await userIdOf(a.npid);
        const send = (client, castType, dstMemberIds, msg = bytes(1, 2, 3)) =>
            call(client, Command.SendRoomMessage, shadnet.SendRoomMessageRequest, { roomId, castType, dstMemberIds, msg });
        const message = (client) => expectNotification(client, Notification.RoomMessage, shadnet.NotifyRoomMessage);

        const r = await send(a, 1, []);
        expect(r.error).toBe(ErrorType.NoError);
        for (const peer of [b, c]) {
            const m = (await message(peer)).body;
            expect({ ...m, roomId: num(m.roomId), srcAccountId: num(m.srcAccountId), msg: [...m.msg] }).toMatchObject({
                ctxId: 21,
                roomId: num(roomId),
                srcMemberId: 0x11,
                event: 0x2102,
                castType: 1,
                dstMemberIds: [0x22, 0x33],
                srcNpid: a.npid,
                srcAccountId: aId,
                srcPlatform: 3,
                msg: [1, 2, 3],
            });
        }
        await expectQuiet(a);

        expect((await send(b, 2, [0x33, 0x11])).error).toBe(ErrorType.NoError);
        expect((await message(c)).body.dstMemberIds).toEqual([0x33]);
        await expectQuiet(a);

        expect((await send(c, 3, [0x22, 0x22, 0x33, 0x99])).error).toBe(ErrorType.NoError);
        expect((await message(b)).body.dstMemberIds).toEqual([0x22, 0x22]);
        expect((await message(b)).body.dstMemberIds).toEqual([0x22, 0x22]);
        await expectQuiet(b);

        expect((await send(a, 2, [])).error).toBe(ErrorType.InvalidInput);
        expect((await send(a, 2, [0x11])).error).toBe(ErrorType.NotFound);
        expect((await send(a, 3, [0x99])).error).toBe(ErrorType.NotFound);
        expect((await send(a, 9, [0x22])).error).toBe(ErrorType.InvalidInput);
        const outsider = await player(newTitle());
        expect((await send(outsider, 1, [])).error).toBe(ErrorType.RoomMissing);
        closeAll(a, b, c, outsider);
    });
});
