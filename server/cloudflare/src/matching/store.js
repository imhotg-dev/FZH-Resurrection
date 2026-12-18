import { unixSeconds } from "../clock.js";
import { JoinLog } from "../joinlog.js";
import { MatchLog } from "../matchlog.js";
import { onlineSockets } from "../session.js";
import { b64, deserializeRoom, removeLeaver, serializeRoom, unb64 } from "./room.js";

// shadNet keeps rooms in memory; here they live in SQLite so they outlive the object's eviction.
// One row per room holds the whole room, members included, so a change costs one row written.
// Rows are cached once read: every change goes through this object, which is the only writer.
const SCHEMA = [
    `CREATE TABLE IF NOT EXISTS matching_key(
        key_id INTEGER PRIMARY KEY,
        key    TEXT NOT NULL UNIQUE)`,
    `CREATE TABLE IF NOT EXISTS matching_room(
        room_id  INTEGER PRIMARY KEY AUTOINCREMENT,
        key_id   INTEGER NOT NULL,
        world_id INTEGER NOT NULL,
        lobby_id INTEGER NOT NULL,
        data     TEXT NOT NULL)`,
    // worldRooms keeps an entry for every world that ever had a room; GetWorldInfoList lists them.
    `CREATE TABLE IF NOT EXISTS matching_world(
        seq      INTEGER PRIMARY KEY,
        key_id   INTEGER NOT NULL,
        world_id INTEGER NOT NULL,
        UNIQUE(key_id, world_id))`,
    `CREATE TABLE IF NOT EXISTS matching_user_info(
        key_id INTEGER NOT NULL,
        npid   TEXT NOT NULL,
        attrs  TEXT NOT NULL,
        PRIMARY KEY(key_id, npid)) WITHOUT ROWID`,
];

export class MatchingStore {
    constructor(ctx) {
        this.ctx = ctx;
        this.sql = ctx.storage.sql;
        for (const s of SCHEMA) this.sql.exec(s);
        this.rooms = null;
        this.keyIds = new Map();
        this.log = new MatchLog(ctx.storage);
        this.joins = new JoinLog(ctx.storage);
    }

    // A failure to count never stops a join or a leave.
    countJoin() {
        try {
            this.joins.joined();
        } catch (e) {
            console.error("join log failed:", e);
        }
    }

    countLeave(staySeconds) {
        try {
            this.joins.left(staySeconds);
        } catch (e) {
            console.error("join log failed:", e);
        }
    }

    // Reads every room once per wake. A member whose user has no signed-in socket can only be
    // left over from a restart that dropped the sockets without close events, or from a session
    // that ended with its context stopped; it is removed without notifications, as a shadNet
    // restart would. `stillOnline` names a user whose socket is closing right now.
    load(stillOnline = null) {
        if (this.rooms) return;
        this.rooms = new Map();
        const online = new Set(onlineSockets(this.ctx).keys());
        if (stillOnline !== null) online.add(stillOnline);
        for (const row of this.sql.exec("SELECT room_id, key_id, world_id, lobby_id, data FROM matching_room ORDER BY room_id").toArray()) {
            const room = deserializeRoom(
                { roomId: row.room_id, keyId: row.key_id, worldId: row.world_id, lobbyId: row.lobby_id },
                row.data,
            );
            room.saved = row.data;
            this.rooms.set(room.roomId, room);
            let empty = false;
            for (const m of [...room.members.values()]) {
                if (!online.has(m.npid)) empty = removeLeaver(room, m.memberId).ended;
            }
            if (empty) this.remove(room, "stale");
            else this.save(room);
        }
    }

    keyId(key) {
        const cached = this.keyIds.get(key);
        if (cached !== undefined) return cached;
        const row =
            this.sql.exec("SELECT key_id FROM matching_key WHERE key=?", key).toArray()[0] ??
            this.sql.exec("INSERT INTO matching_key(key) VALUES(?) RETURNING key_id", key).one();
        this.keyIds.set(key, row.key_id);
        return row.key_id;
    }

    keyName(keyId) {
        return this.sql.exec("SELECT key FROM matching_key WHERE key_id=?", keyId).one().key;
    }

    // The room `roomId` (a BigInt or Number) of matching key `keyId`, or null.
    get(keyId, roomId) {
        this.load();
        const id = Number(roomId);
        if (!Number.isSafeInteger(id)) return null;
        const room = this.rooms.get(id);
        return room && room.keyId === keyId ? room : null;
    }

    // Rooms of `keyId` in creation order, as shadNet's world and lobby indexes list them.
    list(keyId) {
        this.load();
        return [...this.rooms.values()].filter((r) => r.keyId === keyId);
    }

    create(room) {
        this.load();
        room.created = unixSeconds();
        const data = serializeRoom(room);
        room.roomId = this.sql
            .exec(
                "INSERT INTO matching_room(key_id, world_id, lobby_id, data) VALUES(?, ?, ?, ?) RETURNING room_id",
                room.keyId,
                room.worldId,
                room.lobbyId,
                data,
            )
            .one().room_id;
        room.saved = data;
        this.rooms.set(room.roomId, room);
        if (room.worldId !== 0) {
            const seen = this.sql.exec("SELECT 1 FROM matching_world WHERE key_id=? AND world_id=?", room.keyId, room.worldId);
            if (seen.toArray().length === 0) {
                this.sql.exec("INSERT INTO matching_world(key_id, world_id) VALUES(?, ?)", room.keyId, room.worldId);
            }
        }
    }

    // Writes the room only when it changed.
    save(room) {
        const data = serializeRoom(room);
        if (data === room.saved) return;
        this.sql.exec("UPDATE matching_room SET data=? WHERE room_id=?", data, room.roomId);
        room.saved = data;
    }

    // Every room ends here. A failure to log never keeps a room alive.
    remove(room, reason) {
        this.sql.exec("DELETE FROM matching_room WHERE room_id=?", room.roomId);
        this.rooms.delete(room.roomId);
        try {
            this.log.record(room, reason);
        } catch (e) {
            console.error("match log failed:", e);
        }
    }

    // World ids that ever had a room under `keyId`, first seen first.
    seenWorlds(keyId) {
        return this.sql
            .exec("SELECT world_id FROM matching_world WHERE key_id=? ORDER BY seq", keyId)
            .toArray()
            .map((r) => r.world_id);
    }

    getUserInfo(keyId, npid) {
        const row = this.sql.exec("SELECT attrs FROM matching_user_info WHERE key_id=? AND npid=?", keyId, npid).toArray()[0];
        if (!row) return null;
        return JSON.parse(row.attrs).map(({ attrId, data }) => ({ attrId, data: unb64(data) }));
    }

    setUserInfo(keyId, npid, attrs) {
        const json = JSON.stringify(
            attrs.map(({ attrId, data }) => ({ attrId, data: b64(data) })),
        );
        const row = this.sql.exec("SELECT attrs FROM matching_user_info WHERE key_id=? AND npid=?", keyId, npid).toArray()[0];
        if (row?.attrs === json) return;
        this.sql.exec(
            "INSERT INTO matching_user_info(key_id, npid, attrs) VALUES(?, ?, ?) ON CONFLICT(key_id, npid) DO UPDATE SET attrs=excluded.attrs",
            keyId,
            npid,
            json,
        );
    }
}
