import { describe, expect, it } from "vitest";
import { Command, Notification } from "../src/protocol.js";
import { shadnet } from "./client.js";
import { closeAll, expectNotification, expectQuiet, ok, userIdOf } from "./helpers.js";
import { Event, createRoom, expectEvent, joinRoom, leaveRoom, newTitle, num, player, roomEvent } from "./matching-helpers.js";

const bytes = (...v) => new Uint8Array(v);
const message = (client) => expectNotification(client, Notification.RoomMessage, shadnet.NotifyRoomMessage);
const send = (client, roomId, castType, dstMemberIds, msg) =>
    ok(client, Command.SendRoomMessage, shadnet.SendRoomMessageRequest, { roomId, castType, dstMemberIds, msg });
const memberList = (client, roomId) =>
    ok(client, Command.GetRoomMemberDataExternalList, shadnet.GetRoomMemberDataExternalListRequest, { roomId }, shadnet.GetRoomMemberDataExternalListReply);

// The guest of an invitation keeps its own squad room open and joins the host's room as its
// third member, as in the real three-player logs.
describe("invitation join as the third member", () => {
    async function lobby() {
        const title = newTitle();
        const host = await player(title, { ctxId: 1 });
        const second = await player(title, { ctxId: 1 });
        const guest = await player(title, { ctxId: 1 });
        const { roomId } = await createRoom(host, { maxSlots: 4, flags: 0x84000000 });
        await joinRoom(second, roomId);
        await roomEvent(host);
        const own = await createRoom(guest, { maxSlots: 4 });
        return { host, second, guest, roomId, ownRoomId: own.roomId };
    }

    it("gives every client the right members, events and messages", async () => {
        const { host, second, guest, roomId, ownRoomId } = await lobby();
        const hostId = await userIdOf(host.npid);

        const joined = await joinRoom(guest, roomId);
        expect(joined).toMatchObject({ memberId: 0x33, curMembers: 3 });
        expect(joined.details).toMatchObject({ meMemberId: 0x33, ownerMemberId: 0x11 });
        expect(joined.details.members.map((m) => [m.npid, m.memberId, m.isOwner])).toEqual([
            [host.npid, 0x11, true],
            [second.npid, 0x22, false],
            [guest.npid, 0x33, false],
        ]);
        for (const peer of [host, second]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { roomId: num(roomId), event: Event.MemberJoined });
            expect(ev.body.member).toMatchObject({ npid: guest.npid, memberId: 0x33, isOwner: false });
        }
        await expectQuiet(guest);

        const listed = await memberList(guest, roomId);
        expect(listed.members.map((m) => m.npid).sort()).toEqual([host.npid, second.npid, guest.npid].sort());

        // The guest reports to the host only.
        await send(guest, roomId, 2, [0x11], bytes(4, 0x10, 0, 0, 0x30));
        const report = (await message(host)).body;
        expect(report).toMatchObject({ srcMemberId: 0x33, srcNpid: guest.npid, castType: 2, dstMemberIds: [0x11] });
        expect([...report.msg]).toEqual([4, 0x10, 0, 0, 0x30]);
        await expectQuiet(second);

        // The host's broadcast reaches both other members, with the host as source.
        await send(host, roomId, 1, [], bytes(4, 0x10, 0, 0, 0x31));
        for (const peer of [second, guest]) {
            const m = (await message(peer)).body;
            expect({ ...m, roomId: num(m.roomId), srcAccountId: num(m.srcAccountId), msg: [...m.msg] }).toMatchObject({
                roomId: num(roomId),
                srcMemberId: 0x11,
                srcNpid: host.npid,
                srcAccountId: hostId,
                castType: 1,
                dstMemberIds: [0x22, 0x33],
                msg: [4, 0x10, 0, 0, 0x31],
            });
        }
        await expectQuiet(host);

        // A change to the guest's own room stays there.
        await ok(guest, Command.SetRoomDataInternal, shadnet.SetRoomDataInternalRequest, {
            roomId: ownRoomId,
            flagFilter: 0xc0000000,
            flagAttr: 0x40000000,
        });
        for (const p of [host, second, guest]) await expectQuiet(p);

        // Leaving and joining again: the others hear both, the new member id is fresh.
        await leaveRoom(guest, roomId);
        for (const peer of [host, second]) {
            const ev = await roomEvent(peer);
            expectEvent(ev, { event: Event.MemberLeft });
            expect(ev.body.member.memberId).toBe(0x33);
        }
        const again = await joinRoom(guest, roomId);
        expect(again.details.meMemberId).toBe(0x34);
        expect(again.details.members.map((m) => m.memberId)).toEqual([0x11, 0x22, 0x34]);
        for (const peer of [host, second]) expect((await roomEvent(peer)).body.member.memberId).toBe(0x34);
        await send(host, roomId, 3, [0x34], bytes(2));
        expect((await message(guest)).body.dstMemberIds).toEqual([0x34]);
        for (const p of [host, second, guest]) await expectQuiet(p);
        closeAll(host, second, guest);
    });
});
