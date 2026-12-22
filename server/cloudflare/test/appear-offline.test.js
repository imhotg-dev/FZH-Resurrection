import { exports } from "cloudflare:workers";
import { afterEach, describe, expect, it } from "vitest";
import { Command, ErrorType, Notification } from "../src/protocol.js";
import { decodeBody, shadnet } from "./client.js";
import { call, closeAll, connect, expectNotification, expectQuiet, expectWebApiPush, loginPayload, newAccount, ok, signIn, userIdOf, waitOffline } from "./helpers.js";
import { api, multipart } from "./http-helpers.js";
import { createRoom, joinRoom, newTitle, player as roomPlayer } from "./matching-helpers.js";
import { makeFriends, newComId, okCom, player } from "./storage-helpers.js";

// What friends learn about a player that appears offline, path by path. `hidden` is that player.

const clients = [];
afterEach(() => closeAll(...clients.splice(0)));

const keep = (...c) => {
    clients.push(...c);
    return c;
};

async function hiddenAndFriend() {
    const [hidden, friend] = keep(await player({ appearOffline: true }), await player());
    await makeFriends(hidden, friend);
    return [hidden, friend];
}

const toggle = (client, appearOffline) => ok(client, Command.SetAppearOffline, shadnet.SetAppearOfflineRequest, { appearOffline });

// Both play the same game: the server learns it from the first command with a communication id.
async function sameGame(...players) {
    const comId = newComId();
    for (const p of players) await okCom(p, Command.TssGetData, comId, shadnet.TssGetDataRequest, { slotId: 0 });
}

async function createSession(client, fields = {}) {
    const request = { sessionType: "owner-migration", sessionPrivacy: "private", sessionMaxUser: 4, availablePlatforms: ["PS4"], ...fields };
    const r = await api(client, "POST", "/v1/sessions", multipart([["session-request", JSON.stringify(request)], ["session-data", "D"]]));
    expect(r.status, r.text).toBe(200);
    return r.json.sessionId;
}

async function invite(from, to, sessionId) {
    const r = await api(from, "POST", `/v1/sessions/${sessionId}/invitations`, multipart([["invitation-request", JSON.stringify({ to: [to.npid] })]]));
    expect(r.status, r.text).toBe(204);
    const { push } = await expectWebApiPush(to);
    expect(push).toMatchObject({ serviceName: "sessionInvitation", dataType: "np:service:invitation", fromNpid: from.npid, toNpid: to.npid });
    return Object.fromEntries(push.extd).invitationId;
}

async function friendStatus(client) {
    const { body } = await expectNotification(client, Notification.FriendStatus, shadnet.NotifyFriendStatus);
    expect((await expectWebApiPush(client)).push.dataType).toBe("np:service:presence:onlineStatus");
    return { npid: body.npid, online: body.online };
}

const LIST = "/v1/users/me/friendList?friendStatus=friend&presenceType=primary&presenceDetail=true";
const OFFLINE = { onlineStatus: "offline", primaryInfo: { onlineStatus: "offline" } };

describe("signing in and out", () => {
    it("says nothing to friends, whose own sign-ins the player still hears", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        await makeFriends({ userId: await userIdOf(a.npid) }, { userId: await userIdOf(b.npid) });
        const [friend] = keep(await signIn(b));
        // The launcher signs in, hands over to the game, and signs in again.
        for (const titleId of ["", "CUSA11182_00", ""]) {
            const [hidden] = keep(await signIn(a, { appearOffline: true, titleId }));
            await expectQuiet(friend);
            hidden.close();
            await waitOffline(a.npid);
            await expectQuiet(friend);
        }
        const [hidden] = keep(await signIn(a, { appearOffline: true }));
        friend.close();
        expect(await friendStatus(hidden)).toEqual({ npid: b.npid, online: false });
        keep(await signIn(b));
        expect(await friendStatus(hidden)).toEqual({ npid: b.npid, online: true });
    });

    it("shows the player offline in a friend's LoginReply, and the friend online in the player's", async () => {
        const [a, b] = [await newAccount(), await newAccount()];
        await makeFriends({ userId: await userIdOf(a.npid) }, { userId: await userIdOf(b.npid) });
        const login = async (account, fields) => {
            const [client] = keep(await connect());
            return decodeBody(shadnet.LoginReply, await client.request(Command.Login, loginPayload({ npid: account.npid, password: account.password, ...fields })));
        };
        await login(a, { appearOffline: true });
        expect((await login(b)).friends).toEqual([expect.objectContaining({ npid: a.npid, online: false })]);
        clients[0].close();
        await waitOffline(a.npid);
        expect((await login(a, { appearOffline: true })).friends).toEqual([expect.objectContaining({ npid: b.npid, online: true })]);
    });
});

