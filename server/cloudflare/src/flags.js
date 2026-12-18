// Switches an operator turns on and off while the server runs, such as a double-experience
// weekend. They live in the Hub's storage and apply to every player from the next request on:
// no deploy, and nothing a client can set.

export const FLAG_NAMES = Object.freeze(["doubleXp", "doubleCoins"]);

// doubleCoins: the server doubles the Coins a player gains. The game has no coin multiplier it
// can be told about (its "currency boost" entitlement FWCC01 is a one-off gift of 1,000,000 coins
// instead), so the game shows the normal amount.
const SERVER_BOOSTS = Object.freeze({ doubleCoins: "Coins" });

// doubleXp: the game doubles experience itself, with the on-screen multiplier, when it owns the
// double-XP entitlement FWXP01 with an inactive_date still ahead (FWPlayerState.XPMultiplier
// becomes 2). The entitlement list hands it to every player while the flag is on, and the server
// leaves XP alone so that it is not doubled twice. The game reads the list at login and again at
// each lobby, and checks inactive_date every 30 seconds, so this one is set a little ahead of now:
// a player who misses that the flag went off keeps the bonus for this long at most.
export const DOUBLE_XP_ENTITLEMENT = "FWXP01";
export const DOUBLE_XP_LEASE_SECONDS = 2 * 60 * 60;

const SCHEMA = `CREATE TABLE IF NOT EXISTS feature_flag(
    name  TEXT PRIMARY KEY,
    value INTEGER NOT NULL) WITHOUT ROWID`;

export class FlagStore {
    constructor(storage) {
        this.sql = storage.sql;
        this.sql.exec(SCHEMA);
        this.cached = null;
    }

    // Every flag, false unless it was turned on.
    all() {
        if (this.cached === null) {
            const on = new Set(this.sql.exec("SELECT name FROM feature_flag WHERE value <> 0").toArray().map((r) => r.name));
            this.cached = Object.freeze(Object.fromEntries(FLAG_NAMES.map((name) => [name, on.has(name)])));
        }
        return this.cached;
    }

    set(name, on) {
        if (!FLAG_NAMES.includes(name)) throw new Error(`unknown flag ${name}`);
        this.sql.exec("INSERT INTO feature_flag(name, value) VALUES(?, ?) ON CONFLICT(name) DO UPDATE SET value=excluded.value", name, on ? 1 : 0);
        this.cached = null;
    }

    // Stat name -> what the server multiplies its gains by, for the flags that are on.
    boosts() {
        const flags = this.all();
        return Object.fromEntries(Object.entries(SERVER_BOOSTS).filter(([name]) => flags[name]).map(([, stat]) => [stat, 2]));
    }

    // Entitlement rows every player owns because of a flag, shaped like the entitlement table's.
    grantedEntitlements(now) {
        if (!this.all().doubleXp) return [];
        return [
            {
                title_id: "",
                label: DOUBLE_XP_ENTITLEMENT,
                entitlement_type: "service",
                active_date: 0,
                inactive_date: now + DOUBLE_XP_LEASE_SECONDS,
                is_consumable: 0,
                use_count: 0,
                use_limit: 0,
            },
        ];
    }
}
