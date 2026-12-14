import { fromBlob, toBlob } from "../../blobparts.js";
import { paidContent } from "./catalogue.js";

// What backend.py keeps in files: backend-auth.json (accounts, play grants, game sessions),
// backend-data.json (players, purchases, game stats) and avatars/. Times are Unix seconds.

const MAX_GAME_STATS = 1000;

const SCHEMA = [
    `CREATE TABLE IF NOT EXISTS backend_account(
        online_id_lower TEXT NOT NULL PRIMARY KEY,
        online_id       TEXT NOT NULL,
        created_at      TEXT NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS backend_grant(
        account_id TEXT NOT NULL,
        ip         TEXT NOT NULL,
        online_id  TEXT NOT NULL,
        expires    REAL NOT NULL,
        PRIMARY KEY(account_id, ip))`,
    `CREATE TABLE IF NOT EXISTS backend_session(
        player_stats_id TEXT NOT NULL PRIMARY KEY,
        account_id      TEXT NOT NULL,
        ip              TEXT NOT NULL,
        expires         REAL NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS backend_player(
        unique_net_id TEXT NOT NULL PRIMARY KEY,
        object_id     TEXT NOT NULL UNIQUE,
        data          TEXT NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS backend_purchase(
        object_id  TEXT NOT NULL,
        product_id TEXT NOT NULL)`,
    "CREATE INDEX IF NOT EXISTS backend_purchase_object ON backend_purchase(object_id)",
    `CREATE TABLE IF NOT EXISTS backend_game_stat(
        id   INTEGER PRIMARY KEY AUTOINCREMENT,
        data TEXT NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS backend_avatar(
        online_id_lower TEXT    NOT NULL PRIMARY KEY,
        data            BLOB    NOT NULL,
        updated_at      INTEGER NOT NULL)`,
    `CREATE TABLE IF NOT EXISTS backend_squad_session(
        net_id     TEXT NOT NULL PRIMARY KEY,
        session_id TEXT NOT NULL,
        expires    REAL NOT NULL)`,
    "CREATE INDEX IF NOT EXISTS account_token ON account(token)",
];

// entitlements.sql: the paid content the game files can load belongs to every account. The labels
// come from the catalogue and sit in a table; labels a newer catalogue adds reach the accounts
// already there at the next start.
const PAID_CONTENT_TABLE = "CREATE TABLE IF NOT EXISTS fzh_paid_content(label TEXT NOT NULL PRIMARY KEY)";
const PAID_CONTENT_TRIGGER = `CREATE TRIGGER fzh_paid_content AFTER INSERT ON account
BEGIN
    INSERT OR IGNORE INTO entitlement (user_id, title_id, label, active_date, granted_by, granted_at)
    SELECT NEW.user_id, '', label, 0, 'fzh', CAST(strftime('%s', 'now') AS INTEGER) FROM fzh_paid_content;
END`;
const PAID_CONTENT_BACKFILL = `INSERT OR IGNORE INTO entitlement (user_id, title_id, label, active_date, granted_by, granted_at)
    SELECT account.user_id, '', paid.label, 0, 'fzh', CAST(strftime('%s', 'now') AS INTEGER) FROM account, fzh_paid_content AS paid`;

export const nowIso = (ms = Date.now()) => new Date(ms).toISOString().slice(0, 19) + ".000Z";
const unixNow = () => Date.now() / 1000;

export class BackendStore {
    constructor(storage, clock = unixNow) {
        this.storage = storage;
        this.sql = storage.sql;
        this.clock = clock;
        for (const s of SCHEMA) this.sql.exec(s);
        const hasTrigger = this.sql.exec("SELECT 1 FROM sqlite_master WHERE type='trigger' AND name='fzh_paid_content'").toArray().length > 0;
        this.sql.exec(PAID_CONTENT_TABLE);
        const known = new Set(this.sql.exec("SELECT label FROM fzh_paid_content").toArray().map((r) => r.label));
        const added = paidContent.filter((label) => !known.has(label));
        if (!hasTrigger || added.length > 0) {
            storage.transactionSync(() => {
                for (const label of added) this.sql.exec("INSERT OR IGNORE INTO fzh_paid_content(label) VALUES(?)", label);
                if (!hasTrigger) this.sql.exec(PAID_CONTENT_TRIGGER);
                this.sql.exec(PAID_CONTENT_BACKFILL);
            });
        }
    }

    transaction(fn) {
        return this.storage.transactionSync(fn);
    }

    account(onlineId) {
        const row = this.sql.exec("SELECT online_id, created_at FROM backend_account WHERE online_id_lower=?", onlineId.toLowerCase()).toArray()[0];
        return row ? { onlineId: row.online_id, createdAt: row.created_at } : null;
    }

    addAccount(onlineId) {
        this.sql.exec(
            "INSERT OR REPLACE INTO backend_account(online_id_lower, online_id, created_at) VALUES(?, ?, ?)",
            onlineId.toLowerCase(),
            onlineId,
            nowIso(),
        );
    }

    grant(accountId, onlineId, ip, seconds) {
        const now = this.clock();
        this.transaction(() => {
            this.sql.exec("DELETE FROM backend_grant WHERE expires <= ?", now);
            this.sql.exec(
                "INSERT OR REPLACE INTO backend_grant(account_id, ip, online_id, expires) VALUES(?, ?, ?, ?)",
                accountId,
                ip,
                onlineId,
                now + seconds,
            );
        });
    }

