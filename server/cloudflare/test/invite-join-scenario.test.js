import { exports } from "cloudflare:workers";
import { describe, expect, it } from "vitest";
import { closeAll, expectQuiet } from "./helpers.js";
import { inHub } from "./http-helpers.js";
import { Event, createRoom, expectEvent, joinRoom, leaveRoom, newTitle, num, player, roomEvent } from "./matching-helpers.js";

const today = async () => (await exports.Status.joinStats(1))[0];

// The evening of 2026-12-17 as the server saw it: a guest accepts an invitation to the host's
// squad, five seconds later one to the host's lobby, drops out of the lobby and comes back.
describe("squad invitation followed by a lobby invitation", () => {
    async function evening() {
        const title = newTitle();
        const host = await player(title, { ctxId: 1 });
        const third = await player(title, { ctxId: 1 });
        const guest = await player(title, { ctxId: 1 });
        const squad = (await createRoom(host, { maxSlots: 4, flags: 0x84000000 })).roomId;
        await joinRoom(third, squad);
        await roomEvent(host);
        const lobby = (await createRoom(host, { maxSlots: 8, flags: 0x84000000 })).roomId;
        const own = (await createRoom(guest, { maxSlots: 4, flags: 0x84000000 })).roomId;
        return { title, host, third, guest, squad, lobby, own };
    }

    it("tells the host each step in the order it happened", async () => {
        const { host, third, guest, squad, lobby, own } = await evening();

        await leaveRoom(guest, own);
        const inSquad = await joinRoom(guest, squad);
        expect(inSquad.details.members.map((m) => m.npid)).toEqual([host.npid, third.npid, guest.npid]);
        for (const peer of [host, third]) {
            expectEvent(await roomEvent(peer), { roomId: num(squad), event: Event.MemberJoined });
        }

        await leaveRoom(guest, squad);
        await createRoom(guest, { maxSlots: 4, flags: 0x84000000 });
        const inLobby = await joinRoom(guest, lobby);
        expect(inLobby.details.members.map((m) => m.npid)).toEqual([host.npid, guest.npid]);

        const left = await roomEvent(host);
        expectEvent(left, { roomId: num(squad), event: Event.MemberLeft });
        expect(left.body.member.memberId).toBe(inSquad.memberId);
        const joined = await roomEvent(host);
        expectEvent(joined, { roomId: num(lobby), event: Event.MemberJoined });
        expect(joined.body.member).toMatchObject({ npid: guest.npid, memberId: inLobby.memberId });
        expectEvent(await roomEvent(third), { roomId: num(squad), event: Event.MemberLeft });
        await expectQuiet(third);
        await expectQuiet(guest);
        closeAll(host, third, guest);
    });

    it("gives a guest that comes back a new member id and counts the join that did not hold", async () => {
        const { host, guest, lobby } = await evening();
        const before = await today();

        const first = await joinRoom(guest, lobby);
        expectEvent(await roomEvent(host), { roomId: num(lobby), event: Event.MemberJoined });
        await leaveRoom(guest, lobby);
        expectEvent(await roomEvent(host), { roomId: num(lobby), event: Event.MemberLeft });

        const second = await joinRoom(guest, lobby);
        expect(second.memberId).not.toBe(first.memberId);
        const back = await roomEvent(host);
        expectEvent(back, { roomId: num(lobby), event: Event.MemberJoined });
        expect(back.body.member.memberId).toBe(second.memberId);
        await expectQuiet(host);

        const after = await today();
        expect(after.joins - before.joins).toBe(2);
        expect(after.shortStays - before.shortStays).toBe(1);
        closeAll(host, guest);
    });

    it("does not count a host that leaves, a long stay or a room that ends", async () => {
        const { host, third, guest, squad, lobby } = await evening();
        await joinRoom(guest, lobby);
        await roomEvent(host);
        const before = await today();

        await leaveRoom(host, lobby);
        await inHub((hub) => hub.matching.joins.left(15));
        await inHub((hub) => hub.matching.joins.left(3600));
        await leaveRoom(host, squad);
        await leaveRoom(third, squad);

        expect((await today()).shortStays).toBe(before.shortStays);
        expect(Object.keys(await today()).sort()).toEqual(["day", "joins", "shortStays"]);
        closeAll(host, third, guest);
    });

    it("counts a guest whose connection drops right after joining", async () => {
        const { host, guest, lobby } = await evening();
        await joinRoom(guest, lobby);
        await roomEvent(host);
        const before = await today();

        guest.close();
        expectEvent(await roomEvent(host), { roomId: num(lobby), event: Event.MemberLeft });

        expect((await today()).shortStays - before.shortStays).toBe(1);
        closeAll(host);
    });
});
