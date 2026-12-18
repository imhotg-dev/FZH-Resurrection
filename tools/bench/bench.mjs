// Invitation bench: a host and a guest, both the real game without a headset, against a local
// server, over a simulated internet link. The host invites, the guest accepts, the outcome is read
// from the guest's log, the guest is stopped; repeated N times. See docs/testing.md.
//
//   node tools/bench/bench.mjs [--cycles 10] [--delay 28] [--jitter 4] [--loss 0]
//                              [--notify-delay 150] [--watch 35] [--host 3] [--guest 4]
//                              [--scenario single|squad] [--gap 1]
//                              [--data <launcher data folder>] [--out <folder>] [--keep-server]
//
// --delay/--jitter/--loss  one way, per instance: 28 ms gives the 55 ms round trip of a real evening
// --notify-delay           ms before a server notification reaches the other players
// --watch                  seconds the guest is left in the lobby before its outcome is read
// --scenario squad         the guest first accepts an invitation to the host's squad (sent here in
//                          the host's name), then the one to the lobby (--gap seconds, plus about 4 for the host to send it); the
//                          outcome is that of the second join
// --host/--guest           instance numbers (<data>\run<N>), set up once by tools\run.ps1
//
// The two instances' config.json, users.json and host_overrides.json are saved first and put back
// at the end: they point at the local server and at two accounts made for the run.

import { spawn, spawnSync } from "node:child_process";
import { randomBytes } from "node:crypto";
import dgram from "node:dgram";
import fs from "node:fs";
import path from "node:path";
import { fileURLToPath } from "node:url";
import { shadnet } from "../../server/cloudflare/src/proto.js";
import { Command, HEADER_SIZE, PacketType } from "../../server/cloudflare/src/protocol.js";

const repo = path.resolve(path.dirname(fileURLToPath(import.meta.url)), "..", "..");
const SERVER_PORT = 8787;
const STUN_PORT = 3478;
const SERVER = `127.0.0.1:${SERVER_PORT}`;
const INVITE_POSE = "padrot=24,-18,0";
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

function options() {
    const o = { cycles: 10, delay: 28, jitter: 4, loss: 0, "notify-delay": 150, watch: 35, host: 3, guest: 4, gap: 1, scenario: "single", "keep-server": false };
    const args = process.argv.slice(2);
    for (let i = 0; i < args.length; i++) {
        const name = args[i].replace(/^--/, "");
        if (!(name in o) && name !== "data" && name !== "out") throw new Error(`unknown option ${args[i]}`);
        o[name] = typeof o[name] === "boolean" ? true : args[++i];
    }
    for (const k of ["cycles", "delay", "jitter", "loss", "notify-delay", "watch", "host", "guest", "gap"]) o[k] = Number(o[k]);
    if (!["single", "squad"].includes(o.scenario)) throw new Error("--scenario is single or squad");
    o.data ??= process.env.FZH_DATA_DIR ?? path.join(process.env.LOCALAPPDATA, "com.fzh-resurrection.launcher");
    o.out ??= path.join(repo, "test-runs", `bench-${new Date().toISOString().replace(/[:.]/g, "-").slice(0, 19)}`);
    o.out = path.resolve(o.out); // the emulator reads the host's script from its own folder
    return o;
}

// ---- local services --------------------------------------------------------------------------

// A STUN server for the emulators: answers a binding request with the address it came from.
function startStun() {
    const socket = dgram.createSocket("udp4");
    socket.on("message", (msg, from) => {
        if (msg.length < 20 || msg.readUInt16BE(0) !== 0x0001) return;
        const reply = Buffer.alloc(32);
        reply.writeUInt16BE(0x0101, 0);
        reply.writeUInt16BE(12, 2);
        msg.copy(reply, 4, 4, 20);
        reply.writeUInt16BE(0x0020, 20); // XOR-MAPPED-ADDRESS
        reply.writeUInt16BE(8, 22);
        reply.writeUInt16BE(0x0001, 24);
        reply.writeUInt16BE(from.port ^ 0x2112, 26);
        const ip = from.address.split(".").map(Number);
        const cookie = [0x21, 0x12, 0xa4, 0x42];
        for (let i = 0; i < 4; i++) reply[28 + i] = ip[i] ^ cookie[i];
        socket.send(reply, from.port, from.address);
    });
    return new Promise((resolve, reject) => {
        socket.once("error", reject);
        socket.bind(STUN_PORT, "127.0.0.1", () => resolve(socket));
    });
}

