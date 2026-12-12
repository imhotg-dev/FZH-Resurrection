import { unixSeconds } from "./clock.js";
import { RoomFlag } from "./matching/room.js";
import { RETENTION_DAYS, statsDays } from "./sessionlog.js";

// One row per matchmaking room when it ends, kept RETENTION_DAYS. Times are Unix seconds;
// created and seconds are NULL for a room stored before rooms kept their creation time, and its
// joined and peak count only the members it had from then on.

const DAY = 86400;
const PRUNE_INTERVAL = 3600;

const SCHEMA = [
    `CREATE TABLE IF NOT EXISTS match_log(
        room_id   INTEGER NOT NULL,
        created   INTEGER,
        ended     INTEGER NOT NULL,
        seconds   INTEGER,
        world_id  INTEGER NOT NULL,
        lobby_id  INTEGER NOT NULL,
        max_slots INTEGER NOT NULL,
        flags     INTEGER NOT NULL,
        hidden    INTEGER NOT NULL,
        password  INTEGER NOT NULL,
        joined    INTEGER NOT NULL,
        peak      INTEGER NOT NULL,
        reason    TEXT    NOT NULL)`,
    "CREATE INDEX IF NOT EXISTS match_log_ended ON match_log(ended)",
];

const minutes = (seconds) => Math.round(seconds / 6) / 10;

export class MatchLog {
    constructor(storage) {
        this.sql = storage.sql;
        for (const s of SCHEMA) this.sql.exec(s);
        this.prunedAt = 0;
    }

    record(room, reason, now = unixSeconds()) {
        if (now - this.prunedAt >= PRUNE_INTERVAL) {
            this.sql.exec("DELETE FROM match_log WHERE ended < ?", now - RETENTION_DAYS * DAY);
            this.prunedAt = now;
        }
        const created = typeof room.created === "number" ? room.created : null;
        this.sql.exec(
            `INSERT INTO match_log(room_id, created, ended, seconds, world_id, lobby_id, max_slots, flags, hidden,
                                   password, joined, peak, reason)
             VALUES(?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
            room.roomId,
            created,
            now,
            created === null ? null : Math.max(0, now - created),
            room.worldId,
            room.lobbyId,
            room.maxSlot,
            room.createdFlags,
            room.createdFlags & RoomFlag.Hidden ? 1 : 0,
            room.passwdSlotMask !== 0n ? 1 : 0,
            room.joinedUsers.size,
            room.peak,
            reason,
        );
    }

    // Per UTC day of the room's end, newest first, every day of the range listed. `met` counts
    // the rooms that ever held two players at once.
    stats(days, now = unixSeconds()) {
        const n = statsDays(days);
        const today = Math.floor(now / DAY);
        const rows = this.sql
            .exec(
                `SELECT ended / ${DAY} AS day, COUNT(*) AS rooms, SUM(peak >= 2) AS met, SUM(hidden) AS hidden,
                        MAX(peak) AS peak, SUM(seconds) AS total, MAX(seconds) AS longest
                 FROM match_log WHERE ended >= ? GROUP BY day`,
                (today - n + 1) * DAY,
            )
            .toArray();
        const byDay = new Map(rows.map((r) => [r.day, r]));
        return Array.from({ length: n }, (_, i) => {
            const r = byDay.get(today - i);
            return {
                day: new Date((today - i) * DAY * 1000).toISOString().slice(0, 10),
                rooms: r?.rooms ?? 0,
                roomsMet: r?.met ?? 0,
                hiddenRooms: r?.hidden ?? 0,
                peakPlayers: r?.peak ?? 0,
                totalMinutes: minutes(r?.total ?? 0),
                longestMinutes: minutes(r?.longest ?? 0),
            };
        });
    }
}
