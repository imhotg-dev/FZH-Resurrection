import { describe, expect, it } from "vitest";
import { Command, ErrorType, Notification } from "../src/protocol.js";
import { decodeBody, protoPayload, shadnet, uniqueName } from "./client.js";
import {
    call,
    closeAll,
    connect,
    errorOf,
    expectNotification,
    expectQuiet,
    expectWebApiPush,
    loginPayload,
    newAccount,
    ok,
    signIn,
    sql,
    userIdOf,
    waitOffline,
} from "./helpers.js";

const FRIEND = "np:service:friendlist:friend";
const BLOCK = "np:service:blocklist";
const ONLINE = "np:service:presence:onlineStatus";

const friendCmd = (client, command, npid) => call(client, command, shadnet.FriendCommandRequest, { npid });

async function rel(a, b) {
    const [ia, ib] = [await userIdOf(a.npid), await userIdOf(b.npid)];
    const rows = await sql(
        "SELECT status_user_1 AS s1, status_user_2 AS s2 FROM friendship WHERE user_id_1=? AND user_id_2=?",
        Math.min(ia, ib),
        Math.max(ia, ib),
    );
    if (rows.length === 0) return null;
    return ia < ib ? [rows[0].s1, rows[0].s2] : [rows[0].s2, rows[0].s1];
}

async function loginReply(account) {
    const client = await connect();
    const reply = await client.request(Command.Login, loginPayload({ npid: account.npid, password: account.password }));
    expect(reply.error).toBe(ErrorType.NoError);
    return { client, body: decodeBody(shadnet.LoginReply, reply) };
}

async function makeFriends(a, b) {
    const [ca, cb] = [await signIn(a), await signIn(b)];
    expect((await friendCmd(ca, Command.AddFriend, b.npid)).error).toBe(ErrorType.NoError);
    expect((await friendCmd(cb, Command.AddFriend, a.npid)).error).toBe(ErrorType.NoError);
    closeAll(ca, cb);
    await waitOffline(a.npid);
    await waitOffline(b.npid);
}

