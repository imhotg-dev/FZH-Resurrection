import { evictDurableObject } from "cloudflare:test";
import { afterEach, beforeEach, describe, expect, it, vi } from "vitest";
import { plainPng } from "../src/http/backend/avatar.js";
import { hubStub, uniqueName } from "./client.js";
import { closeAll, newAccount, resetLimits, signIn, sql } from "./helpers.js";
import { authCode, http, inHub, tokenOf, uniqueIp } from "./http-helpers.js";
import { player } from "./storage-helpers.js";

// backend/tests/test_catalogue.py and test_game_auth.py. The launcher's authorization code comes
// from a real signed-in socket instead of a fake WebAPI.

const parse = (method, resource, body, ip) => http(method, `/parse/${resource}`, { body, ip });
const setOpen = (open) =>
    inHub((hub) => {
        hub.backendConfig.gameLogin = open ? "open" : "grant";
    });

beforeEach(async () => {
    await resetLimits();
});

describe("catalogue", () => {
    let home;
    let pid;
    const call = (resource, body, method = "POST", ip = home) => parse(method, resource, body, ip);
    const stats = async (fields) => expect((await call(`classes/PlayerStats/${pid}`, fields, "PUT")).status).toBe(200);
    const owned = async () => {
        const r = await call("functions/getReceiptsByCategory", { category: "", playerStatsId: pid });
        expect(r.status).toBe(200);
        return new Set(r.json.result.map((x) => x.productId));
    };
    const buy = async (product) => {
        const r = await call("functions/purchaseProduct", { playerStatsId: pid, productId: product });
        return [r.status, r.json];
    };
    const missions = async () => {
        const r = await call(`functions/missions?where={"objectId":"${pid}"}`, undefined, "GET");
        expect([r.status, Object.keys(r.json)]).toEqual([200, [pid]]);
        return r.json[pid];
    };
    const claim = async (...products) => {
        const r = await call("functions/purchaseProducts", { playerStatsId: pid, productIds: products });
        return [r.status, r.json];
    };

    beforeEach(async () => {
        await setOpen(true);
        home = uniqueIp();
        const r = await call("functions/login", { uniqueNetId: uniqueName("net"), nickname: "Raven" });
        expect(r.status).toBe(200);
        pid = r.json.result.playerStatsId;
    });

    afterEach(() => setOpen(false));

    it("lists the entries with the fields the game reads", async () => {
        const r = await call("functions/getProductCatalog");
        expect(r.status).toBe(200);
        const entries = Object.fromEntries(r.json.result.map((e) => [e.productId, e]));
        expect(entries.Primary002).toEqual({ productId: "Primary002", category: "Primary_Weapons", name: "KRUGER", unlockLevel: 7, cost: 15000, klass: "" });
        expect(entries.Equipment017.klass).toBe("Tactical");
        for (const e of r.json.result) {
            expect(["productId", "category", "name", "unlockLevel", "cost", "klass"].map((k) => typeof e[k])).toEqual([
                "string", "string", "string", "number", "number", "string",
            ]);
        }
        expect(r.text.startsWith('{"result": [{"productId": ')).toBe(true);
    });

    it("owns the free products from the start", async () => {
        const mine = await owned();
        expect(mine.has("Blue_FWZH_0001")).toBe(true);
        expect(mine.has("Primary002")).toBe(false);
    });

    it("needs the player's session for receipts and purchases", async () => {
        const elsewhere = uniqueIp();
        expect((await call("functions/getReceiptsByCategory", { category: "", playerStatsId: pid }, "POST", elsewhere)).status).toBe(403);
        expect((await call("functions/purchaseProduct", { playerStatsId: pid, productId: "Perk001" }, "POST", elsewhere)).status).toBe(403);
    });

    it("takes the coins and answers the new balance", async () => {
        await stats({ Rank: 7, Coins: 20000 });
        expect(await buy("primary002")).toEqual([200, { result: { coins: 5000, productId: "primary002" } }]);
        expect((await owned()).has("Primary002")).toBe(true);
        expect((await call(`classes/PlayerStats/${pid}`, undefined, "GET")).json.results[0].Coins).toBe(5000);
        expect(await buy("Primary002")).toEqual([200, { result: { coins: 5000, productId: "Primary002" } }]);
        await evictDurableObject(hubStub());
        await setOpen(true);
        expect((await owned()).has("Primary002")).toBe(true);
    });

    it("refuses a purchase without the rank, the coins or the product", async () => {
        await stats({ Rank: 6, Coins: 20000 });
        expect((await buy("Primary002"))[0]).toBe(400);
        await stats({ Rank: 7, Coins: 14999 });
        expect((await buy("Primary002"))[0]).toBe(400);
        expect((await buy("NoSuchProduct"))[0]).toBe(400);
        expect((await call("functions/purchaseProduct", { playerStatsId: pid })).status).toBe(400);
        expect((await owned()).has("Primary002")).toBe(false);
    });

    it("completes a mission from its rank on", async () => {
        await stats({ Rank: 2 });
        expect(await missions()).toEqual({ daily: { active: [], completed: [], deleted: [] }, seasonal: [], rewards: [] });
        await stats({ Rank: 3 });
        const progress = await missions();
        expect(progress.seasonal).toContainEqual({ id: "Free_PlayerKillsARs_01", value: 8 });
        expect(progress.rewards).toContainEqual({ id: "Reward_FreeMission_01" });
        expect(progress.rewards).not.toContainEqual({ id: "Reward_DW_FreeMission_01" });
        const report = await call("functions/missions/daily", [{ id: "x" }], "PUT");
        expect([report.status, report.text]).toEqual([204, ""]);
    });

    it("gives the reward of a complete mission at no cost", async () => {
        await stats({ Rank: 2, Coins: 100 });
        expect((await claim("TrinketNightfall_0001"))[0]).toBe(400);
        await stats({ Rank: 3 });
        expect(await claim("TrinketNightfall_0001")).toEqual([200, { result: { coins: 100, productIds: ["TrinketNightfall_0001"] } }]);
        expect((await owned()).has("TrinketNightfall_0001")).toBe(true);
        expect((await claim("Perk001"))[0]).toBe(400);
        expect((await claim("TrinketNightfall_0001", "Perk001"))[0]).toBe(400);
        expect((await claim())[0]).toBe(400);
        expect((await owned()).has("Perk001")).toBe(false);
        expect((await claim("TrinketNightfall_0001", "Primary025"))[0]).toBe(400);
        await stats({ Rank: 6 });
        expect((await claim("TrinketNightfall_0001", "Primary025"))[0]).toBe(200);
        const mine = await owned();
        expect(mine.has("TrinketNightfall_0001") && mine.has("Primary025")).toBe(true);
        expect((await sql("SELECT COUNT(*) AS n FROM backend_purchase WHERE object_id=? AND product_id='TrinketNightfall_0001'", pid))[0].n).toBe(1);
    });
});

