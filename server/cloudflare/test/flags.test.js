import { exports } from "cloudflare:workers";
import { afterEach, beforeEach, describe, expect, it } from "vitest";
import { uniqueName } from "./client.js";
import { closeAll, resetLimits } from "./helpers.js";
import { FLAGS } from "../src/flags.js";
import { api, http, inHub, multipart, uniqueIp } from "./http-helpers.js";
import { player as account } from "./storage-helpers.js";

const KEY = "f".repeat(40);
const flags = (method, body, key = KEY) => http(method, "/admin/v1/flags", { body, headers: { Authorization: `Bearer ${key}` } });
const parse = (method, resource, body, ip) => http(method, `/parse/${resource}`, { body, ip });
const gain = (amount) => ({ __op: "Increment", amount });
const OFF = { doubleXp: false, doubleCoins: false, privateRewards: 1 };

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
        for (const [name, flag] of Object.entries(FLAGS)) hub.flags.set(name, flag.initial);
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
        for (const bad of [{}, { doubleXp: 1 }, { tripleXp: true }, [true], { privateRewards: true }, { privateRewards: 1.5 }, { privateRewards: -0.1 }, { privateRewards: "0.5" }]) {
            expect((await flags("PUT", bad)).status, JSON.stringify(bad)).toBe(400);
        }
        expect((await flags("GET")).json).toEqual(OFF);

        expect((await flags("PUT", { doubleXp: true })).json).toEqual({ ...OFF, doubleXp: true });
        expect(await exports.Status.featureFlags()).toEqual({ ...OFF, doubleXp: true });
        expect((await flags("PUT", { privateRewards: 0.25, doubleXp: false })).json).toEqual({ ...OFF, privateRewards: 0.25 });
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
        await flags("PUT", { doubleXp: true, privateRewards: 0.5 });
        await inHub((hub) => {
            hub.flags.cached = null;
        });
        expect((await flags("GET")).json).toEqual({ ...OFF, doubleXp: true, privateRewards: 0.5 });
    });
});

describe("rewards of private matches", () => {
    const clients = [];
    afterEach(() => closeAll(...clients.splice(0)));

    // A shadNet account signed in to the game from its own address.
    async function gamer() {
        const client = await account();
        clients.push(client);
        client.ip = uniqueIp();
        const r = await parse("POST", "functions/login", { uniqueNetId: String(client.userId), nickname: client.npid }, client.ip);
        expect(r.status).toBe(200);
        client.statsId = r.json.result.playerStatsId;
        return client;
    }
    // The NP sessions the game creates: the match's (index 1) and the squad's (index 2).
    async function session(client, sessionType, sessionPrivacy, index) {
        const request = JSON.stringify({ sessionType, sessionPrivacy, index, priority: index, sessionMaxUser: 4, availablePlatforms: ["PS4"] });
        expect((await api(client, "POST", "/v1/sessions", multipart([["session-request", request]]))).status).toBe(200);
    }
    const matchSession = (client, privacy) => session(client, "owner-bind", privacy, 1);
    const squadSession = (client) => session(client, "owner-migration", "private", 2);
    // The host reports the match for itself and a guest; what each gained.
    async function report(host, guest, result = { XP: gain(45), Coins: gain(50), Kills: gain(3) }) {
        const before = [await stats(host.statsId, host.ip), await stats(guest.statsId, guest.ip)];
        expect((await parse("POST", "classes/GameStats", [{ [host.statsId]: result, [guest.statsId]: result }], host.ip)).status).toBe(201);
        const after = [await stats(host.statsId, host.ip), await stats(guest.statsId, guest.ip)];
        return after.map((a, i) => Object.fromEntries(Object.keys(result).map((k) => [k, (a[k] ?? 0) - (before[i][k] ?? 0)])));
    }
    const all = { XP: 45, Coins: 50, Kills: 3 };

    it("are whole by default", async () => {
        const [host, guest] = [await gamer(), await gamer()];
        await squadSession(host);
        await matchSession(host, "private");
        expect(await report(host, guest)).toEqual([all, all]);
    });

    it("scale XP and Coins by privateRewards, for every player of the match, and nothing else", async () => {
        const [host, guest] = [await gamer(), await gamer()];
        await squadSession(host);
        await matchSession(host, "private");
        await flags("PUT", { privateRewards: 0.5 });
        const half = { XP: 22, Coins: 25, Kills: 3 };
        expect(await report(host, guest)).toEqual([half, half]);
        await flags("PUT", { privateRewards: 0 });
        expect(await report(host, guest)).toEqual([{ XP: 0, Coins: 0, Kills: 3 }, { XP: 0, Coins: 0, Kills: 3 }]);
        // A loss stays as sent.
        expect((await report(host, guest, { Coins: gain(-20) }))[0]).toEqual({ Coins: -20 });
    });

    it("leave public matches, solo training and a squad's own private session alone", async () => {
        const [host, guest] = [await gamer(), await gamer()];
        await flags("PUT", { privateRewards: 0 });
        // Only the squad's session, which is always private: no match session at all.
        await squadSession(host);
        expect(await report(host, guest)).toEqual([all, all]);
        // Solo training is a public match session ("Training Run").
        await matchSession(host, "public");
        expect(await report(host, guest)).toEqual([all, all]);
        // The guest's private session is not the match the host reports.
        await matchSession(guest, "private");
        expect(await report(host, guest)).toEqual([all, all]);
        // A new match session of the host replaces the public one.
        await matchSession(host, "private");
        expect(await report(host, guest)).toEqual([{ XP: 0, Coins: 0, Kills: 3 }, { XP: 0, Coins: 0, Kills: 3 }]);
    });

    it("go with doubleCoins, which doubles what the rate leaves", async () => {
        const [host, guest] = [await gamer(), await gamer()];
        await matchSession(host, "private");
        await flags("PUT", { privateRewards: 0.5, doubleCoins: true });
        expect(await report(host, guest)).toEqual([
            { XP: 22, Coins: 50, Kills: 3 },
            { XP: 22, Coins: 50, Kills: 3 },
        ]);
        await flags("PUT", { privateRewards: 1 });
        expect(await report(host, guest)).toEqual([
            { XP: 45, Coins: 100, Kills: 3 },
            { XP: 45, Coins: 100, Kills: 3 },
        ]);
    });
});
