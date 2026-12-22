import { describe, expect, it } from "vitest";
import { Command, Notification } from "../src/protocol.js";
import { closeAll, expectNotification, expectQuiet, expectWebApiPush, ok, sql } from "./helpers.js";
import { makeFriends, newComId, okCom, player, shadnet } from "./storage-helpers.js";

const GAME_TITLE_INFO = "np:service:presence:gameTitleInfo";
const ONLINE = "np:service:presence:onlineStatus";

// Any command that starts with a communication id; this one writes nothing.
const play = (client, comId) => okCom(client, Command.TssGetData, comId, shadnet.TssGetDataRequest, { slotId: 0 });

const titleNames = (comId) => sql("SELECT title_name FROM title_name WHERE communication_id=?", comId);

describe("game usage", () => {
    it("records the login title name for a communication id once", async () => {
        const comId = newComId();
        const unnamed = await player();
        await play(unnamed, comId);
        expect(await titleNames(comId)).toEqual([]);

        const a = await player({ titleName: "Firewall Zero Hour" });
        await play(a, comId);
        await play(a, comId);
        const b = await player({ titleName: "Another Name" });
        await play(b, comId);
        expect(await titleNames(comId)).toEqual([{ title_name: "Firewall Zero Hour" }]);
        closeAll(unnamed, a, b);
    });

    it("tells friends in the same game when a player moves into it", async () => {
        const [game, other] = [newComId(), newComId()];
        const a = await player({ titleId: "CUSA00001_00" });
        const b = await player({ titleId: "CUSA00001_00" });
        await makeFriends(a, b);
        await play(b, game);
        await expectQuiet(a);

        await play(a, game);
        expect((await expectWebApiPush(b)).push).toMatchObject({
            serviceName: "inGamePresence",
            dataType: GAME_TITLE_INFO,
            fromNpid: a.npid,
            toNpid: b.npid,
            fromAccountId: a.userId,
            toAccountId: b.userId,
        });
        await play(a, game);
        await expectQuiet(b);
        await play(a, other);
        await expectQuiet(b);
        closeAll(a, b);
    });

    it("stays silent while appearing offline and pushes the title on toggling", async () => {
        const game = newComId();
        const a = await player({ titleId: "CUSA00001_00", appearOffline: true });
        const b = await player();
        await makeFriends(a, b);
        await play(b, game);
        await play(a, game);
        await expectQuiet(b);

        await ok(a, Command.SetAppearOffline, shadnet.SetAppearOfflineRequest, { appearOffline: false });
        await expectNotification(b, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        expect((await expectWebApiPush(b)).push.dataType).toBe(ONLINE);
        expect((await expectWebApiPush(b)).push).toMatchObject({ dataType: GAME_TITLE_INFO, fromNpid: a.npid });
        await expectQuiet(b);

        const titleless = await player();
        await makeFriends(titleless, b);
        await play(titleless, game);
        expect((await expectWebApiPush(b)).push.fromNpid).toBe(titleless.npid);
        await ok(titleless, Command.SetAppearOffline, shadnet.SetAppearOfflineRequest, { appearOffline: true });
        await expectNotification(b, Notification.FriendStatus, shadnet.NotifyFriendStatus);
        expect((await expectWebApiPush(b)).push.dataType).toBe(ONLINE);
        await expectQuiet(b);
        closeAll(a, b, titleless);
    });
});