describe("the switch while signed in", () => {
    it("looks like a sign-out and a sign-in", async () => {
        const [a, friend] = keep(await player(), await player());
        await makeFriends(a, friend);
        await toggle(a, true);
        expect(await friendStatus(friend)).toEqual({ npid: a.npid, online: false });
        await toggle(a, true);
        await expectQuiet(friend);
        await toggle(a, false);
        expect(await friendStatus(friend)).toEqual({ npid: a.npid, online: true });
        await expectQuiet(friend);
    });
});

describe("a new friendship", () => {
    const add = (client, other) => call(client, Command.AddFriend, shadnet.FriendCommandRequest, { npid: other.npid });
    const friendNew = async (client) => {
        const { body } = await expectNotification(client, Notification.FriendNew, shadnet.NotifyFriendNew);
        return { npid: body.npid, online: body.online };
    };

    it("shows the player offline when they accept", async () => {
        const [hidden, other] = keep(await player({ appearOffline: true }), await player());
        expect((await add(other, hidden)).error).toBe(ErrorType.NoError);
        await expectNotification(hidden, Notification.FriendQuery, shadnet.NotifyFriendQuery);
        await expectWebApiPush(hidden);
        expect((await add(hidden, other)).error).toBe(ErrorType.NoError);
        expect(await friendNew(other)).toEqual({ npid: hidden.npid, online: false });
        expect(await friendNew(hidden)).toEqual({ npid: other.npid, online: true });
    });

    it("shows the player offline when they are accepted", async () => {
        const [hidden, other] = keep(await player({ appearOffline: true }), await player());
        expect((await add(hidden, other)).error).toBe(ErrorType.NoError);
        await expectNotification(other, Notification.FriendQuery, shadnet.NotifyFriendQuery);
        await expectWebApiPush(other);
        expect((await add(other, hidden)).error).toBe(ErrorType.NoError);
        expect(await friendNew(other)).toEqual({ npid: hidden.npid, online: false });
        expect(await friendNew(hidden)).toEqual({ npid: other.npid, online: true });
    });
});

describe("WebAPI presence", () => {
    it("is offline for a friend, in the same game too, and online for the player", async () => {
        const [hidden, friend] = await hiddenAndFriend();
        const check = async () => {
            expect((await api(friend, "GET", LIST)).json.friendList[0].presence).toEqual(OFFLINE);
            for (const filter of ["online", "incontext"]) {
                expect((await api(friend, "GET", `${LIST}&filter=${filter}`)).json.totalResults, filter).toBe(0);
            }
            expect((await api(friend, "GET", `/v1/users/${hidden.npid}/presence?type=primary&presenceDetail=true`)).json.presence).toEqual(OFFLINE);
            expect((await api(friend, "GET", `/v1/users/${hidden.npid}/presence?type=incontext`)).json.presence).toEqual({
                onlineStatus: "offline",
                incontextInfoList: [],
            });
            expect((await api(friend, "GET", `/v1/users/${hidden.npid}/profile?fields=presence`)).json.presence.primaryInfo).toEqual({
                onlineStatus: "offline",
            });
            expect((await api(hidden, "GET", LIST)).json.friendList[0].presence.onlineStatus).toBe("online");
            expect((await api(hidden, "GET", "/v1/users/me/presence?type=primary")).json.presence.onlineStatus).toBe("online");
            expect((await api(hidden, "GET", "/v1/users/me/profile?fields=presence")).json.presence.primaryInfo.onlineStatus).toBe("online");
        };
        await check();
        await sameGame(hidden, friend);
        await check();
    });

    it("keeps the game's rich presence to itself", async () => {
        const [hidden, friend] = await hiddenAndFriend();
        await sameGame(hidden, friend);
        const body = { gameStatus: "Match", gameData: "AAEC" };
        expect((await api(hidden, "PUT", "/v1/users/me/presence/inGamePresence?notificationWithData=true", { body })).status).toBe(204);
        expect((await api(hidden, "DELETE", "/v1/users/me/presence/gameData")).status).toBe(204);
        await expectQuiet(friend);
        const read = await api(friend, "GET", `/v1/users/${hidden.npid}/presence?type=platform&presenceDetail=true`);
        expect(read.text).not.toContain("Match");
        expect(read.json.presence.onlineStatus).toBe("offline");
    });
});

