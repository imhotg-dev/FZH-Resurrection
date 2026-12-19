import { WorkerEntrypoint } from "cloudflare:workers";
import { answerWithoutHub } from "./http/index.js";

export { Hub } from "./hub.js";

// Every player must reach the same object: presence and "already logged in" are per object.
const HUB_NAME = "shadnet";

const hubOf = (env) => env.HUB.get(env.HUB.idFromName(HUB_NAME));

// GET /status/v1/players: how many players are signed in, for the launcher. Every launcher asks
// while it is open, so the Hub is asked at most once per PLAYERS_SECONDS and isolate.
const PLAYERS_PATH = "/status/v1/players";
const PLAYERS_SECONDS = 30;
let players = { at: 0, body: "" };

async function playersOnline(request, env) {
    if (request.method !== "GET") return new Response("Method not allowed", { status: 405, headers: { Allow: "GET" } });
    if (Date.now() - players.at >= PLAYERS_SECONDS * 1000) {
        const summary = await hubOf(env).statusSummary();
        players = { at: Date.now(), body: JSON.stringify({ playersOnline: summary.playersOnline }) };
        summary[Symbol.dispose]?.();
    }
    return new Response(players.body, {
        headers: { "Content-Type": "application/json", "Cache-Control": `max-age=${PLAYERS_SECONDS}` },
    });
}

export default {
    async fetch(request, env) {
        const url = new URL(request.url);
        const hub = () => hubOf(env);
        if (url.pathname === "/shadnet") {
            if (request.method === "GET" && request.headers.get("Upgrade")?.toLowerCase() === "websocket") {
                return hub().fetch(request);
            }
            return new Response("Not found", { status: 404 });
        }
        if (url.pathname === PLAYERS_PATH) return playersOnline(request, env);
        return (await answerWithoutHub(request, url)) ?? hub().fetch(request);
    },
};

// Reachable only through a service binding of another Worker on the account (entrypoint
// "Status"); no HTTP route leads here.
export class Status extends WorkerEntrypoint {
    async summary() {
        return hubOf(this.env).statusSummary();
    }

    // Per UTC day, newest first: [{ day, sessions, gameSessions, players, totalMinutes,
    // averageMinutes, longestMinutes }] for the last `days` days (1..90).
    async sessionStats(days = 7) {
        return hubOf(this.env).sessionStats(days);
    }

    // Per UTC day of the room's end, newest first: [{ day, rooms, roomsMet, hiddenRooms,
    // peakPlayers, totalMinutes, longestMinutes }] for the last `days` days (1..90). roomsMet
    // counts the rooms that ever held two players at once.
    async matchStats(days = 7) {
        return hubOf(this.env).matchStats(days);
    }

    // The operator's flags: { doubleXp, doubleCoins, privateRewards }.
    async featureFlags() {
        return hubOf(this.env).featureFlags();
    }

    // Per UTC day, newest first: [{ day, joins, shortStays }] for the last `days` days (1..90).
    // shortStays counts the joins of another player's room that ended within 15 seconds while
    // the room lived on: the joins that did not hold.
    async joinStats(days = 7) {
        return hubOf(this.env).joinStats(days);
    }
}