    // The Online ID of an unexpired grant for this account from this address, or null.
    granted(accountId, ip) {
        const row = this.sql
            .exec("SELECT online_id FROM backend_grant WHERE account_id=? AND ip=? AND expires > ?", accountId, ip, this.clock())
            .toArray()[0];
        return row ? row.online_id : null;
    }

    openSession(playerStatsId, accountId, ip, seconds) {
        const now = this.clock();
        this.transaction(() => {
            this.sql.exec("DELETE FROM backend_session WHERE expires <= ?", now);
            this.sql.exec(
                "INSERT OR REPLACE INTO backend_session(player_stats_id, account_id, ip, expires) VALUES(?, ?, ?, ?)",
                playerStatsId,
                accountId,
                ip,
                now + seconds,
            );
        });
    }

    // Whether the player has an unexpired session, from this address when ip is given.
    session(playerStatsId, ip = null) {
        const row = this.sql
            .exec("SELECT ip FROM backend_session WHERE player_stats_id=? AND expires > ?", playerStatsId, this.clock())
            .toArray()[0];
        return Boolean(row) && (ip === null || row.ip === ip);
    }

    anySessionFrom(ip) {
        return this.sql.exec("SELECT 1 FROM backend_session WHERE ip=? AND expires > ? LIMIT 1", ip, this.clock()).toArray().length > 0;
    }

    player(uniqueNetId) {
        const row = this.sql.exec("SELECT data FROM backend_player WHERE unique_net_id=?", uniqueNetId).toArray()[0];
        return row ? JSON.parse(row.data) : null;
    }

    playerByObjectId(objectId) {
        const row = this.sql.exec("SELECT data FROM backend_player WHERE object_id=?", objectId).toArray()[0];
        return row ? JSON.parse(row.data) : null;
    }

    savePlayer(p) {
        this.sql.exec(
            "INSERT INTO backend_player(unique_net_id, object_id, data) VALUES(?, ?, ?) ON CONFLICT(unique_net_id) DO UPDATE SET data=excluded.data",
            p.uniqueNetId,
            p.objectId,
            JSON.stringify(p),
        );
    }

    objectIdTaken(objectId) {
        return this.sql.exec("SELECT 1 FROM backend_player WHERE object_id=?", objectId).toArray().length > 0;
    }

    purchases(objectId) {
        return this.sql
            .exec("SELECT product_id FROM backend_purchase WHERE object_id=? ORDER BY rowid", objectId)
            .toArray()
            .map((r) => r.product_id);
    }

    addPurchase(objectId, productId) {
        this.sql.exec("INSERT INTO backend_purchase(object_id, product_id) VALUES(?, ?)", objectId, productId);
    }

    purchaseCount(objectId) {
        return this.sql.exec("SELECT COUNT(*) AS n FROM backend_purchase WHERE object_id=?", objectId).one().n;
    }

    // The account's row and avatar; whether the account was there.
    deleteAccount(onlineId) {
        const lower = onlineId.toLowerCase();
        this.sql.exec("DELETE FROM backend_avatar WHERE online_id_lower=?", lower);
        return this.sql.exec("DELETE FROM backend_account WHERE online_id_lower=?", lower).rowsWritten > 0;
    }

    // The player of a shadNet account (its uniqueNetId is the account's id), its purchases, play
    // grants and game sessions.
    deletePlayer(accountId) {
        const row = this.sql.exec("SELECT object_id FROM backend_player WHERE unique_net_id=?", accountId).toArray()[0];
        let purchases = 0;
        if (row) {
            purchases = this.sql.exec("DELETE FROM backend_purchase WHERE object_id=?", row.object_id).rowsWritten;
            this.sql.exec("DELETE FROM backend_player WHERE unique_net_id=?", accountId);
        }
        this.sql.exec("DELETE FROM backend_grant WHERE account_id=?", accountId);
        this.sql.exec("DELETE FROM backend_session WHERE account_id=?", accountId);
        this.sql.exec("DELETE FROM backend_squad_session WHERE net_id=?", accountId);
        return { player: Boolean(row), purchases };
    }

    // The online session a squad leader last published; an empty id withdraws it.
    setSquadSession(netId, sessionId, seconds) {
        const now = this.clock();
        this.transaction(() => {
            this.sql.exec("DELETE FROM backend_squad_session WHERE expires <= ? OR net_id=?", now, netId);
            if (sessionId !== "") {
                this.sql.exec("INSERT INTO backend_squad_session(net_id, session_id, expires) VALUES(?, ?, ?)", netId, sessionId, now + seconds);
            }
        });
    }

    squadSession(netId) {
        const row = this.sql
            .exec("SELECT session_id FROM backend_squad_session WHERE net_id=? AND expires > ?", netId, this.clock())
            .toArray()[0];
        return row ? row.session_id : "";
    }

    addGameStat(entry) {
        const id = this.sql.exec("INSERT INTO backend_game_stat(data) VALUES(?) RETURNING id", JSON.stringify(entry)).one().id;
        this.sql.exec("DELETE FROM backend_game_stat WHERE id <= ?", id - MAX_GAME_STATS);
    }

    avatar(onlineId) {
        const row = this.sql.exec("SELECT data FROM backend_avatar WHERE online_id_lower=?", onlineId.toLowerCase()).toArray()[0];
        return row ? fromBlob(row.data) : null;
    }

    storeAvatar(onlineId, bytes) {
        this.sql.exec(
            "INSERT OR REPLACE INTO backend_avatar(online_id_lower, data, updated_at) VALUES(?, ?, ?)",
            onlineId.toLowerCase(),
            toBlob(bytes),
            Math.trunc(this.clock()),
        );
    }
}
