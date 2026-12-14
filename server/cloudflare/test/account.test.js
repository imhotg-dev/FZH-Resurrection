import { runInDurableObject } from "cloudflare:test";
import { describe, expect, it } from "vitest";
import { Command, ErrorType } from "../src/protocol.js";
import { cstrings, decodeBody, hubStub, protoPayload, shadnet, uniqueName } from "./client.js";
import { connect, createAccount, createPayload, loggedIn, loginPayload, newAccount, signIn, sql, userIdOf } from "./helpers.js";

async function createError(fields) {
    const client = await connect();
    const reply = await client.request(Command.Create, createPayload(fields));
    client.close();
    return reply.error;
}

async function loginError(npid, password) {
    const client = await connect();
    const reply = await client.request(Command.Login, loginPayload({ npid, password }));
    client.close();
    return reply.error;
}

async function withSecretKey(key, fn) {
    const stub = hubStub();
    await runInDurableObject(stub, (hub) => {
        hub.config.registrationSecretKey = key;
    });
    try {
        await fn();
    } finally {
        await runInDurableObject(stub, (hub) => {
            hub.config.registrationSecretKey = "";
        });
    }
}

describe("Create", () => {
    it("creates the account with shadNet's columns and defaults", async () => {
        const npid = uniqueName("New_");
        const client = await connect();
        await createAccount(client, { npid, email: ` ${npid}@Example.COM` });
        client.close();
        const [row] = await sql(
            `SELECT a.*, t.creation, t.last_login FROM account a JOIN account_timestamp t USING(user_id) WHERE username=?`,
            npid,
        );
        expect(row.email).toBe(` ${npid}@Example.COM`);
        expect(row.email_check).toBe(`${npid}@example.com`.toLowerCase());
        expect(row.avatar_url).toBe("https://shadps4.net/shad_net/assets/avatar/default_01.png");
        expect(new Uint8Array(row.salt).length).toBe(64);
        expect(new Uint8Array(row.hash).length).toBe(32);
        expect(row.token).toMatch(/^[A-Za-z0-9]{16}$/);
        expect([row.admin, row.stat_agent, row.banned]).toEqual([0, 0, 0]);
        expect(Math.abs(row.creation - Date.now() / 1000)).toBeLessThan(60);
        expect(row.last_login).toBeNull();
    });

    it("keeps a given avatar URL", async () => {
        const npid = uniqueName();
        const client = await connect();
        await createAccount(client, { npid, avatarUrl: "https://example.com/a.png" });
        client.close();
        const [row] = await sql("SELECT avatar_url FROM account WHERE username=?", npid);
        expect(row.avatar_url).toBe("https://example.com/a.png");
    });

    it("rejects invalid npids with InvalidInput", async () => {
        for (const npid of ["ab", "x".repeat(17), "bad name", "bad.name", "DeletedUser", "😀😀😀"]) {
            expect(await createError({ npid, password: "pw", email: `${uniqueName()}@example.com` }), npid).toBe(
                ErrorType.InvalidInput,
            );
        }
    });

    it("accepts letters and digits beyond ASCII", async () => {
        const npid = `Àé_${uniqueName()}`.slice(0, 16);
        expect(await createError({ npid, password: "pw", email: `${uniqueName()}@example.com` })).toBe(ErrorType.NoError);
    });

    it("rejects an empty password or e-mail with InvalidInput", async () => {
        expect(await createError({ npid: uniqueName(), email: `${uniqueName()}@example.com` })).toBe(ErrorType.InvalidInput);
        expect(await createError({ npid: uniqueName(), password: "pw" })).toBe(ErrorType.InvalidInput);
    });

    it("rejects a malformed e-mail with CreationError", async () => {
        expect(await createError({ npid: uniqueName(), password: "pw", email: "no-at-sign.com" })).toBe(ErrorType.CreationError);
        expect(await createError({ npid: uniqueName(), password: "pw", email: "nodot@localhost" })).toBe(ErrorType.CreationError);
    });

    it("rejects a username taken in any casing", async () => {
        const account = await newAccount();
        expect(
            await createError({ npid: account.npid.toUpperCase(), password: "pw", email: `${uniqueName()}@example.com` }),
        ).toBe(ErrorType.CreationExistingUsername);
    });

    it("rejects an e-mail taken in any casing", async () => {
        const account = await newAccount();
        expect(await createError({ npid: uniqueName(), password: "pw", email: account.email.toUpperCase() })).toBe(
            ErrorType.CreationExistingEmail,
        );
    });

    it("needs the registration key when one is set", async () => {
        await withSecretKey("s3cret", async () => {
            const base = () => ({ npid: uniqueName(), password: "pw", email: `${uniqueName()}@example.com` });
            expect(await createError(base())).toBe(ErrorType.Unauthorized);
            expect(await createError({ ...base(), secretKey: "wrong" })).toBe(ErrorType.Unauthorized);
            // The key is checked before the npid, as in shadNet.
            expect(await createError({ ...base(), npid: "x", secretKey: "wrong" })).toBe(ErrorType.Unauthorized);
            expect(await createError({ ...base(), secretKey: "s3cret" })).toBe(ErrorType.NoError);
        });
    });

    it("replies Malformed and closes on a bad payload", async () => {
        const client = await connect();
        const reply = await client.request(Command.Create, new Uint8Array([2, 0, 0, 0, 0x0a, 0x05]));
        expect(reply.error).toBe(ErrorType.Malformed);
        expect(await client.next()).toBeNull();
    });

    it("replies Malformed to a string that is not UTF-8", async () => {
        const client = await connect();
        const reply = await client.request(Command.Create, new Uint8Array([4, 0, 0, 0, 0x0a, 0x02, 0xc3, 0x28]));
        expect(reply.error).toBe(ErrorType.Malformed);
    });
});