describe("squad leader's session", () => {
    let leaderIp;
    let leader;
    const set = (body, ip = leaderIp) => parse("POST", "functions/setSessionId", body, ip);
    const get = (netId, ip) => parse("POST", "functions/getSessionId", { netId }, ip);

    beforeEach(async () => {
        await setOpen(true);
        leaderIp = uniqueIp();
        leader = uniqueName("lead");
        expect((await parse("POST", "functions/login", { uniqueNetId: leader }, leaderIp)).status).toBe(200);
    });

    afterEach(() => setOpen(false));

    it("hands a member the session its leader published, and nothing once withdrawn", async () => {
        const memberIp = uniqueIp();
        expect((await parse("POST", "functions/login", { uniqueNetId: uniqueName("member") }, memberIp)).status).toBe(200);
        expect((await get(leader, memberIp)).json).toEqual({ result: { sessionId: "" } });
        const sid = "001-b8951bcf-a733-4d1f-97db-6408f228478c";
        const r = await set({ netId: leader, sessionId: sid });
        expect([r.status, r.json]).toEqual([200, { result: { success: true } }]);
        const got = await get(leader, memberIp);
        expect([got.status, got.json]).toEqual([200, { result: { sessionId: sid } }]);
        expect((await set({ netId: leader, sessionId: "002-other" })).status).toBe(200);
        expect((await get(leader, memberIp)).json.result.sessionId).toBe("002-other");
        expect((await set({ netId: leader, sessionId: "" })).status).toBe(200);
        expect((await get(leader, memberIp)).json).toEqual({ result: { sessionId: "" } });
    });

    it("lets only the player of a known net id set it, and only players ask", async () => {
        const otherIp = uniqueIp();
        expect((await parse("POST", "functions/login", { uniqueNetId: uniqueName("other") }, otherIp)).status).toBe(200);
        expect((await set({ netId: leader, sessionId: "001-x" }, otherIp)).status).toBe(403);
        expect((await set({ netId: uniqueName("unseen"), sessionId: "001-y" }, otherIp)).status).toBe(200);
        expect((await set({ netId: uniqueName("unseen"), sessionId: "001-z" }, uniqueIp())).status).toBe(403);
        expect((await get(leader, uniqueIp())).status).toBe(403);
        expect((await get(leader, leaderIp)).json.result.sessionId).toBe("");
    });

    it("refuses malformed requests", async () => {
        expect((await set({ sessionId: "001-x" })).status).toBe(400);
        expect((await set({ netId: leader })).status).toBe(400);
        expect((await set({ netId: leader, sessionId: "x".repeat(257) })).status).toBe(400);
        expect((await set({ netId: "n".repeat(65), sessionId: "001-x" })).status).toBe(400);
        expect((await parse("POST", "functions/getSessionId", {}, leaderIp)).status).toBe(400);
    });

    it("forgets a published session when it expires", async () => {
        expect((await set({ netId: leader, sessionId: "001-old" })).status).toBe(200);
        await sql("UPDATE backend_squad_session SET expires=? WHERE net_id=?", Date.now() / 1000 - 1, leader);
        expect((await get(leader, leaderIp)).json.result.sessionId).toBe("");
        expect((await set({ netId: uniqueName("unseen"), sessionId: "001-new" })).status).toBe(200);
        expect((await sql("SELECT COUNT(*) AS n FROM backend_squad_session WHERE net_id=?", leader))[0].n).toBe(0);
    });
});

