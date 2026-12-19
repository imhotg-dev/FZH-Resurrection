import { unixSeconds } from "./clock.js";
import { RETENTION_DAYS, statsDays } from "./sessionlog.js";

// Per UTC day: the joins of other players' rooms, and how many of them did not hold. A join did
// not hold when the member was gone again within SHORT_STAY_SECONDS while the room lived on,
// which is how a failed game connection to the host looks from here.

export const SHORT_STAY_SECONDS = 15;
const DAY = 86400;
const PRUNE_INTERVAL = 3600;

const SCHEMA = `CREATE TABLE IF NOT EXISTS join_log(
    day   INTEGER PRIMARY KEY,
    joins INTEGER NOT NULL,
    short INTEGER NOT NULL)`;

export class JoinLog {
    constructor(storage) {
        this.sql = storage.sql;
        this.sql.exec(SCHEMA);
        this.prunedAt = 0;
    }

    add(column, now) {
        const day = Math.floor(now / DAY);
        if (now - this.prunedAt >= PRUNE_INTERVAL) {
            this.sql.exec("DELETE FROM join_log WHERE day < ?", day - RETENTION_DAYS);
            this.prunedAt = now;
        }
        this.sql.exec(
            `INSERT INTO join_log(day, joins, short) VALUES(?, ?, ?)
             ON CONFLICT(day) DO UPDATE SET ${column} = ${column} + 1`,
            day,
            column === "joins" ? 1 : 0,
            column === "short" ? 1 : 0,
        );
    }

    joined(now = unixSeconds()) {
        this.add("joins", now);
    }

    // `staySeconds` is the time since the member joined the room it leaves.
    left(staySeconds, now = unixSeconds()) {
        if (staySeconds >= 0 && staySeconds < SHORT_STAY_SECONDS) this.add("short", now);
    }

    // Newest first, every day of the range listed.
    stats(days, now = unixSeconds()) {
        const n = statsDays(days);
        const today = Math.floor(now / DAY);
        const rows = this.sql.exec("SELECT day, joins, short FROM join_log WHERE day >= ?", today - n + 1).toArray();
        const byDay = new Map(rows.map((r) => [r.day, r]));
        return Array.from({ length: n }, (_, i) => {
            const r = byDay.get(today - i);
            return {
                day: new Date((today - i) * DAY * 1000).toISOString().slice(0, 10),
                joins: r?.joins ?? 0,
                shortStays: r?.short ?? 0,
            };
        });
    }
}