describe("Login", () => {
    it("signs in, replies with LoginReply and updates last_login", async () => {
        const account = await newAccount();
        const { client, reply } = await loggedIn(account);
        const body = decodeBody(shadnet.LoginReply, reply);
        const [row] = await sql(
            "SELECT a.user_id, t.last_login FROM account a JOIN account_timestamp t USING(user_id) WHERE username=?",
            account.npid,
        );
        expect(Number(body.userId)).toBe(row.user_id);
        expect(body.avatarUrl).toBe("https://shadps4.net/shad_net/assets/avatar/default_01.png");
        expect(body.friends).toEqual([]);
        expect(Math.abs(row.last_login - Date.now() / 1000)).toBeLessThan(60);
        client.close();
    });

    it("rejects a wrong password", async () => {
        const account = await newAccount();
        expect(await loginError(account.npid, "nope")).toBe(ErrorType.LoginInvalidPassword);
        expect(await loginError(account.npid, "")).toBe(ErrorType.LoginInvalidPassword);
    });

    it("rejects an unknown user and a different casing with LoginInvalidPassword", async () => {
        const account = await newAccount();
        expect(await loginError(uniqueName("nobody"), "pw")).toBe(ErrorType.LoginInvalidPassword);
        expect(await loginError(account.npid.toUpperCase(), account.password)).toBe(ErrorType.LoginInvalidPassword);
    });

    it("rejects a banned account with LoginError", async () => {
        const account = await newAccount();
        await sql("UPDATE account SET banned=1 WHERE username=?", account.npid);
        expect(await loginError(account.npid, account.password)).toBe(ErrorType.LoginError);
    });

    it("refuses a second socket while signed in, and accepts it after the first closes", async () => {
        const account = await newAccount();
        const { client: first } = await loggedIn(account);
        expect(await loginError(account.npid, account.password)).toBe(ErrorType.LoginAlreadyLoggedIn);

        first.close();
        await first.closed;
        // The close reaches the object asynchronously.
        let error;
        for (let i = 0; i < 50; i++) {
            error = await loginError(account.npid, account.password);
            if (error !== ErrorType.LoginAlreadyLoggedIn) break;
            await new Promise((r) => setTimeout(r, 20));
        }
        expect(error).toBe(ErrorType.NoError);
    });

    it("lets a login from the same address replace a session left behind", async () => {
        const account = await newAccount();
        const home = { "CF-Connecting-IP": "203.0.113.7" };
        const game = { titleId: "CUSA11182_00" };

        const launcher = await signIn(account, {}, home);
        const relaunched = await signIn(account, {}, home);
        await launcher.closed;

        const playing = await signIn(account, game, home);
        await relaunched.closed;

        // The launcher never signs the player's own game out, and nobody does from elsewhere.
        const again = await connect(home);
        expect((await again.request(Command.Login, loginPayload({ npid: account.npid, password: account.password }))).error).toBe(
            ErrorType.LoginAlreadyLoggedIn,
        );
        const elsewhere = await connect({ "CF-Connecting-IP": "198.51.100.9" });
        expect(
            (await elsewhere.request(Command.Login, loginPayload({ npid: account.npid, password: account.password, ...game }))).error,
        ).toBe(ErrorType.LoginAlreadyLoggedIn);

        const restarted = await signIn(account, game, home);
        await playing.closed;
        const reasons = await sql("SELECT reason FROM session_log WHERE user_id=? ORDER BY rowid", (await userIdOf(account.npid)));
        expect(reasons.map((r) => r.reason)).toEqual(["takeover", "takeover", "takeover"]);
        for (const c of [again, elsewhere, restarted]) c.close();
    });

    it("refuses logging in twice on the same socket", async () => {
        const account = await newAccount();
        const { client } = await loggedIn(account);
        const reply = await client.request(Command.Login, loginPayload({ npid: account.npid, password: account.password }));
        expect(reply.error).toBe(ErrorType.LoginAlreadyLoggedIn);
        client.close();
    });

    it("returns the friends lists from the friendship table", async () => {
        const me = await newAccount();
        const mutual = await newAccount();
        const sent = await newAccount();
        const received = await newAccount();
        const blocked = await newAccount();
        const ids = {};
        for (const a of [me, mutual, sent, received, blocked]) {
            ids[a.npid] = (await sql("SELECT user_id FROM account WHERE username=?", a.npid))[0].user_id;
        }
        const relate = (other, statusMe, statusOther) => {
            const [a, b] = [ids[me.npid], ids[other.npid]];
            return a < b
                ? sql("INSERT INTO friendship VALUES(?,?,?,?)", a, b, statusMe, statusOther)
                : sql("INSERT INTO friendship VALUES(?,?,?,?)", b, a, statusOther, statusMe);
        };
        await relate(mutual, 1, 1);
        await relate(sent, 1, 0);
        await relate(received, 0, 1);
        await relate(blocked, 2, 0);

        const { client: friendSocket } = await loggedIn(mutual);
        const { client, reply } = await loggedIn(me);
        const body = decodeBody(shadnet.LoginReply, reply);
        expect(body.friends.map((f) => ({ npid: f.npid, online: f.online }))).toEqual([{ npid: mutual.npid, online: true }]);
        expect(body.friendRequestsSent).toEqual([sent.npid]);
        expect(body.friendRequestsReceived).toEqual([received.npid]);
        expect(body.blocked).toEqual([blocked.npid]);
        client.close();
        friendSocket.close();
    });

    it("reports a friend with Appear-Offline as offline", async () => {
        const me = await newAccount();
        const friend = await newAccount();
        const [a] = await sql("SELECT user_id FROM account WHERE username=?", me.npid);
        const [b] = await sql("SELECT user_id FROM account WHERE username=?", friend.npid);
        await sql("INSERT INTO friendship VALUES(?,?,1,1)", Math.min(a.user_id, b.user_id), Math.max(a.user_id, b.user_id));

        const friendSocket = await connect();
        await friendSocket.request(
            Command.Login,
            loginPayload({ npid: friend.npid, password: friend.password, appearOffline: true }),
        );
        const { client, reply } = await loggedIn(me);
        expect(decodeBody(shadnet.LoginReply, reply).friends[0].online).toBe(false);
        client.close();
        friendSocket.close();
    });
});

