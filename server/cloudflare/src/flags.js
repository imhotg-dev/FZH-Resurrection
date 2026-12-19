// Settings an operator changes while the server runs, such as a double-experience weekend. They
// live in the Hub's storage and apply to every player from the next request on: no deploy, and
// nothing a client can set. A switch is true or false; a rate is a number from 0 to 1.

export const FLAGS = Object.freeze({
    doubleXp: { kind: "switch", initial: false },
    doubleCoins: { kind: "switch", initial: false },
    privateRewards: { kind: "rate", initial: 1 },
});
export const FLAG_NAMES = Object.freeze(Object.keys(FLAGS));

export function validFlagValue(name, value) {
    const flag = FLAGS[name];
    if (flag?.kind === "switch") return typeof value === "boolean";
    if (flag?.kind === "rate") return typeof value === "number" && value >= 0 && value <= 1;
    return false;
}

// doubleCoins: the server doubles the Coins a player gains. The game has no coin multiplier it
// can be told about (its "currency boost" entitlement FWCC01 is a one-off gift of 1,000,000 coins
// instead), so the game shows the normal amount.
const SERVER_BOOSTS = Object.freeze({ doubleCoins: "Coins" });

// privateRewards: what the XP and Coins a host reports after a private match are worth, 1 = all
// of them. The game awards none there unless the mod pak turns on its bEnableStatsInAllModes, so
// a rate below 1 only limits what friends can farm away from public matches.
export const PRIVATE_REWARD_STATS = Object.freeze(["XP", "Coins"]);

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

    // Every flag, at its initial value unless the operator set it. A switch is stored as 0 or 1,
    // a rate as itself (the column's integer affinity keeps a fraction as it is).
    all() {
        if (this.cached === null) {
            const stored = new Map(this.sql.exec("SELECT name, value FROM feature_flag").toArray().map((r) => [r.name, r.value]));
            const valueOf = (name, flag) => {
                if (!stored.has(name)) return flag.initial;
                return flag.kind === "switch" ? stored.get(name) !== 0 : Number(stored.get(name));
            };
            this.cached = Object.freeze(Object.fromEntries(Object.entries(FLAGS).map(([name, flag]) => [name, valueOf(name, flag)])));
        }
        return this.cached;
    }

    set(name, value) {
        if (!validFlagValue(name, value)) throw new Error(`invalid value for flag ${name}`);
        const stored = FLAGS[name].kind === "switch" ? (value ? 1 : 0) : value;
        this.sql.exec("INSERT INTO feature_flag(name, value) VALUES(?, ?) ON CONFLICT(name) DO UPDATE SET value=excluded.value", name, stored);
        this.cached = null;
    }

    // Stat name -> what the server multiplies its gains by: the boosts that are on, and the
    // privateRewards rate when the host reports a private match.
    boosts(privateMatch = false) {
        const flags = this.all();
        const factors = Object.fromEntries(Object.entries(SERVER_BOOSTS).filter(([name]) => flags[name]).map(([, stat]) => [stat, 2]));
        if (privateMatch && flags.privateRewards !== 1) {
            for (const stat of PRIVATE_REWARD_STATS) factors[stat] = (factors[stat] ?? 1) * flags.privateRewards;
        }
        return factors;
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
