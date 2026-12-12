import { evictDurableObject, runInDurableObject } from "cloudflare:test";
import { exports } from "cloudflare:workers";
import { describe, expect, it } from "vitest";
import { Command } from "../src/protocol.js";
import { hubStub, shadnet } from "./client.js";
import { ok, sql, waitOffline } from "./helpers.js";
import { http } from "./http-helpers.js";
import { HIDDEN, createRoom, joinRoom, leaveRoom, newTitle, num, player, roomEvent } from "./matching-helpers.js";

const DAY = 86400;
const now = () => Math.floor(Date.now() / 1000);
const stats = (days) => exports.Status.matchStats(days);

async function waitRow(roomId) {
    for (let i = 0; i < 100; i++) {
        const rows = await sql("SELECT * FROM match_log WHERE room_id=?", roomId);
        if (rows.length > 0) {
            expect(rows).toHaveLength(1);
            return rows[0];
        }
        await new Promise((r) => setTimeout(r, 20));
    }
    throw new Error(`no match_log row for room ${roomId}`);
}

const insert = (ended, seconds, { peak = 1, hidden = 0, roomId = 0 } = {}) =>
    sql(
        `INSERT INTO match_log(room_id, created, ended, seconds, world_id, lobby_id, max_slots, flags, hidden, password,
                               joined, peak, reason)
         VALUES(?, ?, ?, ?, 1, 0, 4, ?, ?, 0, ?, ?, 'leave')`,
        roomId,
        seconds === null ? null : ended - seconds,
        ended,
        seconds,
        hidden ? HIDDEN : 0,
        hidden,
        peak,
        peak,
    );