function killTree(pid) {
    if (pid) spawnSync("taskkill", ["/PID", String(pid), "/T", "/F"], { stdio: "ignore" });
}

async function startServer(o) {
    const vars = {
        GAME_LOGIN: "open",
        REGISTER_PER_DAY: 1000,
        REGISTER_COOLDOWN: 0,
        REGISTER_GLOBAL_PER_HOUR: 1000,
        REQUEST_LOG_ENTRIES: 0,
        TEST_NOTIFY_DELAY_MS: o["notify-delay"],
    };
    const args = ["wrangler", "dev", "--port", String(SERVER_PORT), "--ip", "127.0.0.1", "--persist-to", `"${path.join(o.out, "server-state")}"`];
    for (const [k, v] of Object.entries(vars)) args.push("--var", `${k}:${v}`);
    const log = fs.openSync(path.join(o.out, "server.log"), "w");
    const child = spawn("npx", args, { cwd: path.join(repo, "server", "cloudflare"), shell: true, stdio: ["ignore", log, log] });
    for (let i = 0; i < 120; i++) {
        await sleep(500);
        try {
            const r = await fetch(`http://${SERVER}/status/v1/none`);
            if (r.status > 0) return child;
        } catch {
            // Not listening yet.
        }
    }
    killTree(child.pid);
    throw new Error(`the local server did not start; see ${path.join(o.out, "server.log")}`);
}

// ---- a minimal shadNet client, for the accounts ----------------------------------------------

function packet(command, id, type, message) {
    const body = type.encode(message).finish();
    const out = new Uint8Array(HEADER_SIZE + 4 + body.length);
    const view = new DataView(out.buffer);
    view.setUint8(0, PacketType.Request);
    view.setUint16(1, command, true);
    view.setUint32(3, out.length, true);
    view.setBigUint64(7, BigInt(id), true);
    view.setUint32(HEADER_SIZE, body.length, true);
    out.set(body, HEADER_SIZE + 4);
    return out;
}

class Bot {
    static async signIn(account) {
        const bot = new Bot();
        bot.ws = new WebSocket(`ws://${SERVER}/shadnet`);
        bot.ws.binaryType = "arraybuffer";
        bot.replies = new Map();
        bot.nextId = 1;
        bot.ws.addEventListener("message", (e) => {
            const bytes = new Uint8Array(e.data);
            const view = new DataView(bytes.buffer);
            if (view.getUint8(0) !== PacketType.Reply) return;
            bot.replies.get(view.getBigUint64(7, true))?.({ error: bytes[HEADER_SIZE], body: bytes.subarray(HEADER_SIZE + 5) });
        });
        await new Promise((resolve, reject) => {
            bot.ws.addEventListener("open", resolve);
            bot.ws.addEventListener("error", () => reject(new Error("no WebSocket to the local server")));
        });
        const { error } = await bot.request(Command.Login, shadnet.LoginRequest, { npid: account.npid, password: account.password });
        if (error !== 0) throw new Error(`sign-in of ${account.npid} failed with error ${error}`);
        return bot;
    }

    request(command, type, message) {
        const id = this.nextId++;
        const done = new Promise((resolve) => this.replies.set(BigInt(id), resolve));
        this.ws.send(packet(command, id, type, message));
        return done;
    }

    // The account's WebAPI token; it stays valid after this session ends.
    async token() {
        const { error, body } = await this.request(Command.GetToken, shadnet.FriendCommandRequest, {});
        if (error !== 0) throw new Error(`GetToken failed with error ${error}`);
        return shadnet.GetTokenReply.decode(body).token;
    }

    close() {
        this.ws.close();
    }
}

async function makeAccounts() {
    const tag = randomBytes(3).toString("hex");
    const accounts = [];
    for (const role of ["Host", "Guest"]) {
        const npid = `${role}_${tag}`; // an Online ID has at most 16 characters
        const password = randomBytes(32).toString("base64url");
        const r = await fetch(`http://${SERVER}/account/v1/register`, {
            method: "POST",
            headers: { "Content-Type": "application/json" },
            body: JSON.stringify({ onlineId: npid, password }),
        });
        if (r.status !== 201) throw new Error(`registering ${npid}: HTTP ${r.status} ${await r.text()}`);
        accounts.push({ npid, password, email: `${npid.toLowerCase()}@users.invalid` });
    }
    const [host, guest] = await Promise.all(accounts.map((a) => Bot.signIn(a)));
    await host.request(Command.AddFriend, shadnet.FriendCommandRequest, { npid: accounts[1].npid });
    await guest.request(Command.AddFriend, shadnet.FriendCommandRequest, { npid: accounts[0].npid });
    accounts[0].token = await host.token();
    host.close();
    guest.close();
    return accounts;
}