describe("friend requests", () => {
    it("sends FriendQuery to the target, then FriendNew to both when accepted", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const [ia, ib] = [await userIdOf(a.npid), await userIdOf(b.npid)];
        const ca = await signIn(a);
        const cb = await signIn(b);

        expect((await friendCmd(ca, Command.AddFriend, b.npid)).error).toBe(ErrorType.NoError);
        const query = await expectNotification(cb, Notification.FriendQuery, shadnet.NotifyFriendQuery);
        expect(query.body.fromNpid).toBe(a.npid);
        const push = await expectWebApiPush(cb);
        expect(push.push).toEqual({
            serviceName: "",
            serviceLabel: 0,
            dataType: FRIEND,
            data: new Uint8Array(0),
            fromNpid: "",
            toNpid: b.npid,
            extd: [],
            fromAccountId: 0,
            toAccountId: ib,
        });
        await expectQuiet(ca);
        expect(await rel(a, b)).toEqual([1, 0]);

        // Accepting: the acceptor's own FriendNew is written before its reply, the WebApi push after.
        const accept = await friendCmd(cb, Command.AddFriend, a.npid.toUpperCase());
        expect(accept.error).toBe(ErrorType.NoError);
        const selfNew = await expectNotification(cb, Notification.FriendNew, shadnet.NotifyFriendNew);
        expect(selfNew.body).toMatchObject({ npid: a.npid.toUpperCase(), online: true });
        expect(selfNew.seq).toBeLessThan(accept.seq);
        const selfPush = await expectWebApiPush(cb);
        expect(selfPush.seq).toBeGreaterThan(accept.seq);
        expect(selfPush.push).toMatchObject({
            dataType: FRIEND,
            fromNpid: "",
            toNpid: b.npid,
            toAccountId: ib,
            extd: [
                ["trigger", `{"event":"add","friend":"${a.npid.toUpperCase()}"}`],
                ["additionalTrigger", `{"event":"add","friendAccountId":"${ia}"}`],
            ],
        });

        const otherNew = await expectNotification(ca, Notification.FriendNew, shadnet.NotifyFriendNew);
        expect(otherNew.body).toMatchObject({ npid: b.npid, online: true });
        const otherPush = await expectWebApiPush(ca);
        expect(otherPush.push).toMatchObject({
            // The spelling of the request, as in shadNet.
            toNpid: a.npid.toUpperCase(),
            toAccountId: ia,
            extd: [
                ["trigger", `{"event":"add","friend":"${b.npid}"}`],
                ["additionalTrigger", `{"event":"add","friendAccountId":"${ib}"}`],
            ],
        });
        expect(await rel(a, b)).toEqual([1, 1]);
        closeAll(ca, cb);
    });

    it("tells the acceptor whether the requester is online", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const ca = await signIn(a);
        await friendCmd(ca, Command.AddFriend, b.npid);
        ca.close();
        await waitOffline(a.npid);

        const cb = await signIn(b);
        expect((await friendCmd(cb, Command.AddFriend, a.npid)).error).toBe(ErrorType.NoError);
        const n = await expectNotification(cb, Notification.FriendNew, shadnet.NotifyFriendNew);
        expect(n.body.npid).toBe(a.npid);
        expect(n.body.online).toBe(false);
        cb.close();
    });

    it("lists requests and friends in LoginReply", async () => {
        const [a, b, c] = [await newAccount(), await newAccount(), await newAccount()];
        await makeFriends(a, b);
        const ca = await signIn(a);
        await friendCmd(ca, Command.AddFriend, c.npid);
        ca.close();
        await ca.closed;

        const { client: la, body } = await loginReply(a);
        expect(body.friends.map((f) => f.npid)).toEqual([b.npid]);
        expect(body.friendRequestsSent).toEqual([c.npid]);
        const { client: lc, body: bodyC } = await loginReply(c);
        expect(bodyC.friendRequestsReceived).toEqual([a.npid]);
        closeAll(la, lc);
    });

    it("answers each AddFriend error", async () => {
        const [a, b, c] = [await newAccount(), await newAccount(), await newAccount()];
        const ca = await signIn(a);
        expect((await friendCmd(ca, Command.AddFriend, uniqueName("ghost"))).error).toBe(ErrorType.NotFound);
        expect((await friendCmd(ca, Command.AddFriend, a.npid.toLowerCase())).error).toBe(ErrorType.InvalidInput);
        expect((await friendCmd(ca, Command.AddFriend, b.npid)).error).toBe(ErrorType.NoError);
        expect((await friendCmd(ca, Command.AddFriend, b.npid)).error).toBe(ErrorType.AlreadyFriend);
        expect((await friendCmd(ca, Command.AddBlock, c.npid)).error).toBe(ErrorType.NoError);
        expect((await friendCmd(ca, Command.AddFriend, c.npid)).error).toBe(ErrorType.Blocked);
        const cc = await signIn(c);
        expect((await friendCmd(cc, Command.AddFriend, a.npid)).error).toBe(ErrorType.Blocked);
        expect((await ca.request(Command.AddFriend, new Uint8Array([5, 0, 0, 0, 0x0a]))).error).toBe(ErrorType.Malformed);
        expect(await ca.next()).toBeNull();
        cc.close();
    });
});

describe("RemoveFriend", () => {
    it("sends FriendLost to both sides and deletes the row", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const [ia, ib] = [await userIdOf(a.npid), await userIdOf(b.npid)];
        await makeFriends(a, b);
        const ca = await signIn(a);
        const cb = await signIn(b);
        await expectNotification(ca, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        await expectWebApiPush(ca);

        const r = await friendCmd(ca, Command.RemoveFriend, b.npid);
        expect(r.error).toBe(ErrorType.NoError);
        const self = await expectNotification(ca, Notification.FriendLost, shadnet.NotifyFriendLost);
        expect(self.body.npid).toBe(b.npid);
        expect(self.seq).toBeLessThan(r.seq);
        expect((await expectWebApiPush(ca)).push).toMatchObject({
            dataType: FRIEND,
            toNpid: a.npid,
            extd: [
                ["trigger", `{"event":"remove","friend":"${b.npid}"}`],
                ["additionalTrigger", `{"event":"remove","friendAccountId":"${ib}"}`],
            ],
        });
        expect((await expectNotification(cb, Notification.FriendLost, shadnet.NotifyFriendLost)).body.npid).toBe(a.npid);
        expect((await expectWebApiPush(cb)).push).toMatchObject({
            toNpid: b.npid,
            toAccountId: ib,
            extd: [
                ["trigger", `{"event":"remove","friend":"${a.npid}"}`],
                ["additionalTrigger", `{"event":"remove","friendAccountId":"${ia}"}`],
            ],
        });
        expect(await rel(a, b)).toBeNull();
        expect((await friendCmd(ca, Command.RemoveFriend, b.npid)).error).toBe(ErrorType.NotFound);
        expect((await friendCmd(ca, Command.RemoveFriend, uniqueName("ghost"))).error).toBe(ErrorType.NotFound);
        expect((await friendCmd(ca, Command.RemoveFriend, a.npid)).error).toBe(ErrorType.InvalidInput);
        closeAll(ca, cb);
    });

    it("withdraws a pending request and keeps a block", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const ca = await signIn(a);
        await friendCmd(ca, Command.AddFriend, b.npid);
        expect((await friendCmd(ca, Command.RemoveFriend, b.npid)).error).toBe(ErrorType.NoError);
        expect(await rel(a, b)).toBeNull();

        const cb = await signIn(b);
        await friendCmd(ca, Command.AddFriend, b.npid);
        expect((await friendCmd(cb, Command.RemoveFriend, a.npid)).error).toBe(ErrorType.NoError);
        expect(await rel(a, b)).toBeNull();

        // Blocking drops the other side's pending request too.
        await friendCmd(ca, Command.AddFriend, b.npid);
        await friendCmd(cb, Command.AddBlock, a.npid);
        expect(await rel(a, b)).toEqual([0, 2]);
        expect((await friendCmd(cb, Command.RemoveFriend, a.npid)).error).toBe(ErrorType.NotFound);
        closeAll(ca, cb);
    });
});

