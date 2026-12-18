// Switches an operator turns on and off while the server runs, such as a double-experience
// weekend. They live in the Hub's storage and apply to every player from the next request on:
// no deploy, and nothing a client can set.

// Flag name -> the player stat whose gains it doubles.
export const BOOSTS = Object.freeze({ doubleXp: "XP", doubleCoins: "Coins" });
export const FLAG_NAMES = Object.freeze(Object.keys(BOOSTS));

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

    // Stat name -> what its gains are multiplied by, for the flags that are on.
    boosts() {
        const flags = this.all();
        return Object.fromEntries(FLAG_NAMES.filter((name) => flags[name]).map((name) => [BOOSTS[name], 2]));
    }
}