// An invitation to `sessionId` in the name of the account that owns `token`, as the emulator
// sends it for the game's invitation dialog.
async function invite(token, sessionId, toNpid) {
    const boundary = "fzhbench";
    const body = `--${boundary}\r\nContent-Type: application/json; charset=utf-8\r\nContent-Description: invitation-request\r\n\r\n${JSON.stringify({ to: [toNpid] })}\r\n--${boundary}--\r\n`;
    const r = await fetch(`http://${SERVER}/v1/sessions/${sessionId}/invitations`, {
        method: "POST",
        headers: { Authorization: `Bearer ${token}`, "Content-Type": `multipart/mixed; boundary=${boundary}` },
        body,
    });
    if (r.status !== 204 && r.status !== 200) throw new Error(`invitation to ${sessionId}: HTTP ${r.status} ${await r.text()}`);
}

// The sessions the game created, oldest first: its squad at the main menu, then its lobby.
const sessionsOf = (log) => [...log.matchAll(/\{"sessionId":"(001-[0-9a-f-]+)"\}/g)].map((m) => m[1]);

// ---- the instances ---------------------------------------------------------------------------

const INSTANCE_FILES = ["config.json", "users.json", "host_overrides.json"];
const userDir = (o, n) => path.join(o.data, n <= 1 ? "run" : `run${n}`, "user");

function prepareInstance(o, n, account) {
    const dir = userDir(o, n);
    for (const f of ["config.json", "users.json"]) {
        if (!fs.existsSync(path.join(dir, f))) throw new Error(`${path.join(dir, f)} is missing: set the instance up with tools\\run.ps1 -Instance ${n} first`);
    }
    for (const f of INSTANCE_FILES) {
        const file = path.join(dir, f);
        if (fs.existsSync(file) && !fs.existsSync(`${file}.before-bench`)) fs.copyFileSync(file, `${file}.before-bench`);
    }
    const config = JSON.parse(fs.readFileSync(path.join(dir, "config.json"), "utf8"));
    config.General ??= {};
    Object.assign(config.General, { shad_net_enabled: true, connected_to_network: true, shadnet_server: `ws://${SERVER}`, shadnet_webapi_server: `http://${SERVER}` });
    fs.writeFileSync(path.join(dir, "config.json"), JSON.stringify(config, null, 4));
    const users = JSON.parse(fs.readFileSync(path.join(dir, "users.json"), "utf8"));
    Object.assign(users.Users.user[0], {
        shadnet_enabled: true,
        shadnet_npid: account.npid,
        shadnet_password: account.password,
        shadnet_email: account.email,
        shadnet_token: "",
    });
    fs.writeFileSync(path.join(dir, "users.json"), JSON.stringify(users, null, 4));
    fs.writeFileSync(path.join(dir, "host_overrides.json"), JSON.stringify({ "*": `http://${SERVER}` }, null, 2));
}

function restoreInstance(o, n) {
    for (const f of INSTANCE_FILES) {
        const file = path.join(userDir(o, n), f);
        if (fs.existsSync(`${file}.before-bench`)) fs.renameSync(`${file}.before-bench`, file);
    }
}