describe("blocks", () => {
    it("blocking a friend ends the friendship on both sides", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const ia = await userIdOf(a.npid);
        await makeFriends(a, b);
        const cb = await signIn(b);
        const ca = await signIn(a);
        const r = await friendCmd(ca, Command.AddBlock, b.npid);
        expect(r.error).toBe(ErrorType.NoError);
        const lost = await expectNotification(ca, Notification.FriendLost, shadnet.NotifyFriendLost);
        expect(lost.seq).toBeLessThan(r.seq);
        expect((await expectWebApiPush(ca)).push.dataType).toBe(FRIEND);
        expect((await expectWebApiPush(ca)).push).toMatchObject({ dataType: BLOCK, toNpid: a.npid, toAccountId: ia, extd: [] });

        await expectNotification(cb, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        await expectWebApiPush(cb);
        expect((await expectNotification(cb, Notification.FriendLost, shadnet.NotifyFriendLost)).body.npid).toBe(a.npid);
        expect((await expectWebApiPush(cb)).push.dataType).toBe(FRIEND);
        await expectQuiet(cb);
        expect(await rel(a, b)).toEqual([2, 0]);

        ca.close();
        await waitOffline(a.npid);
        const { client: la, body } = await loginReply(a);
        expect(body.friends).toEqual([]);
        expect(body.blocked).toEqual([b.npid]);
        closeAll(cb, la);
    });

    it("blocking a stranger only pushes the block list change", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const ca = await signIn(a);
        const cb = await signIn(b);
        const r = await friendCmd(ca, Command.AddBlock, b.npid);
        expect(r.error).toBe(ErrorType.NoError);
        const push = await expectWebApiPush(ca);
        expect(push.seq).toBeGreaterThan(r.seq);
        expect(push.push.dataType).toBe(BLOCK);
        await expectQuiet(ca);
        await expectQuiet(cb);
        expect((await friendCmd(ca, Command.AddBlock, b.npid)).error).toBe(ErrorType.NoError);
        expect(await rel(a, b)).toEqual([2, 0]);
        closeAll(ca, cb);
    });

    it("RemoveBlock clears the flag, deletes an empty row and answers its errors", async () => {
        const [a, b, c] = [await newAccount(), await newAccount(), await newAccount()];
        const ca = await signIn(a);
        expect((await friendCmd(ca, Command.RemoveBlock, b.npid)).error).toBe(ErrorType.NotFound);
        await friendCmd(ca, Command.AddFriend, b.npid);
        expect((await friendCmd(ca, Command.RemoveBlock, b.npid)).error).toBe(ErrorType.NotFound);
        await friendCmd(ca, Command.AddBlock, b.npid);
        expect(await rel(a, b)).toEqual([2, 0]);
        ca.notifications.length = 0;
        const r = await friendCmd(ca, Command.RemoveBlock, b.npid);
        expect(r.error).toBe(ErrorType.NoError);
        expect((await expectWebApiPush(ca)).push.dataType).toBe(BLOCK);
        expect(await rel(a, b)).toBeNull();

        const cc = await signIn(c);
        await friendCmd(cc, Command.AddBlock, a.npid);
        await friendCmd(ca, Command.AddBlock, c.npid);
        expect(await rel(a, c)).toEqual([2, 2]);
        await friendCmd(ca, Command.RemoveBlock, c.npid);
        expect(await rel(a, c)).toEqual([0, 2]);
        expect((await friendCmd(ca, Command.RemoveBlock, uniqueName("ghost"))).error).toBe(ErrorType.NotFound);
        expect((await friendCmd(ca, Command.RemoveBlock, a.npid)).error).toBe(ErrorType.InvalidInput);
        closeAll(ca, cc);
    });
});

