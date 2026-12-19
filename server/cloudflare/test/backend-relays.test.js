import { beforeEach, describe, expect, it } from "vitest";
import { parseRelayList, staticRelaySource } from "../src/http/backend/relays.js";
import { resetLimits } from "./helpers.js";
import { http, inHub, uniqueIp } from "./http-helpers.js";

// backend/tests/test_relays.py. The list comes from the RELAY_LIST variable and is not probed.
// The deployed server leaves it empty (the players serve the relays), so the tests set one.

const LIST = JSON.stringify([
    { address: "relay-a.example:31316", region: "Europe", location: "Stockholm, Sweden", operator: "someone" },
    { address: "relay-b.example:31316", region: "Asia", location: "Singapore", operator: "someone" },
]);

beforeEach(async () => {
    await resetLimits();
    await inHub((hub) => {
        hub.relaySource = staticRelaySource(LIST);
    });
});

describe("relay list", () => {
    it("publishes the configured relays with an unknown state", async () => {
        const r = await http("GET", "/status/v1/relays", { ip: uniqueIp() });
        expect(r.status).toBe(200);
        expect(r.headers.get("Cache-Control")).toBe("max-age=30");
        expect(r.json.checkedAt).toBeNull();
        expect(r.json.relays.length).toBe(2);
        for (const relay of r.json.relays) {
            expect(Object.keys(relay)).toEqual(["region", "location", "operator", "online"]);
            expect(relay.online).toBeNull();
        }
        expect(r.text).not.toContain("address");
    });

    it("answers 404 when the server publishes no list", async () => {
        await inHub((hub) => {
            hub.relaySource = staticRelaySource(hub.backendConfig.relayList);
        });
        expect((await http("GET", "/status/v1/relays", { ip: uniqueIp() })).status).toBe(404);
    });

    it("takes only GET and leaves the other status paths to the WebAPI", async () => {
        const ip = uniqueIp();
        const post = await http("POST", "/status/v1/relays", { ip });
        expect([post.status, post.headers.get("Allow")]).toEqual([405, "GET"]);
        expect((await http("GET", "/status/v1/other", { ip })).status).toBe(404);
        expect((await http("GET", "/status")).status).toBe(200);
    });

    it("tells the launcher how many players are online, and nothing else", async () => {
        const r = await http("GET", "/status/v1/players", { ip: uniqueIp() });
        expect([r.status, r.headers.get("Cache-Control")]).toEqual([200, "max-age=30"]);
        expect(Object.keys(r.json)).toEqual(["playersOnline"]);
        expect(Number.isInteger(r.json.playersOnline) && r.json.playersOnline >= 0).toBe(true);
        const post = await http("POST", "/status/v1/players", { ip: uniqueIp() });
        expect([post.status, post.headers.get("Allow")]).toEqual([405, "GET"]);
    });

    it("limits the requests of one address", async () => {
        const ip = uniqueIp();
        const statuses = [];
        for (let i = 0; i < 61; i++) statuses.push((await http("GET", "/status/v1/relays", { ip })).status);
        expect(statuses.slice(0, 60)).toEqual(Array(60).fill(200));
        expect(statuses[60]).toBe(429);
    });

    it("drops the entries without an address", () => {
        const raw = JSON.stringify([
            { address: "1.2.3.4:5", region: "eu", location: "Stockholm", operator: "x".repeat(80) },
            { region: "no address" },
            { address: "" },
            "text",
            null,
            [1],
            { address: "6.7.8.9:1", region: 5 },
        ]);
        expect(parseRelayList(raw)).toEqual([
            { address: "1.2.3.4:5", region: "eu", location: "Stockholm", operator: "x".repeat(64) },
            { address: "6.7.8.9:1", region: "", location: "", operator: "" },
        ]);
        expect(parseRelayList("{broken")).toEqual([]);
        expect(parseRelayList('{"address": "1.1.1.1:1"}')).toEqual([]);
        expect(staticRelaySource("[]").reply()).toEqual({ checkedAt: null, relays: [] });
        expect(staticRelaySource("").reply()).toBeNull();
    });
});