// Starts tools\run.ps1 and resolves with the emulator's process id.
function startInstance(o, n, { script, live = "", invite = {} }) {
    const log = path.join(userDir(o, n), "log", "shad_log.txt");
    fs.rmSync(log, { force: true });
    const env = {
        ...process.env,
        SHADPS4_STUN_SERVER: `127.0.0.1:${STUN_PORT}`,
        SHADPS4_P2P_TEST_DELAY_MS: String(o.delay),
        SHADPS4_P2P_TEST_JITTER_MS: String(o.jitter),
        SHADPS4_P2P_TEST_LOSS: String(o.loss),
        SHADPS4_DBG_INVITE_AUTO: "2",
        FZH_LIVE_INPUT: live,
        ...invite,
    };
    const args = ["-NoProfile", "-ExecutionPolicy", "Bypass", "-File", path.join(repo, "tools", "run.ps1"), "-Instance", String(n), "-DataDir", o.data];
    if (script) args.push("-InputScript", script);
    const child = spawn("powershell", args, { env, stdio: ["ignore", "pipe", "inherit"] });
    return new Promise((resolve, reject) => {
        let out = "";
        child.stdout.on("data", (d) => {
            out += d;
            const m = /Started \(PID (\d+)\)/.exec(out);
            if (m) resolve({ pid: Number(m[1]), started: Date.now(), log });
        });
        child.on("exit", () => reject(new Error(`instance ${n} did not start: ${out.trim()}`)));
    });
}

const readLog = (file) => {
    try {
        return fs.readFileSync(file, "latin1");
    } catch {
        return "";
    }
};

async function waitFor(file, pattern, count, seconds) {
    const until = Date.now() + seconds * 1000;
    while (Date.now() < until) {
        if ((readLog(file).match(pattern) ?? []).length >= count) return true;
        await sleep(1000);
    }
    return false;
}

// ---- outcome ---------------------------------------------------------------------------------

const stamp = (line) => {
    const m = /^(\d\d):(\d\d):(\d\d)\.(\d\d\d) /.exec(line);
    return m ? ((+m[1] * 60 + +m[2]) * 60 + +m[3]) * 1000 + +m[4] : null;
};