describe("after login", () => {
    it("GetServerFeatures reports matchmaking and trophies on", async () => {
        const { client } = await loggedIn(await newAccount());
        const reply = await client.request(Command.GetServerFeatures, new Uint8Array(0));
        expect(reply.error).toBe(ErrorType.NoError);
        const body = decodeBody(shadnet.ServerFeaturesReply, reply);
        expect(body.matching2Enabled).toBe(true);
        expect(body.trophiesEnabled).toBe(true);
        client.close();
    });

    it("SetClientVersion stores the simplified version", async () => {
        const account = await newAccount();
        const { client } = await loggedIn(account);
        const payload = (version) => protoPayload(shadnet.SetClientVersionRequest, { version });
        let reply = await client.request(Command.SetClientVersion, payload("  shadPS4\t 0.9.1\u0007 FZH  "));
        expect(reply.error).toBe(ErrorType.NoError);
        let [row] = await sql("SELECT client_version, client_version_at FROM account WHERE username=?", account.npid);
        expect(row.client_version).toBe("shadPS4 0.9.1 FZH");
        expect(row.client_version_at).toBeGreaterThan(0);

        reply = await client.request(Command.SetClientVersion, payload("v".repeat(300)));
        expect(reply.error).toBe(ErrorType.NoError);
        [row] = await sql("SELECT client_version FROM account WHERE username=?", account.npid);
        expect(row.client_version).toBe("v".repeat(255) + "…");

        reply = await client.request(Command.SetClientVersion, payload(""));
        [row] = await sql("SELECT client_version, client_version_at FROM account WHERE username=?", account.npid);
        expect(row).toEqual({ client_version: null, client_version_at: null });
        client.close();
    });
});

