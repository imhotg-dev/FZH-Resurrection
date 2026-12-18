import { exports } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { uniqueName } from "./client.js";
import { resetLimits } from "./helpers.js";
import { http, inHub, uniqueIp } from "./http-helpers.js";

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

    it("double what a player gains while they are on, and nothing else", async () => {
        const home = uniqueIp();
        const a = await player(home);
        const put = (changes) => parse("PUT", `classes/PlayerStats/${a}`, changes, home);

        await put({ XP: gain(100), Coins: gain(50), Kills: gain(3) });
        expect(await stats(a, home)).toMatchObject({ XP: 100, Coins: 50, Kills: 3 });

        await flags("PUT", { doubleXp: true });
        await put({ XP: gain(100), Coins: gain(50), Kills: gain(3) });
        expect(await stats(a, home)).toMatchObject({ XP: 300, Coins: 100, Kills: 6 });

        await flags("PUT", { doubleCoins: true });
        await put({ XP: gain(10), Coins: gain(10) });
        expect(await stats(a, home)).toMatchObject({ XP: 320, Coins: 120 });

        // A loss and a value that is set stay as sent.
        await put({ Coins: gain(-20), XP: { __op: "Set", amount: 5 } });
        expect(await stats(a, home)).toMatchObject({ XP: 5, Coins: 100 });

        await flags("PUT", { doubleXp: false, doubleCoins: false });
        await put({ XP: gain(100), Coins: gain(50) });
        expect(await stats(a, home)).toMatchObject({ XP: 105, Coins: 150 });
    });

    it("double the results a match host reports for every player", async () => {
        const [homeA, homeB] = [uniqueIp(), uniqueIp()];
        const host = await player(homeA);
        const guest = await player(homeB);
        await flags("PUT", { doubleCoins: true });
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