// The join that followed the last invitation accepted; `accepts` is how many were expected.
export function outcome(log, accepts = 1) {
    const lines = log.split(/\r?\n/);
    const find = (re, from = 0) => lines.findIndex((l, i) => i >= from && re.test(l));
    const all = lines.flatMap((l, i) => (/AcceptSessionInvitation: accepted/.test(l) ? [i] : []));
    if (all.length < accepts) return { result: all.length === 0 ? "no invitation accepted" : `only ${all.length} of ${accepts} invitations accepted` };
    const accepted = all.at(-1);
    const joined = find(/sceNpMatching2JoinRoomA: called/, accepted);
    const sockets = lines.flatMap((l, i) => (i > accepted && /sceNetSocket: 'UDPP2P'/.test(l) ? [i] : []));
    const dialog = lines.slice(accepted).map((l) => /sceMsgDialogOpen: user message[^']*'(.*)'/.exec(l)?.[1]).find(Boolean);
    const lastSocket = sockets.at(-1) ?? -1;
    const firstData = lastSocket < 0 ? -1 : find(/datagram 1 of the first/, lastSocket);
    const closed = lastSocket < 0 ? -1 : find(/P2P socket \d+ closed/, lastSocket);
    const ms = (i) => (i >= 0 ? stamp(lines[i]) : null);
    const between = (a, b) => (ms(a) !== null && ms(b) !== null ? ms(b) - ms(a) : null);
    const exchanged = closed >= 0 ? /closed: (sent .*?calls).*?(received .*?calls)/.exec(lines[closed])?.slice(1).join(", ") : undefined;
    let result = "ok";
    if (dialog) result = `failed: ${dialog}`;
    else if (joined < 0) result = "accepted, room not joined";
    else if (lastSocket < 0) result = "room joined, no game connection";
    else if (closed >= 0) result = "game connection closed";
    return {
        result,
        gameSockets: sockets.length,
        acceptToRoomMs: between(accepted, joined),
        acceptToConnectionMs: between(accepted, firstData),
        connectionLastedMs: between(firstData, closed),
        exchanged,
    };
}

function table(rows) {
    const cells = rows.map((r, i) => [i + 1, r.result, r.gameSockets ?? "", r.acceptToRoomMs ?? "", r.acceptToConnectionMs ?? "", r.connectionLastedMs ?? ""]);
    const head = ["cycle", "result", "game sockets", "accept>room ms", "accept>connection ms", "connection lasted ms"];
    const width = head.map((h, c) => Math.max(h.length, ...cells.map((r) => String(r[c]).length)));
    const line = (r) => r.map((v, c) => String(v).padEnd(width[c])).join("  ");
    return [line(head), ...cells.map(line)].join("\n");
}

// ---- the run ---------------------------------------------------------------------------------

async function main() {
    const o = options();
    fs.mkdirSync(o.out, { recursive: true });
    const started = [];
    let server;
    let stun;
    const rows = [];
    try {
        stun = await startStun();
        server = await startServer(o);
        const [hostAccount, guestAccount] = await makeAccounts();
        prepareInstance(o, o.host, hostAccount);
        prepareInstance(o, o.guest, guestAccount);
        console.log(`local server ${SERVER}, accounts ${hostAccount.npid} and ${guestAccount.npid}, scenario ${o.scenario}, link ${o.delay}+${o.jitter} ms ${o.loss}% loss, notifications ${o["notify-delay"]} ms late`);

        // The host's whole input is the live script: LOGIN, TRAINING > PRIVATE, then one INVITE
        // press per cycle, appended when the guest is in its menu.
        const live = path.join(o.out, "host-input.txt");
        const base = ["1 0.2 worn=1", "45 12 padrot=0,-11,0", "50 0.4 r2 padrot=0,-11,0", "80 50 padrot=-13,9,0", "88 0.4 r2 padrot=-13,9,0", `130 100000 ${INVITE_POSE}`];
        fs.writeFileSync(live, base.join("\n") + "\n");
        // The emulator only follows a live script when it was also given as the input script.
        const host = await startInstance(o, o.host, { script: live, live, invite: { SHADPS4_DBG_INVITE_TO: guestAccount.npid } });
        started.push(host.pid);
        console.log("host starting; waiting for its lobby...");
        if (!(await waitFor(host.log, /MmCreateJoinRoomA: ctx=/g, 2, 240))) throw new Error("the host did not reach its lobby (two rooms created) in 240 s");
        await sleep(15000);

        for (let cycle = 1; cycle <= o.cycles; cycle++) {
            const guest = await startInstance(o, o.guest, { script: path.join(repo, "tools", "input", "invite-guest.txt") });
            started.push(guest.pid);
            const inMenu = await waitFor(guest.log, /MmCreateJoinRoomA: ctx=/g, 1, 180);
            const hostBefore = readLog(host.log).length;
            let squadJoined = true;
            if (inMenu && o.scenario === "squad") {
                await sleep(8000);
                await invite(hostAccount.token, sessionsOf(readLog(host.log))[0], guestAccount.npid);
                squadJoined = await waitFor(guest.log, /sceNpMatching2JoinRoomA: called/g, 1, 40);
                await sleep(o.gap * 1000);
            }
            if (inMenu) {
                if (o.scenario !== "squad") await sleep(8000);
                const press = (Date.now() - host.started) / 1000 + 2;
                base.push(`${press.toFixed(1)} 0.4 r2 ${INVITE_POSE}`);
                fs.writeFileSync(live, base.join("\n") + "\n");
                await sleep((o.watch + 6) * 1000);
            }

            const guestLog = readLog(guest.log);
            killTree(guest.pid);
            const dir = path.join(o.out, `cycle-${String(cycle).padStart(2, "0")}`);
            fs.mkdirSync(dir, { recursive: true });
            fs.writeFileSync(path.join(dir, "guest.txt"), guestLog, "latin1");
            fs.writeFileSync(path.join(dir, "host.txt"), readLog(host.log).slice(hostBefore), "latin1");
            const row = !inMenu
                ? { result: "guest did not reach its menu" }
                : !squadJoined
                  ? { result: "squad room not joined" }
                  : outcome(guestLog, o.scenario === "squad" ? 2 : 1);
            rows.push(row);
            console.log(`cycle ${cycle}: ${row.result}`);
            fs.writeFileSync(path.join(o.out, "results.json"), JSON.stringify({ options: o, rows }, null, 2));
            await sleep(5000);
        }
    } finally {
        for (const pid of started) killTree(pid);
        if (!o["keep-server"]) killTree(server?.pid);
        stun?.close();
        restoreInstance(o, o.host);
        restoreInstance(o, o.guest);
    }
    const ok = rows.filter((r) => r.result === "ok").length;
    const summary = `${table(rows)}\n\n${ok} of ${rows.length} joins held\n`;
    fs.writeFileSync(path.join(o.out, "results.txt"), summary);
    console.log(`\n${summary}\nKept in ${o.out}`);
}

if (process.argv[1] && path.resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
    main().catch((e) => {
        console.error(e.message);
        process.exitCode = 1;
    });
}