describe("game authentication", () => {
    const clients = [];
    afterEach(() => closeAll(...clients.splice(0)));

    // A signed-in shadNet account whose launcher asks for a play grant from `ip`.
    async function account() {
        const c = await player();
        clients.push(c);
        return c;
    }
    const play = async (c, ip) => http("POST", "/account/v1/play", { body: { code: await authCode(c) }, ip });
    const gameLogin = (userId, ip, nickname = "whatever") =>
        parse("POST", "functions/login", { uniqueNetId: String(userId), nickname, platform: "ps4", accessToken: "" }, ip);
    async function signedIn(c, ip) {
        expect((await play(c, ip)).status).toBe(200);
        const r = await gameLogin(c.userId, ip);
        expect(r.status).toBe(200);
        return r.json.result.playerStatsId;
    }

    it("grants play from the launcher's address", async () => {
        const c = await account();
        const ip = uniqueIp();
        const r = await play(c, ip);
        expect([r.status, r.json]).toEqual([200, { accountId: String(c.userId), onlineId: c.npid, address: ip, expiresIn: 12 * 3600 }]);
        expect(r.headers.get("Cache-Control")).toBe("no-store");
    });

    it("also grants play from the address of the account's signed-in session", async () => {
        const session = uniqueIp();
        const account = await newAccount();
        const c = await signIn(account, {}, { "CF-Connecting-IP": session });
        clients.push(c);
        c.userId = (await sql("SELECT user_id FROM account WHERE username=?", account.npid))[0].user_id;
        const ip = uniqueIp();
        expect((await play(c, ip)).status).toBe(200);
        expect((await gameLogin(c.userId, session)).status).toBe(200);
        expect((await gameLogin(c.userId, ip)).status).toBe(200);
        expect((await gameLogin(c.userId, uniqueIp())).status).toBe(403);
    });

    it("refuses bad codes", async () => {
        const c = await account();
        const ip = uniqueIp();
        const post = (body) => http("POST", "/account/v1/play", { body, ip });
        expect((await post({ code: "nope42" })).json.error).toBe("invalid_code");
        expect((await post({ code: "a/b" })).json.error).toBe("invalid_request");
        expect((await post({})).json.error).toBe("invalid_request");
        expect((await post({ code: await authCode(c, "some-game") })).status).toBe(401);
        const used = await authCode(c);
        expect((await post({ code: used })).status).toBe(200);
        expect((await post({ code: used })).status).toBe(401);
    });

    it("logs the game in only with a grant from the same address", async () => {
        const c = await account();
        const home = uniqueIp();
        expect((await gameLogin(c.userId, home)).status).toBe(403);
        await play(c, home);
        expect((await gameLogin(c.userId, uniqueIp())).status).toBe(403);
        expect((await gameLogin(c.userId + 100000, home)).status).toBe(403);
        const r = await gameLogin(c.userId, home, "Impostor");
        expect(r.status).toBe(200);
        const pid = r.json.result.playerStatsId;
        expect(pid).toMatch(/^[A-Za-z0-9]{10}$/);
        expect(r.json.result.sessionToken).toMatch(/^r:[0-9a-f]{32}$/);
        expect((await parse("GET", `classes/PlayerStats/${pid}`, undefined, home)).json.results[0].nickname).toBe(c.npid);
    });

    it("serves each player only their own data", async () => {
        const [homeA, homeB, elsewhere] = [uniqueIp(), uniqueIp(), uniqueIp()];
        const a = await signedIn(await account(), homeA);
        const b = await signedIn(await account(), homeB);
        expect((await parse("POST", "functions/setUserPrefs", { playerStatsId: a, data: "QQ==" }, homeA)).status).toBe(200);
        expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: a }, homeA)).json).toEqual({ result: "QQ==" });
        const attempts = [
            ["POST", "functions/getUserPrefs", { playerStatsId: a }],
            ["POST", "functions/setUserPrefs", { playerStatsId: a, data: "Qg==" }],
            ["PUT", `classes/PlayerStats/${a}`, { Rank: { __op: "Increment", amount: 5 } }],
            ["GET", "classes/PlayerStats", undefined],
            ["POST", "functions/getUserPrefs", { playerStatsId: "0123456789" }],
        ];
        for (const [method, resource, body] of attempts) {
            for (const ip of [homeB, elsewhere]) {
                const r = await parse(method, resource, body, ip);
                expect([r.status, r.json], `${method} ${resource} ${ip}`).toEqual([403, { code: 209, error: "invalid session" }]);
            }
        }
        // A host reads the stats of whoever joins it: another player's record is served to
        // someone who is playing, without the preferences, and to nobody else.
        for (const resource of [`classes/PlayerStats/${a}`, `classes/PlayerStats?where={"objectId":"${a}"}&limit=1`]) {
            const seen = await parse("GET", resource, undefined, homeB);
            expect([seen.status, seen.json.count], resource).toEqual([200, 1]);
            expect(seen.json.results[0]).toMatchObject({ objectId: a });
            expect(seen.json.results[0].userPrefs).toBeUndefined();
            expect((await parse("GET", resource, undefined, elsewhere)).status, resource).toBe(403);
        }
        expect((await parse("GET", "classes/PlayerStats/0123456789", undefined, homeB)).status).toBe(403);
        expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: a }, homeA)).json).toEqual({ result: "QQ==" });
        expect((await parse("GET", `classes/PlayerStats/${a}`, undefined, homeA)).json.results[0].Rank).toBeUndefined();
        expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: b }, homeB)).status).toBe(200);
    });

    it("keeps protected fields and the size limits", async () => {
        const c = await account();
        const home = uniqueIp();
        const a = await signedIn(c, home);
        await parse(
            "PUT",
            `classes/PlayerStats/${a}`,
            {
                Rank: { __op: "Increment", amount: 2 },
                objectId: "x",
                uniqueNetId: "2",
                nickname: "Zed",
                userPrefs: "y",
                Big: "z".repeat(5000),
                Title: { __op: "Set", amount: "Major" },
            },
            home,
        );
        const p = (await parse("GET", `classes/PlayerStats/${a}`, undefined, home)).json.results[0];
        expect([p.objectId, p.uniqueNetId, p.nickname, p.Rank, p.Title]).toEqual([a, String(c.userId), c.npid, 2, "Major"]);
        expect(p.Big).toBeUndefined();
        expect(p.userPrefs).toBeUndefined();
        expect((await parse("POST", "functions/setUserPrefs", { playerStatsId: a, data: "A".repeat(256 * 1024 + 1) }, home)).status).toBe(400);
    });

    it("takes match results from the host", async () => {
        const [homeA, homeB] = [uniqueIp(), uniqueIp()];
        const host = await signedIn(await account(), homeA);
        const guest = await signedIn(await account(), homeB);
        const result = [
            {
                [host]: { Coins: { __op: "Increment", amount: 500000 } },
                [guest]: {
                    Coins: { __op: "Increment", amount: 50 },
                    XP: { __op: "Increment", amount: 10 ** 9 },
                    Debt: { __op: "Increment", amount: -5 },
                    Title: { __op: "Set", amount: "x" },
                },
                notaplayer: { Coins: { __op: "Increment", amount: 1 } },
            },
        ];
        expect((await parse("POST", "classes/GameStats", result, uniqueIp())).status).toBe(403);
        expect((await parse("POST", "classes/GameStats", result, homeA)).status).toBe(201);
        const pHost = (await parse("GET", `classes/PlayerStats/${host}`, undefined, homeA)).json.results[0];
        const pGuest = (await parse("GET", `classes/PlayerStats/${guest}`, undefined, homeB)).json.results[0];
        expect(pHost.Coins).toBe(500000);
        expect(pGuest.Coins).toBe(50);
        for (const field of ["XP", "Debt", "Title"]) expect(pGuest[field]).toBeUndefined();
        expect((await parse("GET", "classes/GameStats", undefined, homeA)).json).toEqual({ results: [], count: 0 });
        const entry = await parse("POST", "classes/GameStats", { map: "Hangar" }, homeA);
        expect(entry.status).toBe(201);
        const [row] = await sql("SELECT data FROM backend_game_stat ORDER BY id DESC LIMIT 1");
        expect(JSON.parse(row.data)).toMatchObject({ map: "Hangar", objectId: entry.json.objectId });
    });

    it("binds sessions to the address in open mode too", async () => {
        await setOpen(true);
        try {
            const [homeA, homeB] = [uniqueIp(), uniqueIp()];
            const r = await gameLogin(uniqueName("open"), homeA);
            expect(r.status).toBe(200);
            const pid = r.json.result.playerStatsId;
            expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: pid }, homeB)).status).toBe(403);
            expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: pid }, homeA)).status).toBe(200);
        } finally {
            await setOpen(false);
        }
    });

    it("runs in grant mode as configured", async () => {
        expect(await inHub((hub) => hub.backendConfig.gameLogin)).toBe("grant");
        expect((await gameLogin(uniqueName("nogrant"), uniqueIp())).status).toBe(403);
    });

    it("lets sessions and grants expire", async () => {
        const c = await account();
        const home = uniqueIp();
        const pid = await signedIn(c, home);
        await sql("UPDATE backend_session SET expires=? WHERE player_stats_id=?", Date.now() / 1000 - 1, pid);
        await sql("UPDATE backend_grant SET expires=? WHERE account_id=?", Date.now() / 1000 - 1, String(c.userId));
        expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: pid }, home)).status).toBe(403);
        expect((await gameLogin(c.userId, home)).status).toBe(403);
    });

    it("keeps sessions and grants across an eviction", async () => {
        const c = await account();
        const home = uniqueIp();
        const pid = await signedIn(c, home);
        await evictDurableObject(hubStub());
        expect((await parse("POST", "functions/getUserPrefs", { playerStatsId: pid }, home)).status).toBe(200);
        expect((await gameLogin(c.userId, home)).status).toBe(200);
    });

    it("limits game logins per address", async () => {
        await setOpen(true);
        try {
            const ip = uniqueIp();
            const statuses = [];
            for (let i = 0; i < 21; i++) statuses.push((await gameLogin(uniqueName("lim"), ip)).status);
            expect(statuses).toEqual([...Array(20).fill(200), 429]);
            const last = await gameLogin(uniqueName("lim"), ip);
            expect(Number(last.headers.get("Retry-After"))).toBeGreaterThan(0);
            expect(last.json).toEqual({ code: 155, error: "too many logins from this address" });
        } finally {
            await setOpen(false);
        }
    });

    it("takes the client address from CF-Connecting-IP", async () => {
        const c = await account();
        const r = await play(c, "2001:db8::7");
        expect(r.json.address).toBe("2001:db8::7");
    });
});