describe("presence", () => {
    it("sends FriendStatus and onlineStatus at login and at disconnect", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        const [ia, ib] = [await userIdOf(a.npid), await userIdOf(b.npid)];
        await makeFriends(a, b);
        const ca = await signIn(a);

        const before = Date.now();
        const cb = await signIn(b);
        const on = await expectNotification(ca, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        expect(on.body.npid).toBe(b.npid);
        expect(on.body.online).toBe(true);
        const ms = Number(BigInt(on.body.timestamp.toString()) / 1000000n);
        expect(ms).toBeGreaterThanOrEqual(before - 1000);
        expect(ms).toBeLessThanOrEqual(Date.now() + 1000);
        expect((await expectWebApiPush(ca)).push).toEqual({
            serviceName: "",
            serviceLabel: 0,
            dataType: ONLINE,
            data: new Uint8Array(0),
            fromNpid: b.npid,
            toNpid: a.npid,
            extd: [],
            fromAccountId: ib,
            toAccountId: ia,
        });
        await expectQuiet(cb);

        cb.close();
        const off = await expectNotification(ca, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        expect(off.body).toMatchObject({ npid: b.npid, online: false });
        expect((await expectWebApiPush(ca)).push).toMatchObject({ dataType: ONLINE, fromNpid: b.npid, toNpid: a.npid });
        await expectQuiet(ca);
        ca.close();
    });

    it("stays silent for Appear-Offline, and toggling it looks like a sign-in or a sign-out", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        await makeFriends(a, b);
        const ca = await signIn(a);
        const cb = await signIn(b, { appearOffline: true });
        await expectQuiet(ca);

        const setOffline = (v) => call(cb, Command.SetAppearOffline, shadnet.SetAppearOfflineRequest, { appearOffline: v });
        expect((await setOffline(false)).error).toBe(ErrorType.NoError);
        expect((await expectNotification(ca, Notification.FriendStatus, shadnet.NotifyFriendStatus)).body).toMatchObject({ npid: b.npid, online: true });
        expect((await expectWebApiPush(ca)).push).toMatchObject({ dataType: ONLINE, fromNpid: b.npid, toNpid: a.npid });
        await expectQuiet(ca);
        expect((await setOffline(false)).error).toBe(ErrorType.NoError);
        await expectQuiet(ca);

        expect((await setOffline(true)).error).toBe(ErrorType.NoError);
        expect((await expectNotification(ca, Notification.FriendStatus, shadnet.NotifyFriendStatus)).body).toMatchObject({ npid: b.npid, online: false });
        expect((await expectWebApiPush(ca)).push.dataType).toBe(ONLINE);
        await expectQuiet(ca);

        cb.close();
        await waitOffline(b.npid);
        await expectQuiet(ca);
        ca.close();
    });

    it("reports Appear-Offline set mid-session in a friend's LoginReply", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        await makeFriends(a, b);
        const cb = await signIn(b);
        await ok(cb, Command.SetAppearOffline, shadnet.SetAppearOfflineRequest, { appearOffline: true });
        const { client: la, body } = await loginReply(a);
        expect(body.friends).toEqual([expect.objectContaining({ npid: b.npid, online: false })]);
        closeAll(la, cb);
    });
});

describe("LookupOnlineId", () => {
    it("resolves any casing to the account id and stored npid", async () => {
        const a = await newAccount();
        const ia = await userIdOf(a.npid);
        const ca = await signIn(a);
        const body = await ok(
            ca,
            Command.LookupOnlineId,
            shadnet.LookupOnlineIdRequest,
            { npid: a.npid.toUpperCase() },
            shadnet.LookupOnlineIdReply,
        );
        expect(Number(body.accountId)).toBe(ia);
        expect(body.npid).toBe(a.npid);
        expect(await errorOf(ca, Command.LookupOnlineId, shadnet.LookupOnlineIdRequest, { npid: uniqueName("ghost") })).toBe(
            ErrorType.NotFound,
        );
        expect(await errorOf(ca, Command.LookupOnlineId, shadnet.LookupOnlineIdRequest, { npid: "a b" })).toBe(ErrorType.InvalidInput);
        expect((await ca.request(Command.LookupOnlineId, protoPayload(shadnet.LookupOnlineIdRequest, {}))).error).toBe(
            ErrorType.InvalidInput,
        );
        ca.close();
    });
});