describe("Delete", () => {
    it("deletes the signed-in account and closes the socket", async () => {
        const account = await newAccount();
        const { client } = await loggedIn(account);
        const reply = await client.request(Command.Delete, cstrings(account.npid, account.password));
        expect(reply.error).toBe(ErrorType.NoError);
        expect(await client.next()).toBeNull();
        expect(await sql("SELECT * FROM account WHERE username=?", account.npid)).toEqual([]);
        expect(await loginError(account.npid, account.password)).toBe(ErrorType.LoginInvalidPassword);
    });

    it("removes the account's friendships and timestamps", async () => {
        const a = await newAccount();
        const b = await newAccount();
        const [ra] = await sql("SELECT user_id FROM account WHERE username=?", a.npid);
        const [rb] = await sql("SELECT user_id FROM account WHERE username=?", b.npid);
        await sql("INSERT INTO friendship VALUES(?,?,1,1)", Math.min(ra.user_id, rb.user_id), Math.max(ra.user_id, rb.user_id));
        const { client } = await loggedIn(a);
        await client.request(Command.Delete, cstrings(a.npid, a.password));
        expect(await sql("SELECT * FROM friendship WHERE user_id_1=? OR user_id_2=?", ra.user_id, ra.user_id)).toEqual([]);
        expect(await sql("SELECT * FROM account_timestamp WHERE user_id=?", ra.user_id)).toEqual([]);
    });

    it("rejects wrong credentials, another user's account and a bad payload", async () => {
        const mine = await newAccount();
        const other = await newAccount();
        const { client } = await loggedIn(mine);
        expect((await client.request(Command.Delete, cstrings(mine.npid, "wrong"))).error).toBe(ErrorType.LoginInvalidPassword);
        expect((await client.request(Command.Delete, cstrings(other.npid, other.password))).error).toBe(ErrorType.Unauthorized);
        expect((await client.request(Command.Delete, cstrings(mine.npid, ""))).error).toBe(ErrorType.Malformed);
        expect(await client.next()).toBeNull();
    });

    it("lets an admin delete another account and drops its socket", async () => {
        const admin = await newAccount();
        const victim = await newAccount();
        await sql("UPDATE account SET admin=1 WHERE username=?", admin.npid);
        const { client: victimSocket } = await loggedIn(victim);
        const { client } = await loggedIn(admin);
        const reply = await client.request(Command.Delete, cstrings(victim.npid, victim.password));
        expect(reply.error).toBe(ErrorType.NoError);
        expect(await victimSocket.next()).toBeNull();
        expect(await client.next()).toBeNull();
        expect(await sql("SELECT * FROM account WHERE username=?", victim.npid)).toEqual([]);
    });
});