describe("avatars", () => {
    it("stores an upload only for the token's owner and serves it", async () => {
        const c = await player();
        const token = await tokenOf(c.userId);
        const png = await plainPng("x");
        const put = (name, auth) => http("PUT", `/a/${name}.png`, { body: png, headers: auth ? { Authorization: auth } : {} });
        expect((await put(c.npid, `Bearer ${token}`)).status).toBe(200);
        expect((await put(c.npid, `Bearer ${token}`)).json).toEqual({ result: { success: true } });
        expect((await put("Bravo", `Bearer ${token}`)).status).toBe(403);
        expect((await put(c.npid, "Bearer wrong")).status).toBe(403);
        expect((await put(c.npid, `bearer ${token}`)).status).toBe(403);
        expect((await put(c.npid)).json).toEqual({ code: 119, error: "not the owner of this avatar" });
        const r = await http("GET", `/a/${c.npid.toLowerCase()}.png`, { ip: uniqueIp() });
        expect([r.status, r.headers.get("X-Avatar-Placeholder"), r.headers.get("Content-Type"), r.headers.get("Cache-Control")]).toEqual([
            200, null, "image/png", "max-age=60",
        ]);
        expect(r.bytes).toEqual(png);
        const bad = await http("PUT", `/a/${c.npid}.png`, { body: new Uint8Array([1, 2, 3]), headers: { Authorization: `Bearer ${token}` } });
        expect([bad.status, bad.json]).toEqual([400, { code: 142, error: "expected a 256x256 PNG of at most 262144 bytes" }]);
        c.close();
    });

    it("serves a placeholder that follows the name", async () => {
        const r = await http("GET", "/a/Nobody_Here.png");
        expect([r.status, r.headers.get("X-Avatar-Placeholder"), r.headers.get("Content-Type")]).toEqual([200, "1", "image/png"]);
        expect(r.bytes).toEqual(await plainPng("nobody_here"));
        expect(Array.from(r.bytes.subarray(0, 8))).toEqual([0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a]);
        const decoded = await new Response(new Blob([r.bytes.subarray(41, r.bytes.length - 16)]).stream().pipeThrough(new DecompressionStream("deflate"))).arrayBuffer();
        const rows = new Uint8Array(decoded);
        expect(rows.length).toBe(256 * (1 + 256 * 3));
        const shared = await http("GET", "/shad_net/assets/avatar/default_01.png");
        expect([shared.status, shared.headers.get("X-Avatar-Placeholder")]).toEqual([200, null]);
        expect(shared.bytes).toEqual(await plainPng(""));
    });
});

