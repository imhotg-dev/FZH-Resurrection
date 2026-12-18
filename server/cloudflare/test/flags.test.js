import { exports } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { uniqueName } from "./client.js";
import { closeAll, resetLimits } from "./helpers.js";
import { api, http, inHub, uniqueIp } from "./http-helpers.js";
import { player as account } from "./storage-helpers.js";

const KEY = "f".repeat(40);
const flags = (method, body, key = KEY) => http(method, "/admin/v1/flags", { body, headers: { Authorization: `Bearer ${key}` } });
const parse = (method, resource, body, ip) => http(method, `/parse/${resource}`, { body, ip });
const gain = (amount) => ({ __op: "Increment", amount });
const OFF = { doubleXp: false, doubleCoins: false };

// A player signed in to the game from `ip`, as its stats id.
async function player(ip) {
    const uid = uniqueName("f");
    const r = await parse("POST", "functions/login", { uniqueNetId: uid, nickname: uid }, ip);
    expect(r.status).toBe(200);
    return r.json.result.playerStatsId;
}
const stats = async (id, ip) => (await parse("GET", `classes/PlayerStats/${id}`, undefined, ip)).json.results[0];

beforeEach(async () => {
    await resetLimits();
    await inHub((hub) => {
        hub.env.IMPORT_KEY = KEY;
        hub.backendConfig.gameLogin = "open";
    });
});
afterEach(async () => {
    await inHub((hub) => {
        for (const name of Object.keys(hub.flags.all())) hub.flags.set(name, false);
        delete hub.env.IMPORT_KEY;
        hub.backendConfig.gameLogin = "grant";
    });
});

describe("feature flags", () => {
    it("are off until the operator turns them on, and only the operator can", async () => {
        expect((await flags("GET")).json).toEqual(OFF);
        expect(await exports.Status.featureFlags()).toEqual(OFF);
        expect((await flags("PUT", { doubleXp: true }, "x".repeat(40))).status).toBe(401);
        expect((await http("PUT", "/admin/v1/flags", { body: { doubleXp: true } })).status).toBe(401);
        expect((await flags("POST", { doubleXp: true })).status).toBe(405);
        for (const bad of [{}, { doubleXp: 1 }, { tripleXp: true }, [true]]) {
            expect((await flags("PUT", bad)).status, JSON.stringify(bad)).toBe(400);
        }
        expect((await flags("GET")).json).toEqual(OFF);

        expect((await flags("PUT", { doubleXp: true })).json).toEqual({ doubleXp: true, doubleCoins: false });
        expect(await exports.Status.featureFlags()).toEqual({ doubleXp: true, doubleCoins: false });
        await inHub((hub) => {
            delete hub.env.IMPORT_KEY;
        });
        expect((await flags("GET")).status).toBe(404);
    });

    it("double the Coins a player gains while doubleCoins is on, and nothing else", async () => {
        const home = uniqueIp();
        const a = await player(home);
        const put = (changes) => parse("PUT", `classes/PlayerStats/${a}`, changes, home);

        await put({ XP: gain(100), Coins: gain(50), Kills: gain(3) });
        expect(await stats(a, home)).toMatchObject({ XP: 100, Coins: 50, Kills: 3 });

        await flags("PUT", { doubleCoins: true });
        await put({ XP: gain(100), Coins: gain(50), Kills: gain(3) });
        expect(await stats(a, home)).toMatchObject({ XP: 200, Coins: 150, Kills: 6 });

        // A loss and a value that is set stay as sent.
        await put({ Coins: gain(-20), XP: { __op: "Set", amount: 5 } });
        expect(await stats(a, home)).toMatchObject({ XP: 5, Coins: 130 });

        await flags("PUT", { doubleCoins: false });
        await put({ Coins: gain(50) });
        expect(await stats(a, home)).toMatchObject({ Coins: 180 });
    });

    it("leave XP to the game, which doubles it itself while doubleXp is on", async () => {
        const home = uniqueIp();
        const a = await player(home);
        await flags("PUT", { doubleXp: true });
        await parse("PUT", `classes/PlayerStats/${a}`, { XP: gain(200) }, home);
        expect(await stats(a, home)).toMatchObject({ XP: 200 });
    });

    it("hand every player the double-XP entitlement while doubleXp is on", async () => {
        const a = await account();
        try {
            const list = async (query = "entitlement_type=service&size=1000") => (await api(a, "GET", `/v1/users/me/entitlements?${query}`)).json;
            const owns = async () => (await list()).entitlements.find((e) => e.id === "FWXP01");
            expect(await owns()).toBeUndefined();
            expect((await api(a, "GET", "/v1/users/me/entitlements/FWXP01")).status).toBe(404);

            await flags("PUT", { doubleXp: true });
            const now = Date.now() / 1000;
            const e = await owns();
            expect(e).toMatchObject({ id: "FWXP01", entitlement_type: "service", is_consumable: false });
            // The game ends the bonus once inactive_date is past: it must be there and ahead.
            const until = Date.parse(e.inactive_date) / 1000;
            expect(until).toBeGreaterThan(now + 3600);
            expect(until).toBeLessThan(now + 3 * 3600);
            expect((await list("id=FWXP01")).total_results).toBe(1);
            expect((await api(a, "GET", "/v1/users/me/entitlements/FWXP01?fields=active_flag")).json).toMatchObject({ id: "FWXP01", active_flag: true });
            expect((await api(a, "GET", "/v1/users/me/entitlements?entitlement_type=service&service_label=1")).json.entitlements).toEqual([]);
            expect((await api(a, "PUT", "/v1/users/me/entitlements/FWXP01", { body: { use_count: 1 } })).status).toBe(400);

            await flags("PUT", { doubleXp: false });
            expect(await owns()).toBeUndefined();
        } finally {
            closeAll(a);
        }
    });

    it("never keep the time the game says it started a double-XP bonus", async () => {
        const home = uniqueIp();
        const a = await player(home);
        await parse("PUT", `classes/PlayerStats/${a}`, { FWXP01: gain(1065553629), Kills: gain(1) }, home);
        const s = await stats(a, home);
        expect(s).toMatchObject({ Kills: 1 });
        expect(s.FWXP01).toBeUndefined();
    });

    it("double the results a match host reports for every player", async () => {
        const [homeA, homeB] = [uniqueIp(), uniqueIp()];
        const host = await player(homeA);
        const guest = await player(homeB);
        await flags("PUT", { doubleCoins: true, doubleXp: true });
        const result = [{ [host]: { Coins: gain(50), XP: gain(40) }, [guest]: { Coins: gain(50), XP: gain(40) } }];
        expect((await parse("POST", "classes/GameStats", result, homeA)).status).toBe(201);
        expect(await stats(host, homeA)).toMatchObject({ Coins: 100, XP: 40 });
        expect(await stats(guest, homeB)).toMatchObject({ Coins: 100, XP: 40 });
    });

    it("stay on across an eviction of the Hub", async () => {
        await flags("PUT", { doubleXp: true });
        await inHub((hub) => {
            hub.flags.cached = null;
        });
        expect((await flags("GET")).json).toEqual({ doubleXp: true, doubleCoins: false });
    });
});