describe("WebAPI sessions", () => {
    it("do not name the player to a friend outside them", async () => {
        const [hidden, friend] = await hiddenAndFriend();
        const [third] = keep(await player());
        await makeFriends(third, friend);
        const own = await createSession(hidden, { sessionPrivacy: "public" });
        const listed = "/v1/users/me/friends/sessions?fields=sessionId,friends";
        expect((await api(friend, "GET", `/v1/users/${hidden.npid}/sessions`)).json.sessions).toEqual([]);
        expect((await api(friend, "GET", `/v1/users/@users/sessions?accountIds=${hidden.userId}`)).json.users).toEqual([]);
        expect((await api(friend, "GET", listed)).json.totalResults).toBe(0);

        // A friend that does not hide is in the same session: only that one is named.
        expect((await api(third, "POST", `/v1/sessions/${own}/members`)).status).toBe(204);
        const named = { onlineId: third.npid, accountId: String(third.userId), platform: "PS4" };
        expect((await api(friend, "GET", listed)).json.sessions).toEqual([{ sessionId: own, friends: [named] }]);
        const member = { accountId: String(third.userId), onlineId: third.npid, platform: "PS4" };
        expect((await api(friend, "GET", `/v1/sessions/${own}/members`)).json.members).toEqual([member]);
        expect((await api(friend, "GET", `/v1/sessions/${own}?fields=members`)).json.members).toEqual([member]);

        // Inside it the friend sees everybody.
        expect((await api(friend, "POST", `/v1/sessions/${own}/members`)).status).toBe(204);
        expect((await api(friend, "GET", `/v1/sessions/${own}/members`)).json.members.map((m) => m.onlineId)).toEqual([
            hidden.npid,
            third.npid,
            friend.npid,
        ]);
        expect((await api(friend, "GET", `/v1/users/${hidden.npid}/sessions`)).json.sessions).toHaveLength(1);
        expect((await api(hidden, "GET", "/v1/users/me/sessions")).json.sessions).toHaveLength(1);
    });
});

describe("invitations", () => {
    it("reach a player that appears offline, who can join", async () => {
        const [hidden, friend] = await hiddenAndFriend();
        const id = await createSession(friend);
        const invitationId = await invite(friend, hidden, id);
        expect((await api(hidden, "GET", "/v1/users/me/invitations?fields=sessionId,fromUser")).json.invitations).toEqual([
            { invitationId, usedFlag: false, sessionId: id, fromUser: { onlineId: friend.npid, accountId: String(friend.userId) } },
        ]);
        expect((await api(hidden, "GET", `/v1/users/me/invitations/${invitationId}/invitationData`)).text).toBe("D");
        expect((await api(hidden, "POST", `/v1/sessions/${id}/members`)).status).toBe(204);
        expect((await api(friend, "GET", `/v1/sessions/${id}/members`)).json.members).toHaveLength(2);
    });

    it("leave a player that appears offline, and the friend can join", async () => {
        const [hidden, friend] = await hiddenAndFriend();
        const id = await createSession(hidden);
        const invitationId = await invite(hidden, friend, id);
        const got = await api(friend, "GET", `/v1/users/me/invitations/${invitationId}?fields=@default,session,members`);
        expect(got.json).toMatchObject({ fromUser: { onlineId: hidden.npid }, session: { sessionId: id } });
        expect((await api(friend, "GET", `/v1/users/${hidden.npid}/sessions`)).json.sessions).toEqual([{ platform: "PS4", sessionId: id }]);
        expect((await api(friend, "GET", `/v1/sessions/${id}`)).status).toBe(200);
        expect((await api(friend, "GET", `/v1/sessions/${id}/sessionData`)).text).toBe("D");
        expect((await api(friend, "POST", `/v1/sessions/${id}/members`)).status).toBe(204);
        // The invitation tells of one session: the player is still offline everywhere else.
        expect((await api(friend, "GET", LIST)).json.friendList[0].presence).toEqual(OFFLINE);
    });

    it("lead into a matching room with the player in it", async () => {
        const title = newTitle();
        const [hidden, friend] = keep(await roomPlayer(title), await roomPlayer(title));
        await toggle(hidden, true);
        const { roomId } = await createRoom(hidden);
        const joined = await joinRoom(friend, roomId);
        expect(joined.details.members.map((m) => m.npid)).toEqual([hidden.npid, friend.npid]);
    });
});

describe("the count of players online", () => {
    it("counts a player that appears offline", async () => {
        const before = await exports.Status.summary();
        const [hidden] = keep(await player({ appearOffline: true }));
        const after = await exports.Status.summary();
        expect([after.playersOnline, after.sessions]).toEqual([before.playersOnline + 1, before.sessions + 1]);
        expect(JSON.stringify(after)).not.toContain(hidden.npid);
    });
});