describe("match log", () => {
    it("writes one row when a solo room is left, with its creation time kept across an eviction", async () => {
        const before = now();
        const a = await player(newTitle());
        const roomId = num((await createRoom(a, { maxSlots: 4, worldId: 3, lobbyId: 2, flags: 0x8 })).roomId);
        const created = await runInDurableObject(hubStub(), (hub) => {
            hub.matching.load();
            const room = hub.matching.rooms.get(roomId);
            room.created -= 125;
            hub.matching.save(room);
            return room.created;
        });
        expect(created + 125).toBeGreaterThanOrEqual(before);
        expect(created + 125).toBeLessThanOrEqual(now());

        await evictDurableObject(hubStub());
        await leaveRoom(a, roomId);
        const row = await waitRow(roomId);
        expect(row).toMatchObject({
            created,
            world_id: 3,
            lobby_id: 2,
            max_slots: 4,
            flags: 0x8,
            hidden: 0,
            password: 0,
            joined: 1,
            peak: 1,
            reason: "leave",
        });
        expect(row.seconds).toBe(row.ended - row.created);
        expect(row.seconds).toBeGreaterThanOrEqual(125);
        expect(row.seconds).toBeLessThan(135);
        expect(Object.keys(row)).not.toContain("npid");
        a.close();
    });

    it("counts distinct players and the most present at once, and logs a disconnect", async () => {
        const title = newTitle();
        const a = await player(title);
        const b = await player(title);
        const roomId = num((await createRoom(a, { maxSlots: 4 })).roomId);
        for (let i = 0; i < 2; i++) {
            await joinRoom(b, roomId);
            await roomEvent(a);
            await leaveRoom(b, roomId);
            await roomEvent(a);
        }
        expect(await sql("SELECT * FROM match_log WHERE room_id=?", roomId)).toEqual([]);
        a.close();
        expect(await waitRow(roomId)).toMatchObject({ joined: 2, peak: 2, reason: "disconnect" });
        b.close();
    });

    it("marks hidden and password-protected rooms from how they were created", async () => {
        const a = await player(newTitle());
        const rep = await createRoom(a, { maxSlots: 2, flags: HIDDEN | 0x2, hasPasswdSlotMask: true, passwdSlotMask: 0b10 });
        const roomId = num(rep.roomId);
        await leaveRoom(a, roomId);
        expect(await waitRow(roomId)).toMatchObject({ flags: HIDDEN | 0x2, hidden: 1, password: 1, max_slots: 2, peak: 1 });
        a.close();
    });

    it("logs a room whose members were gone when the rooms were next read", async () => {
        const a = await player(newTitle());
        const roomId = num((await createRoom(a)).roomId);
        // As after a restart: the session keeps no trace of the room, so no cleanup runs.
        await ok(a, Command.ContextStop, shadnet.ContextStopRequest, {});
        a.close();
        await waitOffline(a.npid);
        await evictDurableObject(hubStub());
        await runInDurableObject(hubStub(), (hub) => hub.matching.load());
        expect(await waitRow(roomId)).toMatchObject({ joined: 1, peak: 1, reason: "stale" });
    });

    it("logs a room stored before the log existed without a duration", async () => {
        const title = newTitle();
        const a = await player(title);
        const b = await player(title);
        const roomId = num((await createRoom(a, { maxSlots: 4, flags: 0x4 })).roomId);
        await joinRoom(b, roomId);
        await roomEvent(a);
        await runInDurableObject(hubStub(), (hub) => {
            const d = JSON.parse(hub.ctx.storage.sql.exec("SELECT data FROM matching_room WHERE room_id=?", roomId).one().data);
            for (const field of ["created", "createdFlags", "joinedUsers", "peak"]) delete d[field];
            hub.ctx.storage.sql.exec("UPDATE matching_room SET data=? WHERE room_id=?", JSON.stringify(d), roomId);
        });
        await evictDurableObject(hubStub());
        await leaveRoom(b, roomId);
        await roomEvent(a);
        await leaveRoom(a, roomId);
        expect(await waitRow(roomId)).toMatchObject({
            created: null,
            seconds: null,
            flags: 0x4,
            hidden: 0,
            joined: 2,
            peak: 2,
            reason: "leave",
        });
        a.close();
        b.close();
    });

    it("still removes the room when the log cannot be written", async () => {
        const a = await player(newTitle());
        const roomId = num((await createRoom(a)).roomId);
        await runInDurableObject(hubStub(), (hub) => {
            hub.matching.log.record = () => {
                throw new Error("disk full");
            };
        });
        await leaveRoom(a, roomId);
        await runInDurableObject(hubStub(), (hub) => {
            delete hub.matching.log.record;
        });
        expect(await sql("SELECT 1 FROM matching_room WHERE room_id=?", roomId)).toEqual([]);
        expect(await sql("SELECT 1 FROM match_log WHERE room_id=?", roomId)).toEqual([]);
        a.close();
    });

    it("drops rows older than 90 days, at most once an hour", async () => {
        const t = now();
        const ghost = 900000001;
        await insert(t - 91 * DAY, 60, { roomId: ghost });
        await insert(t - 89 * DAY, 60, { roomId: ghost });
        await runInDurableObject(hubStub(), (hub) => {
            hub.matching.log.prunedAt = 0;
        });
        const ghostRows = () => sql("SELECT ended FROM match_log WHERE room_id=? ORDER BY ended", ghost);
        const endRoom = async () => {
            const c = await player(newTitle());
            const roomId = num((await createRoom(c)).roomId);
            await leaveRoom(c, roomId);
            await waitRow(roomId);
            c.close();
        };
        await endRoom();
        expect((await ghostRows()).map((r) => r.ended)).toEqual([t - 89 * DAY]);

        await insert(t - 95 * DAY, 60, { roomId: ghost });
        await endRoom();
        expect(await ghostRows()).toHaveLength(2);
    });

    it("sums rooms per UTC day of their end, newest first", async () => {
        await sql("DELETE FROM match_log");
        const today = Math.floor(now() / DAY);
        const at = (daysAgo, second) => (today - daysAgo) * DAY + second;
        await insert(at(1, 40000), 600, { peak: 1 });
        await insert(at(1, 50000), 1200, { peak: 3, hidden: 1 });
        await insert(at(1, 86399), 300, { peak: 2 });
        await insert(at(1, 86000), null, { peak: 2 });
        await insert(at(3, 0), 90);
        await insert(at(7, 100), 6000, { peak: 4 });

        const week = await stats(7);
        expect(week.map((d) => d.day)).toEqual(
            Array.from({ length: 7 }, (_, i) => new Date((today - i) * DAY * 1000).toISOString().slice(0, 10)),
        );
        const empty = { rooms: 0, roomsMet: 0, hiddenRooms: 0, peakPlayers: 0, totalMinutes: 0, longestMinutes: 0 };
        expect(week[0]).toEqual({ day: week[0].day, ...empty });
        expect(week[1]).toEqual({
            day: week[1].day,
            rooms: 4,
            roomsMet: 3,
            hiddenRooms: 1,
            peakPlayers: 3,
            totalMinutes: 35,
            longestMinutes: 20,
        });
        expect(week[2]).toEqual({ day: week[2].day, ...empty });
        expect(week[3]).toMatchObject({ rooms: 1, roomsMet: 0, hiddenRooms: 0, peakPlayers: 1, totalMinutes: 1.5, longestMinutes: 1.5 });
        expect(week.slice(4).every((d) => d.rooms === 0)).toBe(true);
        expect(await stats()).toEqual(week);

        const eight = await stats(8);
        expect(eight[7]).toMatchObject({ rooms: 1, roomsMet: 1, peakPlayers: 4, totalMinutes: 100, longestMinutes: 100 });
    });

    it("caps the number of days to 1..90", async () => {
        expect(await stats(500)).toHaveLength(90);
        expect(await stats(0)).toHaveLength(1);
        expect(await stats("x")).toHaveLength(7);
        expect(Object.keys((await stats(1))[0]).sort()).toEqual(
            ["day", "hiddenRooms", "longestMinutes", "peakPlayers", "rooms", "roomsMet", "totalMinutes"],
        );
    });

    it("is not answered over HTTP", async () => {
        for (const [path, sibling] of [
            ["/status/v1/matchStats", "/status/v1/no-such-thing"],
            ["/status/matchStats", "/status/no-such-thing"],
            ["/matchStats", "/no-such-thing"],
            ["/match_log", "/no-such-thing"],
        ]) {
            const [r, unknown] = [await http("GET", path), await http("GET", sibling)];
            expect([r.status, r.text], path).toEqual([unknown.status, unknown.text]);
            expect(r.text).not.toContain("roomsMet");
        }
    });
});