describe("request log", () => {
    it("keeps no secret", async () => {
        const c = await player();
        const ip = uniqueIp();
        const code = await authCode(c);
        expect((await http("POST", "/account/v1/play", { body: { code }, ip })).status).toBe(200);
        const login = await parse("POST", "functions/login", { uniqueNetId: String(c.userId), accessToken: "game-token-1" }, ip);
        const sessionToken = login.json.result.sessionToken;
        const token = await tokenOf(c.userId);
        await http("PUT", `/a/${c.npid}.png`, {
            body: new Uint8Array([0x78]),
            headers: { Authorization: `Bearer ${token}`, "X-Parse-REST-API-Key": "rest-key-1", "X-Parse-Application-Id": "app-id-1" },
        });
        await http("POST", "/account/v1/register", { body: '{"onlineId": "Broken", "password": "secret-pass-1', ip });
        await parse("GET", "classes/PlayerStats?where={}&sessionToken=query-token-1", undefined, ip);
        const log = await inHub((hub) => hub.requestLog.lines().join("\n"));
        for (const secret of [code, sessionToken, "game-token-1", token, "rest-key-1", "app-id-1", "secret-pass-1", "query-token-1"]) {
            expect(log).not.toContain(secret);
        }
        expect(log).toContain("<redacted>");
        expect(log).toContain("POST /account/v1/register");
        expect(log).toContain('"playerStatsId"');
        expect(log).toContain('keys ["uniqueNetId", "accessToken"]');
        c.close();
    });

    it("writes the stateless routes to the Worker's log without their secrets", async () => {
        const spy = vi.spyOn(console, "log").mockImplementation(() => {});
        try {
            const r = await http("POST", "/?provider=psn&code=zygo-code-1");
            expect(r.status).toBe(200);
            const logged = spy.mock.calls.map((args) => args.join(" ")).join("\n");
            expect(logged).toContain("POST /?provider=psn&code=<redacted>");
            for (const secret of ["zygo-code-1", r.json.session.token, r.json.session.accessToken, r.json.session.sessionToken]) {
                expect(logged).not.toContain(secret);
            }
        } finally {
            spy.mockRestore();
        }
    });

    it("keeps only the configured number of lines", async () => {
        await inHub((hub) => {
            hub.requestLog.entries = 3;
        });
        try {
            for (let i = 0; i < 5; i++) await http("GET", `/account/v1/names/Ring${i}`, { ip: uniqueIp() });
            const lines = await inHub((hub) => hub.requestLog.lines());
            expect(lines.length).toBe(3);
            expect(lines.slice(-3).map((l) => /Ring(\d)/.exec(l)[1])).toEqual(["2", "3", "4"]);
            expect(lines.filter((l) => l.includes("Ring")).length).toBe(3);
        } finally {
            await inHub((hub) => {
                hub.requestLog.entries = hub.backendConfig.requestLogEntries;
            });
        }
    });
});
