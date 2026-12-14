/*eslint-disable block-scoped-var, id-length, no-control-regex, no-magic-numbers, no-mixed-operators, no-prototype-builtins, no-redeclare, no-shadow, no-var, sort-vars, default-case, jsdoc/require-param*/
import $protobuf from "protobufjs/minimal.js";

const $Reader = $protobuf.Reader, $Writer = $protobuf.Writer, $util = $protobuf.util;
const $Object = $util.global.Object, $undefined = $util.global.undefined, $Error = $util.global.Error, $RangeError = $util.global.RangeError;

const $root = $protobuf.roots["default"] || ($protobuf.roots["default"] = {});

export const shadnet = $root.shadnet = (() => {

    const shadnet = {};

    shadnet.MatchingUserIdKind = (function() {
        const valuesById = $Object.create(null), values = $Object.create(valuesById);
        values[valuesById[0] = "MATCHING_USER_ID_ONLINE_ID"] = 0;
        values[valuesById[1] = "MATCHING_USER_ID_ACCOUNT_ID"] = 1;
        return values;
    })();

    shadnet.LoginRequest = (function() {

        const LoginRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LoginRequest.prototype.npid = "";
        LoginRequest.prototype.password = "";
        LoginRequest.prototype.token = "";
        LoginRequest.prototype.titleId = "";
        LoginRequest.prototype.titleName = "";
        LoginRequest.prototype.appearOffline = false;
        LoginRequest.prototype.features = 0;

        LoginRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.password != null && $Object.hasOwnProperty.call(m, "password") && m.password !== "")
                w.uint32(18).string(m.password);
            if (m.token != null && $Object.hasOwnProperty.call(m, "token") && m.token !== "")
                w.uint32(26).string(m.token);
            if (m.titleId != null && $Object.hasOwnProperty.call(m, "titleId") && m.titleId !== "")
                w.uint32(34).string(m.titleId);
            if (m.titleName != null && $Object.hasOwnProperty.call(m, "titleName") && m.titleName !== "")
                w.uint32(42).string(m.titleName);
            if (m.appearOffline != null && $Object.hasOwnProperty.call(m, "appearOffline") && m.appearOffline !== false)
                w.uint32(48).bool(m.appearOffline);
            if (m.features != null && $Object.hasOwnProperty.call(m, "features") && m.features !== 0)
                w.uint32(56).uint32(m.features);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LoginRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LoginRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.password = v;
                        else
                            delete m.password;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.token = v;
                        else
                            delete m.token;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.titleId = v;
                        else
                            delete m.titleId;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.titleName = v;
                        else
                            delete m.titleName;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.appearOffline = v;
                        else
                            delete m.appearOffline;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.features = v;
                        else
                            delete m.features;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LoginRequest;
    })();

    shadnet.SetAppearOfflineRequest = (function() {

        const SetAppearOfflineRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetAppearOfflineRequest.prototype.appearOffline = false;

        SetAppearOfflineRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.appearOffline != null && $Object.hasOwnProperty.call(m, "appearOffline") && m.appearOffline !== false)
                w.uint32(8).bool(m.appearOffline);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetAppearOfflineRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetAppearOfflineRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.appearOffline = v;
                        else
                            delete m.appearOffline;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetAppearOfflineRequest;
    })();

    shadnet.ServerFeaturesReply = (function() {

        const ServerFeaturesReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ServerFeaturesReply.prototype.matching2Enabled = false;
        ServerFeaturesReply.prototype.trophiesEnabled = false;

        ServerFeaturesReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.matching2Enabled != null && $Object.hasOwnProperty.call(m, "matching2Enabled") && m.matching2Enabled !== false)
                w.uint32(8).bool(m.matching2Enabled);
            if (m.trophiesEnabled != null && $Object.hasOwnProperty.call(m, "trophiesEnabled") && m.trophiesEnabled !== false)
                w.uint32(16).bool(m.trophiesEnabled);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ServerFeaturesReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ServerFeaturesReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.matching2Enabled = v;
                        else
                            delete m.matching2Enabled;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.trophiesEnabled = v;
                        else
                            delete m.trophiesEnabled;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ServerFeaturesReply;
    })();

    shadnet.FriendEntry = (function() {

        const FriendEntry = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        FriendEntry.prototype.npid = "";
        FriendEntry.prototype.online = false;
        FriendEntry.prototype.presence = $util.newBuffer([]);

        FriendEntry.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.online != null && $Object.hasOwnProperty.call(m, "online") && m.online !== false)
                w.uint32(16).bool(m.online);
            if (m.presence != null && $Object.hasOwnProperty.call(m, "presence") && m.presence.length)
                w.uint32(26).bytes(m.presence);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        FriendEntry.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.FriendEntry();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.online = v;
                        else
                            delete m.online;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.presence = v;
                        else
                            delete m.presence;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return FriendEntry;
    })();

    shadnet.LoginReply = (function() {

        const LoginReply = function (p) {
            this.friends = [];
            this.friendRequestsSent = [];
            this.friendRequestsReceived = [];
            this.blocked = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LoginReply.prototype.avatarUrl = "";
        LoginReply.prototype.userId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        LoginReply.prototype.friends = $util.emptyArray;
        LoginReply.prototype.friendRequestsSent = $util.emptyArray;
        LoginReply.prototype.friendRequestsReceived = $util.emptyArray;
        LoginReply.prototype.blocked = $util.emptyArray;

        LoginReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.avatarUrl != null && $Object.hasOwnProperty.call(m, "avatarUrl") && m.avatarUrl !== "")
                w.uint32(10).string(m.avatarUrl);
            if (m.userId != null && $Object.hasOwnProperty.call(m, "userId") && (typeof m.userId === "object" ? m.userId.low || m.userId.high : m.userId !== 0))
                w.uint32(16).uint64(m.userId);
            if (m.friends != null && m.friends.length) {
                for (var i = 0; i < m.friends.length; ++i)
                    $root.shadnet.FriendEntry.encode(m.friends[i], w.uint32(26).fork(), q + 1).ldelim();
            }
            if (m.friendRequestsSent != null && m.friendRequestsSent.length) {
                for (var i = 0; i < m.friendRequestsSent.length; ++i)
                    w.uint32(34).string(m.friendRequestsSent[i]);
            }
            if (m.friendRequestsReceived != null && m.friendRequestsReceived.length) {
                for (var i = 0; i < m.friendRequestsReceived.length; ++i)
                    w.uint32(42).string(m.friendRequestsReceived[i]);
            }
            if (m.blocked != null && m.blocked.length) {
                for (var i = 0; i < m.blocked.length; ++i)
                    w.uint32(50).string(m.blocked[i]);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LoginReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LoginReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.avatarUrl = v;
                        else
                            delete m.avatarUrl;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.userId = v;
                        else
                            delete m.userId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if (!(m.friends && m.friends.length))
                            m.friends = [];
                        m.friends.push($root.shadnet.FriendEntry.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if (!(m.friendRequestsSent && m.friendRequestsSent.length))
                            m.friendRequestsSent = [];
                        m.friendRequestsSent.push(r.stringVerify());
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if (!(m.friendRequestsReceived && m.friendRequestsReceived.length))
                            m.friendRequestsReceived = [];
                        m.friendRequestsReceived.push(r.stringVerify());
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if (!(m.blocked && m.blocked.length))
                            m.blocked = [];
                        m.blocked.push(r.stringVerify());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LoginReply;
    })();

    shadnet.RegistrationRequest = (function() {

        const RegistrationRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RegistrationRequest.prototype.npid = "";
        RegistrationRequest.prototype.password = "";
        RegistrationRequest.prototype.avatarUrl = "";
        RegistrationRequest.prototype.email = "";
        RegistrationRequest.prototype.secretKey = "";

        RegistrationRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.password != null && $Object.hasOwnProperty.call(m, "password") && m.password !== "")
                w.uint32(18).string(m.password);
            if (m.avatarUrl != null && $Object.hasOwnProperty.call(m, "avatarUrl") && m.avatarUrl !== "")
                w.uint32(26).string(m.avatarUrl);
            if (m.email != null && $Object.hasOwnProperty.call(m, "email") && m.email !== "")
                w.uint32(34).string(m.email);
            if (m.secretKey != null && $Object.hasOwnProperty.call(m, "secretKey") && m.secretKey !== "")
                w.uint32(42).string(m.secretKey);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RegistrationRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RegistrationRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.password = v;
                        else
                            delete m.password;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.avatarUrl = v;
                        else
                            delete m.avatarUrl;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.email = v;
                        else
                            delete m.email;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.secretKey = v;
                        else
                            delete m.secretKey;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RegistrationRequest;
    })();

    shadnet.FriendCommandRequest = (function() {

        const FriendCommandRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        FriendCommandRequest.prototype.npid = "";

        FriendCommandRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        FriendCommandRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.FriendCommandRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return FriendCommandRequest;
    })();

    shadnet.NotifyFriendQuery = (function() {

        const NotifyFriendQuery = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyFriendQuery.prototype.fromNpid = "";

        NotifyFriendQuery.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.fromNpid != null && $Object.hasOwnProperty.call(m, "fromNpid") && m.fromNpid !== "")
                w.uint32(10).string(m.fromNpid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyFriendQuery.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyFriendQuery();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.fromNpid = v;
                        else
                            delete m.fromNpid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyFriendQuery;
    })();

    shadnet.NotifyFriendNew = (function() {

        const NotifyFriendNew = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyFriendNew.prototype.npid = "";
        NotifyFriendNew.prototype.online = false;

        NotifyFriendNew.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.online != null && $Object.hasOwnProperty.call(m, "online") && m.online !== false)
                w.uint32(16).bool(m.online);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyFriendNew.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyFriendNew();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.online = v;
                        else
                            delete m.online;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyFriendNew;
    })();

    shadnet.NotifyFriendLost = (function() {

        const NotifyFriendLost = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyFriendLost.prototype.npid = "";

        NotifyFriendLost.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyFriendLost.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyFriendLost();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyFriendLost;
    })();

    shadnet.NotifyFriendStatus = (function() {

        const NotifyFriendStatus = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyFriendStatus.prototype.npid = "";
        NotifyFriendStatus.prototype.online = false;
        NotifyFriendStatus.prototype.timestamp = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        NotifyFriendStatus.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.online != null && $Object.hasOwnProperty.call(m, "online") && m.online !== false)
                w.uint32(16).bool(m.online);
            if (m.timestamp != null && $Object.hasOwnProperty.call(m, "timestamp") && (typeof m.timestamp === "object" ? m.timestamp.low || m.timestamp.high : m.timestamp !== 0))
                w.uint32(24).uint64(m.timestamp);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyFriendStatus.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyFriendStatus();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.online = v;
                        else
                            delete m.online;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.timestamp = v;
                        else
                            delete m.timestamp;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyFriendStatus;
    })();

    shadnet.NotifyServiceUnavailable = (function() {

        const NotifyServiceUnavailable = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyServiceUnavailable.prototype.service = 0;
        NotifyServiceUnavailable.prototype.reason = 0;
        NotifyServiceUnavailable.prototype.inUse = 0;
        NotifyServiceUnavailable.prototype.limit = 0;

        NotifyServiceUnavailable.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.service != null && $Object.hasOwnProperty.call(m, "service") && m.service !== 0)
                w.uint32(8).uint32(m.service);
            if (m.reason != null && $Object.hasOwnProperty.call(m, "reason") && m.reason !== 0)
                w.uint32(16).uint32(m.reason);
            if (m.inUse != null && $Object.hasOwnProperty.call(m, "inUse") && m.inUse !== 0)
                w.uint32(24).uint32(m.inUse);
            if (m.limit != null && $Object.hasOwnProperty.call(m, "limit") && m.limit !== 0)
                w.uint32(32).uint32(m.limit);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyServiceUnavailable.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyServiceUnavailable();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.service = v;
                        else
                            delete m.service;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reason = v;
                        else
                            delete m.reason;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.inUse = v;
                        else
                            delete m.inUse;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.limit = v;
                        else
                            delete m.limit;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyServiceUnavailable;
    })();

    shadnet.NotifyClientRejected = (function() {

        const NotifyClientRejected = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyClientRejected.prototype.reason = 0;
        NotifyClientRejected.prototype.message = "";
        NotifyClientRejected.prototype.version = "";

        NotifyClientRejected.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.reason != null && $Object.hasOwnProperty.call(m, "reason") && m.reason !== 0)
                w.uint32(8).uint32(m.reason);
            if (m.message != null && $Object.hasOwnProperty.call(m, "message") && m.message !== "")
                w.uint32(18).string(m.message);
            if (m.version != null && $Object.hasOwnProperty.call(m, "version") && m.version !== "")
                w.uint32(26).string(m.version);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyClientRejected.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyClientRejected();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reason = v;
                        else
                            delete m.reason;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.message = v;
                        else
                            delete m.message;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.version = v;
                        else
                            delete m.version;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyClientRejected;
    })();

    shadnet.BoardInfo = (function() {

        const BoardInfo = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        BoardInfo.prototype.rankLimit = 0;
        BoardInfo.prototype.updateMode = 0;
        BoardInfo.prototype.sortMode = 0;
        BoardInfo.prototype.uploadNumLimit = 0;
        BoardInfo.prototype.uploadSizeLimit = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        BoardInfo.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.rankLimit != null && $Object.hasOwnProperty.call(m, "rankLimit") && m.rankLimit !== 0)
                w.uint32(8).uint32(m.rankLimit);
            if (m.updateMode != null && $Object.hasOwnProperty.call(m, "updateMode") && m.updateMode !== 0)
                w.uint32(16).uint32(m.updateMode);
            if (m.sortMode != null && $Object.hasOwnProperty.call(m, "sortMode") && m.sortMode !== 0)
                w.uint32(24).uint32(m.sortMode);
            if (m.uploadNumLimit != null && $Object.hasOwnProperty.call(m, "uploadNumLimit") && m.uploadNumLimit !== 0)
                w.uint32(32).uint32(m.uploadNumLimit);
            if (m.uploadSizeLimit != null && $Object.hasOwnProperty.call(m, "uploadSizeLimit") && (typeof m.uploadSizeLimit === "object" ? m.uploadSizeLimit.low || m.uploadSizeLimit.high : m.uploadSizeLimit !== 0))
                w.uint32(40).uint64(m.uploadSizeLimit);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        BoardInfo.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.BoardInfo();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rankLimit = v;
                        else
                            delete m.rankLimit;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.updateMode = v;
                        else
                            delete m.updateMode;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.sortMode = v;
                        else
                            delete m.sortMode;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.uploadNumLimit = v;
                        else
                            delete m.uploadNumLimit;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.uploadSizeLimit = v;
                        else
                            delete m.uploadSizeLimit;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return BoardInfo;
    })();

    shadnet.RecordScoreRequest = (function() {

        const RecordScoreRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RecordScoreRequest.prototype.boardId = 0;
        RecordScoreRequest.prototype.pcId = 0;
        RecordScoreRequest.prototype.score = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        RecordScoreRequest.prototype.comment = "";
        RecordScoreRequest.prototype.data = $util.newBuffer([]);
        RecordScoreRequest.prototype.compareDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        RecordScoreRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(16).int32(m.pcId);
            if (m.score != null && $Object.hasOwnProperty.call(m, "score") && (typeof m.score === "object" ? m.score.low || m.score.high : m.score !== 0))
                w.uint32(24).int64(m.score);
            if (m.comment != null && $Object.hasOwnProperty.call(m, "comment") && m.comment !== "")
                w.uint32(34).string(m.comment);
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(42).bytes(m.data);
            if (m.compareDate != null && $Object.hasOwnProperty.call(m, "compareDate") && (typeof m.compareDate === "object" ? m.compareDate.low || m.compareDate.high : m.compareDate !== 0))
                w.uint32(48).uint64(m.compareDate);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RecordScoreRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RecordScoreRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.score = v;
                        else
                            delete m.score;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.comment = v;
                        else
                            delete m.comment;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.compareDate = v;
                        else
                            delete m.compareDate;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RecordScoreRequest;
    })();

    shadnet.RecordScoreGameDataRequest = (function() {

        const RecordScoreGameDataRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RecordScoreGameDataRequest.prototype.boardId = 0;
        RecordScoreGameDataRequest.prototype.pcId = 0;
        RecordScoreGameDataRequest.prototype.score = $util.Long ? $util.Long.fromBits(0,0,false) : 0;

        RecordScoreGameDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(16).int32(m.pcId);
            if (m.score != null && $Object.hasOwnProperty.call(m, "score") && (typeof m.score === "object" ? m.score.low || m.score.high : m.score !== 0))
                w.uint32(24).int64(m.score);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RecordScoreGameDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RecordScoreGameDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.score = v;
                        else
                            delete m.score;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RecordScoreGameDataRequest;
    })();

    shadnet.GetScoreGameDataRequest = (function() {

        const GetScoreGameDataRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreGameDataRequest.prototype.boardId = 0;
        GetScoreGameDataRequest.prototype.npId = "";
        GetScoreGameDataRequest.prototype.pcId = 0;

        GetScoreGameDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.npId != null && $Object.hasOwnProperty.call(m, "npId") && m.npId !== "")
                w.uint32(18).string(m.npId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(24).int32(m.pcId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreGameDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreGameDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npId = v;
                        else
                            delete m.npId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreGameDataRequest;
    })();

    shadnet.GetScoreRangeRequest = (function() {

        const GetScoreRangeRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreRangeRequest.prototype.boardId = 0;
        GetScoreRangeRequest.prototype.startRank = 0;
        GetScoreRangeRequest.prototype.numRanks = 0;
        GetScoreRangeRequest.prototype.withComment = false;
        GetScoreRangeRequest.prototype.withGameInfo = false;

        GetScoreRangeRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.startRank != null && $Object.hasOwnProperty.call(m, "startRank") && m.startRank !== 0)
                w.uint32(16).uint32(m.startRank);
            if (m.numRanks != null && $Object.hasOwnProperty.call(m, "numRanks") && m.numRanks !== 0)
                w.uint32(24).uint32(m.numRanks);
            if (m.withComment != null && $Object.hasOwnProperty.call(m, "withComment") && m.withComment !== false)
                w.uint32(32).bool(m.withComment);
            if (m.withGameInfo != null && $Object.hasOwnProperty.call(m, "withGameInfo") && m.withGameInfo !== false)
                w.uint32(40).bool(m.withGameInfo);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreRangeRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreRangeRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.startRank = v;
                        else
                            delete m.startRank;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.numRanks = v;
                        else
                            delete m.numRanks;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withComment = v;
                        else
                            delete m.withComment;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withGameInfo = v;
                        else
                            delete m.withGameInfo;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreRangeRequest;
    })();

    shadnet.ScoreNpIdPcId = (function() {

        const ScoreNpIdPcId = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ScoreNpIdPcId.prototype.npid = "";
        ScoreNpIdPcId.prototype.pcId = 0;

        ScoreNpIdPcId.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(16).int32(m.pcId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ScoreNpIdPcId.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ScoreNpIdPcId();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ScoreNpIdPcId;
    })();

    shadnet.GetScoreNpIdRequest = (function() {

        const GetScoreNpIdRequest = function (p) {
            this.npids = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreNpIdRequest.prototype.boardId = 0;
        GetScoreNpIdRequest.prototype.npids = $util.emptyArray;
        GetScoreNpIdRequest.prototype.withComment = false;
        GetScoreNpIdRequest.prototype.withGameInfo = false;

        GetScoreNpIdRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.npids != null && m.npids.length) {
                for (var i = 0; i < m.npids.length; ++i)
                    $root.shadnet.ScoreNpIdPcId.encode(m.npids[i], w.uint32(18).fork(), q + 1).ldelim();
            }
            if (m.withComment != null && $Object.hasOwnProperty.call(m, "withComment") && m.withComment !== false)
                w.uint32(24).bool(m.withComment);
            if (m.withGameInfo != null && $Object.hasOwnProperty.call(m, "withGameInfo") && m.withGameInfo !== false)
                w.uint32(32).bool(m.withGameInfo);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreNpIdRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreNpIdRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.npids && m.npids.length))
                            m.npids = [];
                        m.npids.push($root.shadnet.ScoreNpIdPcId.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withComment = v;
                        else
                            delete m.withComment;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withGameInfo = v;
                        else
                            delete m.withGameInfo;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreNpIdRequest;
    })();

    shadnet.GetScoreFriendsRequest = (function() {

        const GetScoreFriendsRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreFriendsRequest.prototype.boardId = 0;
        GetScoreFriendsRequest.prototype.includeSelf = false;
        GetScoreFriendsRequest.prototype.max = 0;
        GetScoreFriendsRequest.prototype.withComment = false;
        GetScoreFriendsRequest.prototype.withGameInfo = false;
        GetScoreFriendsRequest.prototype.startRank = 0;

        GetScoreFriendsRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.includeSelf != null && $Object.hasOwnProperty.call(m, "includeSelf") && m.includeSelf !== false)
                w.uint32(16).bool(m.includeSelf);
            if (m.max != null && $Object.hasOwnProperty.call(m, "max") && m.max !== 0)
                w.uint32(24).uint32(m.max);
            if (m.withComment != null && $Object.hasOwnProperty.call(m, "withComment") && m.withComment !== false)
                w.uint32(32).bool(m.withComment);
            if (m.withGameInfo != null && $Object.hasOwnProperty.call(m, "withGameInfo") && m.withGameInfo !== false)
                w.uint32(40).bool(m.withGameInfo);
            if (m.startRank != null && $Object.hasOwnProperty.call(m, "startRank") && m.startRank !== 0)
                w.uint32(48).uint32(m.startRank);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreFriendsRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreFriendsRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.includeSelf = v;
                        else
                            delete m.includeSelf;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.max = v;
                        else
                            delete m.max;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withComment = v;
                        else
                            delete m.withComment;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withGameInfo = v;
                        else
                            delete m.withGameInfo;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.startRank = v;
                        else
                            delete m.startRank;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreFriendsRequest;
    })();

    shadnet.ScoreAccountIdPcId = (function() {

        const ScoreAccountIdPcId = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ScoreAccountIdPcId.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        ScoreAccountIdPcId.prototype.pcId = 0;

        ScoreAccountIdPcId.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(8).int64(m.accountId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(16).int32(m.pcId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ScoreAccountIdPcId.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ScoreAccountIdPcId();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ScoreAccountIdPcId;
    })();

    shadnet.GetScoreAccountIdRequest = (function() {

        const GetScoreAccountIdRequest = function (p) {
            this.ids = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreAccountIdRequest.prototype.boardId = 0;
        GetScoreAccountIdRequest.prototype.ids = $util.emptyArray;
        GetScoreAccountIdRequest.prototype.withComment = false;
        GetScoreAccountIdRequest.prototype.withGameInfo = false;

        GetScoreAccountIdRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.ids != null && m.ids.length) {
                for (var i = 0; i < m.ids.length; ++i)
                    $root.shadnet.ScoreAccountIdPcId.encode(m.ids[i], w.uint32(18).fork(), q + 1).ldelim();
            }
            if (m.withComment != null && $Object.hasOwnProperty.call(m, "withComment") && m.withComment !== false)
                w.uint32(24).bool(m.withComment);
            if (m.withGameInfo != null && $Object.hasOwnProperty.call(m, "withGameInfo") && m.withGameInfo !== false)
                w.uint32(32).bool(m.withGameInfo);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreAccountIdRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreAccountIdRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.ids && m.ids.length))
                            m.ids = [];
                        m.ids.push($root.shadnet.ScoreAccountIdPcId.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withComment = v;
                        else
                            delete m.withComment;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.withGameInfo = v;
                        else
                            delete m.withGameInfo;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreAccountIdRequest;
    })();

    shadnet.GetScoreGameDataByAccountIdRequest = (function() {

        const GetScoreGameDataByAccountIdRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreGameDataByAccountIdRequest.prototype.boardId = 0;
        GetScoreGameDataByAccountIdRequest.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        GetScoreGameDataByAccountIdRequest.prototype.pcId = 0;

        GetScoreGameDataByAccountIdRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.boardId != null && $Object.hasOwnProperty.call(m, "boardId") && m.boardId !== 0)
                w.uint32(8).uint32(m.boardId);
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(16).int64(m.accountId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(24).int32(m.pcId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreGameDataByAccountIdRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreGameDataByAccountIdRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.boardId = v;
                        else
                            delete m.boardId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreGameDataByAccountIdRequest;
    })();

    shadnet.ScoreRankData = (function() {

        const ScoreRankData = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ScoreRankData.prototype.npId = "";
        ScoreRankData.prototype.pcId = 0;
        ScoreRankData.prototype.rank = 0;
        ScoreRankData.prototype.score = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        ScoreRankData.prototype.hasGameData = false;
        ScoreRankData.prototype.recordDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        ScoreRankData.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        ScoreRankData.prototype.sharedRank = 0;

        ScoreRankData.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npId != null && $Object.hasOwnProperty.call(m, "npId") && m.npId !== "")
                w.uint32(10).string(m.npId);
            if (m.pcId != null && $Object.hasOwnProperty.call(m, "pcId") && m.pcId !== 0)
                w.uint32(16).int32(m.pcId);
            if (m.rank != null && $Object.hasOwnProperty.call(m, "rank") && m.rank !== 0)
                w.uint32(24).uint32(m.rank);
            if (m.score != null && $Object.hasOwnProperty.call(m, "score") && (typeof m.score === "object" ? m.score.low || m.score.high : m.score !== 0))
                w.uint32(32).int64(m.score);
            if (m.hasGameData != null && $Object.hasOwnProperty.call(m, "hasGameData") && m.hasGameData !== false)
                w.uint32(40).bool(m.hasGameData);
            if (m.recordDate != null && $Object.hasOwnProperty.call(m, "recordDate") && (typeof m.recordDate === "object" ? m.recordDate.low || m.recordDate.high : m.recordDate !== 0))
                w.uint32(48).uint64(m.recordDate);
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(56).int64(m.accountId);
            if (m.sharedRank != null && $Object.hasOwnProperty.call(m, "sharedRank") && m.sharedRank !== 0)
                w.uint32(64).uint32(m.sharedRank);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ScoreRankData.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ScoreRankData();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npId = v;
                        else
                            delete m.npId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.pcId = v;
                        else
                            delete m.pcId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rank = v;
                        else
                            delete m.rank;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.score = v;
                        else
                            delete m.score;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasGameData = v;
                        else
                            delete m.hasGameData;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.recordDate = v;
                        else
                            delete m.recordDate;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.sharedRank = v;
                        else
                            delete m.sharedRank;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ScoreRankData;
    })();

    shadnet.ScoreInfo = (function() {

        const ScoreInfo = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ScoreInfo.prototype.data = $util.newBuffer([]);

        ScoreInfo.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(10).bytes(m.data);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ScoreInfo.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ScoreInfo();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ScoreInfo;
    })();

    shadnet.GetScoreResponse = (function() {

        const GetScoreResponse = function (p) {
            this.rankArray = [];
            this.commentArray = [];
            this.infoArray = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetScoreResponse.prototype.rankArray = $util.emptyArray;
        GetScoreResponse.prototype.commentArray = $util.emptyArray;
        GetScoreResponse.prototype.infoArray = $util.emptyArray;
        GetScoreResponse.prototype.lastSortDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        GetScoreResponse.prototype.totalRecord = 0;

        GetScoreResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.rankArray != null && m.rankArray.length) {
                for (var i = 0; i < m.rankArray.length; ++i)
                    $root.shadnet.ScoreRankData.encode(m.rankArray[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.commentArray != null && m.commentArray.length) {
                for (var i = 0; i < m.commentArray.length; ++i)
                    w.uint32(18).string(m.commentArray[i]);
            }
            if (m.infoArray != null && m.infoArray.length) {
                for (var i = 0; i < m.infoArray.length; ++i)
                    $root.shadnet.ScoreInfo.encode(m.infoArray[i], w.uint32(26).fork(), q + 1).ldelim();
            }
            if (m.lastSortDate != null && $Object.hasOwnProperty.call(m, "lastSortDate") && (typeof m.lastSortDate === "object" ? m.lastSortDate.low || m.lastSortDate.high : m.lastSortDate !== 0))
                w.uint32(32).uint64(m.lastSortDate);
            if (m.totalRecord != null && $Object.hasOwnProperty.call(m, "totalRecord") && m.totalRecord !== 0)
                w.uint32(40).uint32(m.totalRecord);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetScoreResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetScoreResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.rankArray && m.rankArray.length))
                            m.rankArray = [];
                        m.rankArray.push($root.shadnet.ScoreRankData.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.commentArray && m.commentArray.length))
                            m.commentArray = [];
                        m.commentArray.push(r.stringVerify());
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if (!(m.infoArray && m.infoArray.length))
                            m.infoArray = [];
                        m.infoArray.push($root.shadnet.ScoreInfo.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastSortDate = v;
                        else
                            delete m.lastSortDate;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.totalRecord = v;
                        else
                            delete m.totalRecord;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetScoreResponse;
    })();

    shadnet.MatchingBinAttr = (function() {

        const MatchingBinAttr = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingBinAttr.prototype.attrId = 0;
        MatchingBinAttr.prototype.data = $util.newBuffer([]);
        MatchingBinAttr.prototype.updateDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingBinAttr.prototype.updateMemberId = 0;

        MatchingBinAttr.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.attrId != null && $Object.hasOwnProperty.call(m, "attrId") && m.attrId !== 0)
                w.uint32(8).uint32(m.attrId);
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(18).bytes(m.data);
            if (m.updateDate != null && $Object.hasOwnProperty.call(m, "updateDate") && (typeof m.updateDate === "object" ? m.updateDate.low || m.updateDate.high : m.updateDate !== 0))
                w.uint32(24).uint64(m.updateDate);
            if (m.updateMemberId != null && $Object.hasOwnProperty.call(m, "updateMemberId") && m.updateMemberId !== 0)
                w.uint32(32).uint32(m.updateMemberId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingBinAttr.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingBinAttr();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrId = v;
                        else
                            delete m.attrId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.updateDate = v;
                        else
                            delete m.updateDate;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.updateMemberId = v;
                        else
                            delete m.updateMemberId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingBinAttr;
    })();

    shadnet.MatchingIntAttr = (function() {

        const MatchingIntAttr = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingIntAttr.prototype.attrId = 0;
        MatchingIntAttr.prototype.attrValue = 0;

        MatchingIntAttr.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.attrId != null && $Object.hasOwnProperty.call(m, "attrId") && m.attrId !== 0)
                w.uint32(8).uint32(m.attrId);
            if (m.attrValue != null && $Object.hasOwnProperty.call(m, "attrValue") && m.attrValue !== 0)
                w.uint32(16).uint32(m.attrValue);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingIntAttr.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingIntAttr();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrId = v;
                        else
                            delete m.attrId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrValue = v;
                        else
                            delete m.attrValue;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingIntAttr;
    })();

    shadnet.MatchingRoomGroup = (function() {

        const MatchingRoomGroup = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomGroup.prototype.groupId = 0;
        MatchingRoomGroup.prototype.hasPasswd = false;
        MatchingRoomGroup.prototype.hasLabel = false;
        MatchingRoomGroup.prototype.label = $util.newBuffer([]);
        MatchingRoomGroup.prototype.slotCount = 0;
        MatchingRoomGroup.prototype.numMembers = 0;

        MatchingRoomGroup.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.groupId != null && $Object.hasOwnProperty.call(m, "groupId") && m.groupId !== 0)
                w.uint32(8).uint32(m.groupId);
            if (m.hasPasswd != null && $Object.hasOwnProperty.call(m, "hasPasswd") && m.hasPasswd !== false)
                w.uint32(16).bool(m.hasPasswd);
            if (m.hasLabel != null && $Object.hasOwnProperty.call(m, "hasLabel") && m.hasLabel !== false)
                w.uint32(24).bool(m.hasLabel);
            if (m.label != null && $Object.hasOwnProperty.call(m, "label") && m.label.length)
                w.uint32(34).bytes(m.label);
            if (m.slotCount != null && $Object.hasOwnProperty.call(m, "slotCount") && m.slotCount !== 0)
                w.uint32(40).uint32(m.slotCount);
            if (m.numMembers != null && $Object.hasOwnProperty.call(m, "numMembers") && m.numMembers !== 0)
                w.uint32(48).uint32(m.numMembers);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomGroup.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomGroup();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.groupId = v;
                        else
                            delete m.groupId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasPasswd = v;
                        else
                            delete m.hasPasswd;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasLabel = v;
                        else
                            delete m.hasLabel;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.label = v;
                        else
                            delete m.label;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.slotCount = v;
                        else
                            delete m.slotCount;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.numMembers = v;
                        else
                            delete m.numMembers;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomGroup;
    })();

    shadnet.MatchingRoomGroupConfig = (function() {

        const MatchingRoomGroupConfig = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomGroupConfig.prototype.slotCount = 0;
        MatchingRoomGroupConfig.prototype.hasLabel = false;
        MatchingRoomGroupConfig.prototype.label = $util.newBuffer([]);
        MatchingRoomGroupConfig.prototype.hasPasswd = false;

        MatchingRoomGroupConfig.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotCount != null && $Object.hasOwnProperty.call(m, "slotCount") && m.slotCount !== 0)
                w.uint32(8).uint32(m.slotCount);
            if (m.hasLabel != null && $Object.hasOwnProperty.call(m, "hasLabel") && m.hasLabel !== false)
                w.uint32(16).bool(m.hasLabel);
            if (m.label != null && $Object.hasOwnProperty.call(m, "label") && m.label.length)
                w.uint32(26).bytes(m.label);
            if (m.hasPasswd != null && $Object.hasOwnProperty.call(m, "hasPasswd") && m.hasPasswd !== false)
                w.uint32(32).bool(m.hasPasswd);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomGroupConfig.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomGroupConfig();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.slotCount = v;
                        else
                            delete m.slotCount;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasLabel = v;
                        else
                            delete m.hasLabel;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.label = v;
                        else
                            delete m.label;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasPasswd = v;
                        else
                            delete m.hasPasswd;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomGroupConfig;
    })();

    shadnet.MatchingRoomDataInternal = (function() {

        const MatchingRoomDataInternal = function (p) {
            this.groups = [];
            this.binAttrsInternal = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomDataInternal.prototype.publicSlots = 0;
        MatchingRoomDataInternal.prototype.privateSlots = 0;
        MatchingRoomDataInternal.prototype.openPublicSlots = 0;
        MatchingRoomDataInternal.prototype.openPrivateSlots = 0;
        MatchingRoomDataInternal.prototype.maxSlot = 0;
        MatchingRoomDataInternal.prototype.serverId = 0;
        MatchingRoomDataInternal.prototype.worldId = 0;
        MatchingRoomDataInternal.prototype.lobbyId = 0;
        MatchingRoomDataInternal.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataInternal.prototype.passwdSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataInternal.prototype.joinedSlotMask = 0;
        MatchingRoomDataInternal.prototype.groups = $util.emptyArray;
        MatchingRoomDataInternal.prototype.flags = 0;
        MatchingRoomDataInternal.prototype.binAttrsInternal = $util.emptyArray;

        MatchingRoomDataInternal.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.publicSlots != null && $Object.hasOwnProperty.call(m, "publicSlots") && m.publicSlots !== 0)
                w.uint32(8).uint32(m.publicSlots);
            if (m.privateSlots != null && $Object.hasOwnProperty.call(m, "privateSlots") && m.privateSlots !== 0)
                w.uint32(16).uint32(m.privateSlots);
            if (m.openPublicSlots != null && $Object.hasOwnProperty.call(m, "openPublicSlots") && m.openPublicSlots !== 0)
                w.uint32(24).uint32(m.openPublicSlots);
            if (m.openPrivateSlots != null && $Object.hasOwnProperty.call(m, "openPrivateSlots") && m.openPrivateSlots !== 0)
                w.uint32(32).uint32(m.openPrivateSlots);
            if (m.maxSlot != null && $Object.hasOwnProperty.call(m, "maxSlot") && m.maxSlot !== 0)
                w.uint32(40).uint32(m.maxSlot);
            if (m.serverId != null && $Object.hasOwnProperty.call(m, "serverId") && m.serverId !== 0)
                w.uint32(48).uint32(m.serverId);
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(56).uint32(m.worldId);
            if (m.lobbyId != null && $Object.hasOwnProperty.call(m, "lobbyId") && m.lobbyId !== 0)
                w.uint32(64).uint32(m.lobbyId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(72).uint64(m.roomId);
            if (m.passwdSlotMask != null && $Object.hasOwnProperty.call(m, "passwdSlotMask") && (typeof m.passwdSlotMask === "object" ? m.passwdSlotMask.low || m.passwdSlotMask.high : m.passwdSlotMask !== 0))
                w.uint32(80).uint64(m.passwdSlotMask);
            if (m.joinedSlotMask != null && $Object.hasOwnProperty.call(m, "joinedSlotMask") && m.joinedSlotMask !== 0)
                w.uint32(88).uint32(m.joinedSlotMask);
            if (m.groups != null && m.groups.length) {
                for (var i = 0; i < m.groups.length; ++i)
                    $root.shadnet.MatchingRoomGroup.encode(m.groups[i], w.uint32(98).fork(), q + 1).ldelim();
            }
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(104).uint32(m.flags);
            if (m.binAttrsInternal != null && m.binAttrsInternal.length) {
                for (var i = 0; i < m.binAttrsInternal.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.binAttrsInternal[i], w.uint32(114).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomDataInternal.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomDataInternal();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.publicSlots = v;
                        else
                            delete m.publicSlots;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.privateSlots = v;
                        else
                            delete m.privateSlots;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.openPublicSlots = v;
                        else
                            delete m.openPublicSlots;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.openPrivateSlots = v;
                        else
                            delete m.openPrivateSlots;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxSlot = v;
                        else
                            delete m.maxSlot;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.serverId = v;
                        else
                            delete m.serverId;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.lobbyId = v;
                        else
                            delete m.lobbyId;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.passwdSlotMask = v;
                        else
                            delete m.passwdSlotMask;
                        continue;
                    }
                case 11: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.joinedSlotMask = v;
                        else
                            delete m.joinedSlotMask;
                        continue;
                    }
                case 12: {
                        if (u !== 2)
                            break;
                        if (!(m.groups && m.groups.length))
                            m.groups = [];
                        m.groups.push($root.shadnet.MatchingRoomGroup.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 13: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 14: {
                        if (u !== 2)
                            break;
                        if (!(m.binAttrsInternal && m.binAttrsInternal.length))
                            m.binAttrsInternal = [];
                        m.binAttrsInternal.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomDataInternal;
    })();

    shadnet.MatchingRoomMemberData = (function() {

        const MatchingRoomMemberData = function (p) {
            this.binAttrsInternal = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomMemberData.prototype.npid = "";
        MatchingRoomMemberData.prototype.memberId = 0;
        MatchingRoomMemberData.prototype.teamId = 0;
        MatchingRoomMemberData.prototype.isOwner = false;
        MatchingRoomMemberData.prototype.group = null;
        MatchingRoomMemberData.prototype.binAttrsInternal = $util.emptyArray;
        MatchingRoomMemberData.prototype.joinDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomMemberData.prototype.natType = 0;
        MatchingRoomMemberData.prototype.flagAttr = 0;
        MatchingRoomMemberData.prototype.addr = "";
        MatchingRoomMemberData.prototype.port = 0;
        MatchingRoomMemberData.prototype.groupId = 0;
        MatchingRoomMemberData.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomMemberData.prototype.platform = 0;

        MatchingRoomMemberData.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.memberId != null && $Object.hasOwnProperty.call(m, "memberId") && m.memberId !== 0)
                w.uint32(16).uint32(m.memberId);
            if (m.teamId != null && $Object.hasOwnProperty.call(m, "teamId") && m.teamId !== 0)
                w.uint32(24).uint32(m.teamId);
            if (m.isOwner != null && $Object.hasOwnProperty.call(m, "isOwner") && m.isOwner !== false)
                w.uint32(32).bool(m.isOwner);
            if (m.group != null && $Object.hasOwnProperty.call(m, "group"))
                $root.shadnet.MatchingRoomGroup.encode(m.group, w.uint32(42).fork(), q + 1).ldelim();
            if (m.binAttrsInternal != null && m.binAttrsInternal.length) {
                for (var i = 0; i < m.binAttrsInternal.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.binAttrsInternal[i], w.uint32(50).fork(), q + 1).ldelim();
            }
            if (m.joinDate != null && $Object.hasOwnProperty.call(m, "joinDate") && (typeof m.joinDate === "object" ? m.joinDate.low || m.joinDate.high : m.joinDate !== 0))
                w.uint32(56).uint64(m.joinDate);
            if (m.natType != null && $Object.hasOwnProperty.call(m, "natType") && m.natType !== 0)
                w.uint32(64).uint32(m.natType);
            if (m.flagAttr != null && $Object.hasOwnProperty.call(m, "flagAttr") && m.flagAttr !== 0)
                w.uint32(72).uint32(m.flagAttr);
            if (m.addr != null && $Object.hasOwnProperty.call(m, "addr") && m.addr !== "")
                w.uint32(82).string(m.addr);
            if (m.port != null && $Object.hasOwnProperty.call(m, "port") && m.port !== 0)
                w.uint32(88).uint32(m.port);
            if (m.groupId != null && $Object.hasOwnProperty.call(m, "groupId") && m.groupId !== 0)
                w.uint32(96).uint32(m.groupId);
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(104).uint64(m.accountId);
            if (m.platform != null && $Object.hasOwnProperty.call(m, "platform") && m.platform !== 0)
                w.uint32(112).uint32(m.platform);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomMemberData.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomMemberData();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.memberId = v;
                        else
                            delete m.memberId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.teamId = v;
                        else
                            delete m.teamId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.isOwner = v;
                        else
                            delete m.isOwner;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        m.group = $root.shadnet.MatchingRoomGroup.decode(r, r.size(), $undefined, q + 1, m.group);
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if (!(m.binAttrsInternal && m.binAttrsInternal.length))
                            m.binAttrsInternal = [];
                        m.binAttrsInternal.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.joinDate = v;
                        else
                            delete m.joinDate;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.natType = v;
                        else
                            delete m.natType;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagAttr = v;
                        else
                            delete m.flagAttr;
                        continue;
                    }
                case 10: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.addr = v;
                        else
                            delete m.addr;
                        continue;
                    }
                case 11: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.port = v;
                        else
                            delete m.port;
                        continue;
                    }
                case 12: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.groupId = v;
                        else
                            delete m.groupId;
                        continue;
                    }
                case 13: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 14: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.platform = v;
                        else
                            delete m.platform;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomMemberData;
    })();

    shadnet.MatchingRoomMemberDataExternal = (function() {

        const MatchingRoomMemberDataExternal = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomMemberDataExternal.prototype.npid = "";
        MatchingRoomMemberDataExternal.prototype.memberId = 0;
        MatchingRoomMemberDataExternal.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomMemberDataExternal.prototype.platform = 0;
        MatchingRoomMemberDataExternal.prototype.joinDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomMemberDataExternal.prototype.role = 0;

        MatchingRoomMemberDataExternal.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.memberId != null && $Object.hasOwnProperty.call(m, "memberId") && m.memberId !== 0)
                w.uint32(16).uint32(m.memberId);
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(24).uint64(m.accountId);
            if (m.platform != null && $Object.hasOwnProperty.call(m, "platform") && m.platform !== 0)
                w.uint32(32).uint32(m.platform);
            if (m.joinDate != null && $Object.hasOwnProperty.call(m, "joinDate") && (typeof m.joinDate === "object" ? m.joinDate.low || m.joinDate.high : m.joinDate !== 0))
                w.uint32(40).uint64(m.joinDate);
            if (m.role != null && $Object.hasOwnProperty.call(m, "role") && m.role !== 0)
                w.uint32(48).uint32(m.role);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomMemberDataExternal.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomMemberDataExternal();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.memberId = v;
                        else
                            delete m.memberId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.platform = v;
                        else
                            delete m.platform;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.joinDate = v;
                        else
                            delete m.joinDate;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.role = v;
                        else
                            delete m.role;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomMemberDataExternal;
    })();

    shadnet.MatchingRoomDataExternal = (function() {

        const MatchingRoomDataExternal = function (p) {
            this.groups = [];
            this.externalSearchIntAttrs = [];
            this.externalSearchBinAttrs = [];
            this.externalBinAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingRoomDataExternal.prototype.maxSlot = 0;
        MatchingRoomDataExternal.prototype.curMembers = 0;
        MatchingRoomDataExternal.prototype.flags = 0;
        MatchingRoomDataExternal.prototype.serverId = 0;
        MatchingRoomDataExternal.prototype.worldId = 0;
        MatchingRoomDataExternal.prototype.lobbyId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataExternal.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataExternal.prototype.passwdSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataExternal.prototype.joinedSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataExternal.prototype.publicSlots = 0;
        MatchingRoomDataExternal.prototype.privateSlots = 0;
        MatchingRoomDataExternal.prototype.openPublicSlots = 0;
        MatchingRoomDataExternal.prototype.openPrivateSlots = 0;
        MatchingRoomDataExternal.prototype.groups = $util.emptyArray;
        MatchingRoomDataExternal.prototype.externalSearchIntAttrs = $util.emptyArray;
        MatchingRoomDataExternal.prototype.externalSearchBinAttrs = $util.emptyArray;
        MatchingRoomDataExternal.prototype.externalBinAttrs = $util.emptyArray;
        MatchingRoomDataExternal.prototype.ownerNpid = "";
        MatchingRoomDataExternal.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingRoomDataExternal.prototype.ownerPlatform = 0;

        MatchingRoomDataExternal.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.maxSlot != null && $Object.hasOwnProperty.call(m, "maxSlot") && m.maxSlot !== 0)
                w.uint32(8).uint32(m.maxSlot);
            if (m.curMembers != null && $Object.hasOwnProperty.call(m, "curMembers") && m.curMembers !== 0)
                w.uint32(16).uint32(m.curMembers);
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(24).uint32(m.flags);
            if (m.serverId != null && $Object.hasOwnProperty.call(m, "serverId") && m.serverId !== 0)
                w.uint32(32).uint32(m.serverId);
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(40).uint32(m.worldId);
            if (m.lobbyId != null && $Object.hasOwnProperty.call(m, "lobbyId") && (typeof m.lobbyId === "object" ? m.lobbyId.low || m.lobbyId.high : m.lobbyId !== 0))
                w.uint32(48).uint64(m.lobbyId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(56).uint64(m.roomId);
            if (m.passwdSlotMask != null && $Object.hasOwnProperty.call(m, "passwdSlotMask") && (typeof m.passwdSlotMask === "object" ? m.passwdSlotMask.low || m.passwdSlotMask.high : m.passwdSlotMask !== 0))
                w.uint32(64).uint64(m.passwdSlotMask);
            if (m.joinedSlotMask != null && $Object.hasOwnProperty.call(m, "joinedSlotMask") && (typeof m.joinedSlotMask === "object" ? m.joinedSlotMask.low || m.joinedSlotMask.high : m.joinedSlotMask !== 0))
                w.uint32(72).uint64(m.joinedSlotMask);
            if (m.publicSlots != null && $Object.hasOwnProperty.call(m, "publicSlots") && m.publicSlots !== 0)
                w.uint32(80).uint32(m.publicSlots);
            if (m.privateSlots != null && $Object.hasOwnProperty.call(m, "privateSlots") && m.privateSlots !== 0)
                w.uint32(88).uint32(m.privateSlots);
            if (m.openPublicSlots != null && $Object.hasOwnProperty.call(m, "openPublicSlots") && m.openPublicSlots !== 0)
                w.uint32(96).uint32(m.openPublicSlots);
            if (m.openPrivateSlots != null && $Object.hasOwnProperty.call(m, "openPrivateSlots") && m.openPrivateSlots !== 0)
                w.uint32(104).uint32(m.openPrivateSlots);
            if (m.groups != null && m.groups.length) {
                for (var i = 0; i < m.groups.length; ++i)
                    $root.shadnet.MatchingRoomGroup.encode(m.groups[i], w.uint32(114).fork(), q + 1).ldelim();
            }
            if (m.externalSearchIntAttrs != null && m.externalSearchIntAttrs.length) {
                for (var i = 0; i < m.externalSearchIntAttrs.length; ++i)
                    $root.shadnet.MatchingIntAttr.encode(m.externalSearchIntAttrs[i], w.uint32(122).fork(), q + 1).ldelim();
            }
            if (m.externalSearchBinAttrs != null && m.externalSearchBinAttrs.length) {
                for (var i = 0; i < m.externalSearchBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.externalSearchBinAttrs[i], w.uint32(130).fork(), q + 1).ldelim();
            }
            if (m.externalBinAttrs != null && m.externalBinAttrs.length) {
                for (var i = 0; i < m.externalBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.externalBinAttrs[i], w.uint32(138).fork(), q + 1).ldelim();
            }
            if (m.ownerNpid != null && $Object.hasOwnProperty.call(m, "ownerNpid") && m.ownerNpid !== "")
                w.uint32(146).string(m.ownerNpid);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(152).uint64(m.ownerAccountId);
            if (m.ownerPlatform != null && $Object.hasOwnProperty.call(m, "ownerPlatform") && m.ownerPlatform !== 0)
                w.uint32(160).uint32(m.ownerPlatform);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingRoomDataExternal.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingRoomDataExternal();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxSlot = v;
                        else
                            delete m.maxSlot;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.curMembers = v;
                        else
                            delete m.curMembers;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.serverId = v;
                        else
                            delete m.serverId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lobbyId = v;
                        else
                            delete m.lobbyId;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.passwdSlotMask = v;
                        else
                            delete m.passwdSlotMask;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.joinedSlotMask = v;
                        else
                            delete m.joinedSlotMask;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.publicSlots = v;
                        else
                            delete m.publicSlots;
                        continue;
                    }
                case 11: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.privateSlots = v;
                        else
                            delete m.privateSlots;
                        continue;
                    }
                case 12: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.openPublicSlots = v;
                        else
                            delete m.openPublicSlots;
                        continue;
                    }
                case 13: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.openPrivateSlots = v;
                        else
                            delete m.openPrivateSlots;
                        continue;
                    }
                case 14: {
                        if (u !== 2)
                            break;
                        if (!(m.groups && m.groups.length))
                            m.groups = [];
                        m.groups.push($root.shadnet.MatchingRoomGroup.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 15: {
                        if (u !== 2)
                            break;
                        if (!(m.externalSearchIntAttrs && m.externalSearchIntAttrs.length))
                            m.externalSearchIntAttrs = [];
                        m.externalSearchIntAttrs.push($root.shadnet.MatchingIntAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 16: {
                        if (u !== 2)
                            break;
                        if (!(m.externalSearchBinAttrs && m.externalSearchBinAttrs.length))
                            m.externalSearchBinAttrs = [];
                        m.externalSearchBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 17: {
                        if (u !== 2)
                            break;
                        if (!(m.externalBinAttrs && m.externalBinAttrs.length))
                            m.externalBinAttrs = [];
                        m.externalBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 18: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpid = v;
                        else
                            delete m.ownerNpid;
                        continue;
                    }
                case 19: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 20: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ownerPlatform = v;
                        else
                            delete m.ownerPlatform;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingRoomDataExternal;
    })();

    shadnet.CreateJoinRoomResponse = (function() {

        const CreateJoinRoomResponse = function (p) {
            this.members = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        CreateJoinRoomResponse.prototype.roomData = null;
        CreateJoinRoomResponse.prototype.members = $util.emptyArray;
        CreateJoinRoomResponse.prototype.meMemberId = 0;
        CreateJoinRoomResponse.prototype.ownerMemberId = 0;

        CreateJoinRoomResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomData != null && $Object.hasOwnProperty.call(m, "roomData"))
                $root.shadnet.MatchingRoomDataInternal.encode(m.roomData, w.uint32(10).fork(), q + 1).ldelim();
            if (m.members != null && m.members.length) {
                for (var i = 0; i < m.members.length; ++i)
                    $root.shadnet.MatchingRoomMemberData.encode(m.members[i], w.uint32(18).fork(), q + 1).ldelim();
            }
            if (m.meMemberId != null && $Object.hasOwnProperty.call(m, "meMemberId") && m.meMemberId !== 0)
                w.uint32(24).uint32(m.meMemberId);
            if (m.ownerMemberId != null && $Object.hasOwnProperty.call(m, "ownerMemberId") && m.ownerMemberId !== 0)
                w.uint32(32).uint32(m.ownerMemberId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        CreateJoinRoomResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.CreateJoinRoomResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        m.roomData = $root.shadnet.MatchingRoomDataInternal.decode(r, r.size(), $undefined, q + 1, m.roomData);
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.members && m.members.length))
                            m.members = [];
                        m.members.push($root.shadnet.MatchingRoomMemberData.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.meMemberId = v;
                        else
                            delete m.meMemberId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ownerMemberId = v;
                        else
                            delete m.ownerMemberId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return CreateJoinRoomResponse;
    })();

    shadnet.ContextStartRequest = (function() {

        const ContextStartRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ContextStartRequest.prototype.ctxId = 0;

        ContextStartRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ctxId != null && $Object.hasOwnProperty.call(m, "ctxId") && m.ctxId !== 0)
                w.uint32(8).uint32(m.ctxId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ContextStartRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ContextStartRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ctxId = v;
                        else
                            delete m.ctxId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ContextStartRequest;
    })();

    shadnet.ContextStopRequest = (function() {

        const ContextStopRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        ContextStopRequest.prototype.ctxId = 0;

        ContextStopRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ctxId != null && $Object.hasOwnProperty.call(m, "ctxId") && m.ctxId !== 0)
                w.uint32(8).uint32(m.ctxId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        ContextStopRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.ContextStopRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ctxId = v;
                        else
                            delete m.ctxId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return ContextStopRequest;
    })();

    shadnet.CreateRoomRequest = (function() {

        const CreateRoomRequest = function (p) {
            this.externalSearchIntAttrs = [];
            this.externalSearchBinAttrs = [];
            this.externalBinAttrs = [];
            this.memberBinAttrs = [];
            this.internalBinAttrs = [];
            this.allowedOnlineIds = [];
            this.blockedOnlineIds = [];
            this.allowedAccountIds = [];
            this.blockedAccountIds = [];
            this.groupConfigs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        CreateRoomRequest.prototype.reqId = 0;
        CreateRoomRequest.prototype.maxSlots = 0;
        CreateRoomRequest.prototype.teamId = 0;
        CreateRoomRequest.prototype.worldId = 0;
        CreateRoomRequest.prototype.lobbyId = 0;
        CreateRoomRequest.prototype.flags = 0;
        CreateRoomRequest.prototype.groupConfigCount = 0;
        CreateRoomRequest.prototype.allowedUserCount = 0;
        CreateRoomRequest.prototype.blockedUserCount = 0;
        CreateRoomRequest.prototype.internalBinAttrCount = 0;
        CreateRoomRequest.prototype.externalSearchIntAttrs = $util.emptyArray;
        CreateRoomRequest.prototype.externalSearchBinAttrs = $util.emptyArray;
        CreateRoomRequest.prototype.externalBinAttrs = $util.emptyArray;
        CreateRoomRequest.prototype.memberBinAttrs = $util.emptyArray;
        CreateRoomRequest.prototype.joinGroupLabelPresent = false;
        CreateRoomRequest.prototype.roomPasswordPresent = false;
        CreateRoomRequest.prototype.sigType = 0;
        CreateRoomRequest.prototype.sigFlag = 0;
        CreateRoomRequest.prototype.sigMainMember = 0;
        CreateRoomRequest.prototype.internalBinAttrs = $util.emptyArray;
        CreateRoomRequest.prototype.userIdKind = 0;
        CreateRoomRequest.prototype.allowedOnlineIds = $util.emptyArray;
        CreateRoomRequest.prototype.blockedOnlineIds = $util.emptyArray;
        CreateRoomRequest.prototype.allowedAccountIds = $util.emptyArray;
        CreateRoomRequest.prototype.blockedAccountIds = $util.emptyArray;
        CreateRoomRequest.prototype.groupConfigs = $util.emptyArray;
        CreateRoomRequest.prototype.roomPassword = $util.newBuffer([]);
        CreateRoomRequest.prototype.hasPasswdSlotMask = false;
        CreateRoomRequest.prototype.passwdSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        CreateRoomRequest.prototype.joinGroupLabel = $util.newBuffer([]);

        CreateRoomRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(8).uint32(m.reqId);
            if (m.maxSlots != null && $Object.hasOwnProperty.call(m, "maxSlots") && m.maxSlots !== 0)
                w.uint32(16).uint32(m.maxSlots);
            if (m.teamId != null && $Object.hasOwnProperty.call(m, "teamId") && m.teamId !== 0)
                w.uint32(24).uint32(m.teamId);
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(32).uint32(m.worldId);
            if (m.lobbyId != null && $Object.hasOwnProperty.call(m, "lobbyId") && m.lobbyId !== 0)
                w.uint32(40).uint32(m.lobbyId);
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(48).uint32(m.flags);
            if (m.groupConfigCount != null && $Object.hasOwnProperty.call(m, "groupConfigCount") && m.groupConfigCount !== 0)
                w.uint32(56).uint32(m.groupConfigCount);
            if (m.allowedUserCount != null && $Object.hasOwnProperty.call(m, "allowedUserCount") && m.allowedUserCount !== 0)
                w.uint32(64).uint32(m.allowedUserCount);
            if (m.blockedUserCount != null && $Object.hasOwnProperty.call(m, "blockedUserCount") && m.blockedUserCount !== 0)
                w.uint32(72).uint32(m.blockedUserCount);
            if (m.internalBinAttrCount != null && $Object.hasOwnProperty.call(m, "internalBinAttrCount") && m.internalBinAttrCount !== 0)
                w.uint32(80).uint32(m.internalBinAttrCount);
            if (m.externalSearchIntAttrs != null && m.externalSearchIntAttrs.length) {
                for (var i = 0; i < m.externalSearchIntAttrs.length; ++i)
                    $root.shadnet.MatchingIntAttr.encode(m.externalSearchIntAttrs[i], w.uint32(90).fork(), q + 1).ldelim();
            }
            if (m.externalSearchBinAttrs != null && m.externalSearchBinAttrs.length) {
                for (var i = 0; i < m.externalSearchBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.externalSearchBinAttrs[i], w.uint32(98).fork(), q + 1).ldelim();
            }
            if (m.externalBinAttrs != null && m.externalBinAttrs.length) {
                for (var i = 0; i < m.externalBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.externalBinAttrs[i], w.uint32(106).fork(), q + 1).ldelim();
            }
            if (m.memberBinAttrs != null && m.memberBinAttrs.length) {
                for (var i = 0; i < m.memberBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.memberBinAttrs[i], w.uint32(114).fork(), q + 1).ldelim();
            }
            if (m.joinGroupLabelPresent != null && $Object.hasOwnProperty.call(m, "joinGroupLabelPresent") && m.joinGroupLabelPresent !== false)
                w.uint32(120).bool(m.joinGroupLabelPresent);
            if (m.roomPasswordPresent != null && $Object.hasOwnProperty.call(m, "roomPasswordPresent") && m.roomPasswordPresent !== false)
                w.uint32(128).bool(m.roomPasswordPresent);
            if (m.sigType != null && $Object.hasOwnProperty.call(m, "sigType") && m.sigType !== 0)
                w.uint32(136).uint32(m.sigType);
            if (m.sigFlag != null && $Object.hasOwnProperty.call(m, "sigFlag") && m.sigFlag !== 0)
                w.uint32(144).uint32(m.sigFlag);
            if (m.sigMainMember != null && $Object.hasOwnProperty.call(m, "sigMainMember") && m.sigMainMember !== 0)
                w.uint32(152).uint32(m.sigMainMember);
            if (m.internalBinAttrs != null && m.internalBinAttrs.length) {
                for (var i = 0; i < m.internalBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.internalBinAttrs[i], w.uint32(162).fork(), q + 1).ldelim();
            }
            if (m.userIdKind != null && $Object.hasOwnProperty.call(m, "userIdKind") && m.userIdKind !== 0)
                w.uint32(168).int32(m.userIdKind);
            if (m.allowedOnlineIds != null && m.allowedOnlineIds.length) {
                for (var i = 0; i < m.allowedOnlineIds.length; ++i)
                    w.uint32(178).string(m.allowedOnlineIds[i]);
            }
            if (m.blockedOnlineIds != null && m.blockedOnlineIds.length) {
                for (var i = 0; i < m.blockedOnlineIds.length; ++i)
                    w.uint32(186).string(m.blockedOnlineIds[i]);
            }
            if (m.allowedAccountIds != null && m.allowedAccountIds.length) {
                w.uint32(194).uint64s(m.allowedAccountIds);
            }
            if (m.blockedAccountIds != null && m.blockedAccountIds.length) {
                w.uint32(202).uint64s(m.blockedAccountIds);
            }
            if (m.groupConfigs != null && m.groupConfigs.length) {
                for (var i = 0; i < m.groupConfigs.length; ++i)
                    $root.shadnet.MatchingRoomGroupConfig.encode(m.groupConfigs[i], w.uint32(210).fork(), q + 1).ldelim();
            }
            if (m.roomPassword != null && $Object.hasOwnProperty.call(m, "roomPassword") && m.roomPassword.length)
                w.uint32(218).bytes(m.roomPassword);
            if (m.hasPasswdSlotMask != null && $Object.hasOwnProperty.call(m, "hasPasswdSlotMask") && m.hasPasswdSlotMask !== false)
                w.uint32(224).bool(m.hasPasswdSlotMask);
            if (m.passwdSlotMask != null && $Object.hasOwnProperty.call(m, "passwdSlotMask") && (typeof m.passwdSlotMask === "object" ? m.passwdSlotMask.low || m.passwdSlotMask.high : m.passwdSlotMask !== 0))
                w.uint32(232).uint64(m.passwdSlotMask);
            if (m.joinGroupLabel != null && $Object.hasOwnProperty.call(m, "joinGroupLabel") && m.joinGroupLabel.length)
                w.uint32(242).bytes(m.joinGroupLabel);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        CreateRoomRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.CreateRoomRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxSlots = v;
                        else
                            delete m.maxSlots;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.teamId = v;
                        else
                            delete m.teamId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.lobbyId = v;
                        else
                            delete m.lobbyId;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.groupConfigCount = v;
                        else
                            delete m.groupConfigCount;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.allowedUserCount = v;
                        else
                            delete m.allowedUserCount;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.blockedUserCount = v;
                        else
                            delete m.blockedUserCount;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.internalBinAttrCount = v;
                        else
                            delete m.internalBinAttrCount;
                        continue;
                    }
                case 11: {
                        if (u !== 2)
                            break;
                        if (!(m.externalSearchIntAttrs && m.externalSearchIntAttrs.length))
                            m.externalSearchIntAttrs = [];
                        m.externalSearchIntAttrs.push($root.shadnet.MatchingIntAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 12: {
                        if (u !== 2)
                            break;
                        if (!(m.externalSearchBinAttrs && m.externalSearchBinAttrs.length))
                            m.externalSearchBinAttrs = [];
                        m.externalSearchBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 13: {
                        if (u !== 2)
                            break;
                        if (!(m.externalBinAttrs && m.externalBinAttrs.length))
                            m.externalBinAttrs = [];
                        m.externalBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 14: {
                        if (u !== 2)
                            break;
                        if (!(m.memberBinAttrs && m.memberBinAttrs.length))
                            m.memberBinAttrs = [];
                        m.memberBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 15: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.joinGroupLabelPresent = v;
                        else
                            delete m.joinGroupLabelPresent;
                        continue;
                    }
                case 16: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.roomPasswordPresent = v;
                        else
                            delete m.roomPasswordPresent;
                        continue;
                    }
                case 17: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.sigType = v;
                        else
                            delete m.sigType;
                        continue;
                    }
                case 18: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.sigFlag = v;
                        else
                            delete m.sigFlag;
                        continue;
                    }
                case 19: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.sigMainMember = v;
                        else
                            delete m.sigMainMember;
                        continue;
                    }
                case 20: {
                        if (u !== 2)
                            break;
                        if (!(m.internalBinAttrs && m.internalBinAttrs.length))
                            m.internalBinAttrs = [];
                        m.internalBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 21: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.userIdKind = v;
                        else
                            delete m.userIdKind;
                        continue;
                    }
                case 22: {
                        if (u !== 2)
                            break;
                        if (!(m.allowedOnlineIds && m.allowedOnlineIds.length))
                            m.allowedOnlineIds = [];
                        m.allowedOnlineIds.push(r.stringVerify());
                        continue;
                    }
                case 23: {
                        if (u !== 2)
                            break;
                        if (!(m.blockedOnlineIds && m.blockedOnlineIds.length))
                            m.blockedOnlineIds = [];
                        m.blockedOnlineIds.push(r.stringVerify());
                        continue;
                    }
                case 24: {
                        if (u === 2) {
                            if (!(m.allowedAccountIds && m.allowedAccountIds.length))
                                m.allowedAccountIds = [];
                            r.uint64s(m.allowedAccountIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.allowedAccountIds && m.allowedAccountIds.length))
                            m.allowedAccountIds = [];
                        m.allowedAccountIds.push(r.uint64());
                        continue;
                    }
                case 25: {
                        if (u === 2) {
                            if (!(m.blockedAccountIds && m.blockedAccountIds.length))
                                m.blockedAccountIds = [];
                            r.uint64s(m.blockedAccountIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.blockedAccountIds && m.blockedAccountIds.length))
                            m.blockedAccountIds = [];
                        m.blockedAccountIds.push(r.uint64());
                        continue;
                    }
                case 26: {
                        if (u !== 2)
                            break;
                        if (!(m.groupConfigs && m.groupConfigs.length))
                            m.groupConfigs = [];
                        m.groupConfigs.push($root.shadnet.MatchingRoomGroupConfig.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 27: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.roomPassword = v;
                        else
                            delete m.roomPassword;
                        continue;
                    }
                case 28: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasPasswdSlotMask = v;
                        else
                            delete m.hasPasswdSlotMask;
                        continue;
                    }
                case 29: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.passwdSlotMask = v;
                        else
                            delete m.passwdSlotMask;
                        continue;
                    }
                case 30: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.joinGroupLabel = v;
                        else
                            delete m.joinGroupLabel;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return CreateRoomRequest;
    })();

    shadnet.JoinRoomRequest = (function() {

        const JoinRoomRequest = function (p) {
            this.memberBinAttrs = [];
            this.blockedOnlineIds = [];
            this.blockedAccountIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        JoinRoomRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        JoinRoomRequest.prototype.reqId = 0;
        JoinRoomRequest.prototype.teamId = 0;
        JoinRoomRequest.prototype.joinFlags = 0;
        JoinRoomRequest.prototype.blockedUserCount = 0;
        JoinRoomRequest.prototype.memberBinAttrs = $util.emptyArray;
        JoinRoomRequest.prototype.roomPasswordPresent = false;
        JoinRoomRequest.prototype.joinGroupLabelPresent = false;
        JoinRoomRequest.prototype.userIdKind = 0;
        JoinRoomRequest.prototype.blockedOnlineIds = $util.emptyArray;
        JoinRoomRequest.prototype.blockedAccountIds = $util.emptyArray;

        JoinRoomRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(16).uint32(m.reqId);
            if (m.teamId != null && $Object.hasOwnProperty.call(m, "teamId") && m.teamId !== 0)
                w.uint32(24).uint32(m.teamId);
            if (m.joinFlags != null && $Object.hasOwnProperty.call(m, "joinFlags") && m.joinFlags !== 0)
                w.uint32(32).uint32(m.joinFlags);
            if (m.blockedUserCount != null && $Object.hasOwnProperty.call(m, "blockedUserCount") && m.blockedUserCount !== 0)
                w.uint32(40).uint32(m.blockedUserCount);
            if (m.memberBinAttrs != null && m.memberBinAttrs.length) {
                for (var i = 0; i < m.memberBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.memberBinAttrs[i], w.uint32(50).fork(), q + 1).ldelim();
            }
            if (m.roomPasswordPresent != null && $Object.hasOwnProperty.call(m, "roomPasswordPresent") && m.roomPasswordPresent !== false)
                w.uint32(56).bool(m.roomPasswordPresent);
            if (m.joinGroupLabelPresent != null && $Object.hasOwnProperty.call(m, "joinGroupLabelPresent") && m.joinGroupLabelPresent !== false)
                w.uint32(64).bool(m.joinGroupLabelPresent);
            if (m.userIdKind != null && $Object.hasOwnProperty.call(m, "userIdKind") && m.userIdKind !== 0)
                w.uint32(72).int32(m.userIdKind);
            if (m.blockedOnlineIds != null && m.blockedOnlineIds.length) {
                for (var i = 0; i < m.blockedOnlineIds.length; ++i)
                    w.uint32(82).string(m.blockedOnlineIds[i]);
            }
            if (m.blockedAccountIds != null && m.blockedAccountIds.length) {
                w.uint32(90).uint64s(m.blockedAccountIds);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        JoinRoomRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.JoinRoomRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.teamId = v;
                        else
                            delete m.teamId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.joinFlags = v;
                        else
                            delete m.joinFlags;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.blockedUserCount = v;
                        else
                            delete m.blockedUserCount;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if (!(m.memberBinAttrs && m.memberBinAttrs.length))
                            m.memberBinAttrs = [];
                        m.memberBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.roomPasswordPresent = v;
                        else
                            delete m.roomPasswordPresent;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.joinGroupLabelPresent = v;
                        else
                            delete m.joinGroupLabelPresent;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.userIdKind = v;
                        else
                            delete m.userIdKind;
                        continue;
                    }
                case 10: {
                        if (u !== 2)
                            break;
                        if (!(m.blockedOnlineIds && m.blockedOnlineIds.length))
                            m.blockedOnlineIds = [];
                        m.blockedOnlineIds.push(r.stringVerify());
                        continue;
                    }
                case 11: {
                        if (u === 2) {
                            if (!(m.blockedAccountIds && m.blockedAccountIds.length))
                                m.blockedAccountIds = [];
                            r.uint64s(m.blockedAccountIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.blockedAccountIds && m.blockedAccountIds.length))
                            m.blockedAccountIds = [];
                        m.blockedAccountIds.push(r.uint64());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return JoinRoomRequest;
    })();

    shadnet.LeaveRoomRequest = (function() {

        const LeaveRoomRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LeaveRoomRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        LeaveRoomRequest.prototype.reqId = 0;

        LeaveRoomRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(16).uint32(m.reqId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LeaveRoomRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LeaveRoomRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LeaveRoomRequest;
    })();

    shadnet.RequestSignalingInfosRequest = (function() {

        const RequestSignalingInfosRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RequestSignalingInfosRequest.prototype.targetNpid = "";

        RequestSignalingInfosRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.targetNpid != null && $Object.hasOwnProperty.call(m, "targetNpid") && m.targetNpid !== "")
                w.uint32(10).string(m.targetNpid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RequestSignalingInfosRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RequestSignalingInfosRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.targetNpid = v;
                        else
                            delete m.targetNpid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RequestSignalingInfosRequest;
    })();

    shadnet.SetRoomDataInternalRequest = (function() {

        const SetRoomDataInternalRequest = function (p) {
            this.binAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomDataInternalRequest.prototype.reqId = 0;
        SetRoomDataInternalRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        SetRoomDataInternalRequest.prototype.flagFilter = 0;
        SetRoomDataInternalRequest.prototype.flagAttr = 0;
        SetRoomDataInternalRequest.prototype.binAttrs = $util.emptyArray;
        SetRoomDataInternalRequest.prototype.hasPasswdMask = false;
        SetRoomDataInternalRequest.prototype.passwdSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        SetRoomDataInternalRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(8).uint32(m.reqId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(16).uint64(m.roomId);
            if (m.flagFilter != null && $Object.hasOwnProperty.call(m, "flagFilter") && m.flagFilter !== 0)
                w.uint32(24).uint32(m.flagFilter);
            if (m.flagAttr != null && $Object.hasOwnProperty.call(m, "flagAttr") && m.flagAttr !== 0)
                w.uint32(32).uint32(m.flagAttr);
            if (m.binAttrs != null && m.binAttrs.length) {
                for (var i = 0; i < m.binAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.binAttrs[i], w.uint32(42).fork(), q + 1).ldelim();
            }
            if (m.hasPasswdMask != null && $Object.hasOwnProperty.call(m, "hasPasswdMask") && m.hasPasswdMask !== false)
                w.uint32(48).bool(m.hasPasswdMask);
            if (m.passwdSlotMask != null && $Object.hasOwnProperty.call(m, "passwdSlotMask") && (typeof m.passwdSlotMask === "object" ? m.passwdSlotMask.low || m.passwdSlotMask.high : m.passwdSlotMask !== 0))
                w.uint32(56).uint64(m.passwdSlotMask);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomDataInternalRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomDataInternalRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagFilter = v;
                        else
                            delete m.flagFilter;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagAttr = v;
                        else
                            delete m.flagAttr;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if (!(m.binAttrs && m.binAttrs.length))
                            m.binAttrs = [];
                        m.binAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasPasswdMask = v;
                        else
                            delete m.hasPasswdMask;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.passwdSlotMask = v;
                        else
                            delete m.passwdSlotMask;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomDataInternalRequest;
    })();

    shadnet.SetRoomMemberDataInternalRequest = (function() {

        const SetRoomMemberDataInternalRequest = function (p) {
            this.binAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomMemberDataInternalRequest.prototype.reqId = 0;
        SetRoomMemberDataInternalRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        SetRoomMemberDataInternalRequest.prototype.memberId = 0;
        SetRoomMemberDataInternalRequest.prototype.teamId = 0;
        SetRoomMemberDataInternalRequest.prototype.flagFilter = 0;
        SetRoomMemberDataInternalRequest.prototype.flagAttr = 0;
        SetRoomMemberDataInternalRequest.prototype.binAttrs = $util.emptyArray;

        SetRoomMemberDataInternalRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(8).uint32(m.reqId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(16).uint64(m.roomId);
            if (m.memberId != null && $Object.hasOwnProperty.call(m, "memberId") && m.memberId !== 0)
                w.uint32(24).uint32(m.memberId);
            if (m.teamId != null && $Object.hasOwnProperty.call(m, "teamId") && m.teamId !== 0)
                w.uint32(32).uint32(m.teamId);
            if (m.flagFilter != null && $Object.hasOwnProperty.call(m, "flagFilter") && m.flagFilter !== 0)
                w.uint32(40).uint32(m.flagFilter);
            if (m.flagAttr != null && $Object.hasOwnProperty.call(m, "flagAttr") && m.flagAttr !== 0)
                w.uint32(48).uint32(m.flagAttr);
            if (m.binAttrs != null && m.binAttrs.length) {
                for (var i = 0; i < m.binAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.binAttrs[i], w.uint32(58).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomMemberDataInternalRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomMemberDataInternalRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.memberId = v;
                        else
                            delete m.memberId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.teamId = v;
                        else
                            delete m.teamId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagFilter = v;
                        else
                            delete m.flagFilter;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagAttr = v;
                        else
                            delete m.flagAttr;
                        continue;
                    }
                case 7: {
                        if (u !== 2)
                            break;
                        if (!(m.binAttrs && m.binAttrs.length))
                            m.binAttrs = [];
                        m.binAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomMemberDataInternalRequest;
    })();

    shadnet.SetRoomDataExternalRequest = (function() {

        const SetRoomDataExternalRequest = function (p) {
            this.searchIntAttrs = [];
            this.searchBinAttrs = [];
            this.extBinAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomDataExternalRequest.prototype.reqId = 0;
        SetRoomDataExternalRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        SetRoomDataExternalRequest.prototype.searchIntAttrs = $util.emptyArray;
        SetRoomDataExternalRequest.prototype.searchBinAttrs = $util.emptyArray;
        SetRoomDataExternalRequest.prototype.extBinAttrs = $util.emptyArray;

        SetRoomDataExternalRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(8).uint32(m.reqId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(16).uint64(m.roomId);
            if (m.searchIntAttrs != null && m.searchIntAttrs.length) {
                for (var i = 0; i < m.searchIntAttrs.length; ++i)
                    $root.shadnet.MatchingIntAttr.encode(m.searchIntAttrs[i], w.uint32(26).fork(), q + 1).ldelim();
            }
            if (m.searchBinAttrs != null && m.searchBinAttrs.length) {
                for (var i = 0; i < m.searchBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.searchBinAttrs[i], w.uint32(34).fork(), q + 1).ldelim();
            }
            if (m.extBinAttrs != null && m.extBinAttrs.length) {
                for (var i = 0; i < m.extBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.extBinAttrs[i], w.uint32(42).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomDataExternalRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomDataExternalRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if (!(m.searchIntAttrs && m.searchIntAttrs.length))
                            m.searchIntAttrs = [];
                        m.searchIntAttrs.push($root.shadnet.MatchingIntAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if (!(m.searchBinAttrs && m.searchBinAttrs.length))
                            m.searchBinAttrs = [];
                        m.searchBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if (!(m.extBinAttrs && m.extBinAttrs.length))
                            m.extBinAttrs = [];
                        m.extBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomDataExternalRequest;
    })();

    shadnet.KickoutRoomMemberRequest = (function() {

        const KickoutRoomMemberRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        KickoutRoomMemberRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        KickoutRoomMemberRequest.prototype.reqId = 0;
        KickoutRoomMemberRequest.prototype.targetMemberId = 0;
        KickoutRoomMemberRequest.prototype.blockKickFlag = 0;

        KickoutRoomMemberRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.reqId != null && $Object.hasOwnProperty.call(m, "reqId") && m.reqId !== 0)
                w.uint32(16).uint32(m.reqId);
            if (m.targetMemberId != null && $Object.hasOwnProperty.call(m, "targetMemberId") && m.targetMemberId !== 0)
                w.uint32(24).uint32(m.targetMemberId);
            if (m.blockKickFlag != null && $Object.hasOwnProperty.call(m, "blockKickFlag") && m.blockKickFlag !== 0)
                w.uint32(32).uint32(m.blockKickFlag);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        KickoutRoomMemberRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.KickoutRoomMemberRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.reqId = v;
                        else
                            delete m.reqId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.targetMemberId = v;
                        else
                            delete m.targetMemberId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.blockKickFlag = v;
                        else
                            delete m.blockKickFlag;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return KickoutRoomMemberRequest;
    })();

    shadnet.CreateRoomReply = (function() {

        const CreateRoomReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        CreateRoomReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        CreateRoomReply.prototype.serverId = 0;
        CreateRoomReply.prototype.worldId = 0;
        CreateRoomReply.prototype.lobbyId = 0;
        CreateRoomReply.prototype.memberId = 0;
        CreateRoomReply.prototype.maxSlots = 0;
        CreateRoomReply.prototype.flags = 0;
        CreateRoomReply.prototype.curMembers = 0;
        CreateRoomReply.prototype.details = null;

        CreateRoomReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.serverId != null && $Object.hasOwnProperty.call(m, "serverId") && m.serverId !== 0)
                w.uint32(16).uint32(m.serverId);
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(24).uint32(m.worldId);
            if (m.lobbyId != null && $Object.hasOwnProperty.call(m, "lobbyId") && m.lobbyId !== 0)
                w.uint32(32).uint32(m.lobbyId);
            if (m.memberId != null && $Object.hasOwnProperty.call(m, "memberId") && m.memberId !== 0)
                w.uint32(40).uint32(m.memberId);
            if (m.maxSlots != null && $Object.hasOwnProperty.call(m, "maxSlots") && m.maxSlots !== 0)
                w.uint32(48).uint32(m.maxSlots);
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(56).uint32(m.flags);
            if (m.curMembers != null && $Object.hasOwnProperty.call(m, "curMembers") && m.curMembers !== 0)
                w.uint32(64).uint32(m.curMembers);
            if (m.details != null && $Object.hasOwnProperty.call(m, "details"))
                $root.shadnet.CreateJoinRoomResponse.encode(m.details, w.uint32(74).fork(), q + 1).ldelim();
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        CreateRoomReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.CreateRoomReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.serverId = v;
                        else
                            delete m.serverId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.lobbyId = v;
                        else
                            delete m.lobbyId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.memberId = v;
                        else
                            delete m.memberId;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxSlots = v;
                        else
                            delete m.maxSlots;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.curMembers = v;
                        else
                            delete m.curMembers;
                        continue;
                    }
                case 9: {
                        if (u !== 2)
                            break;
                        m.details = $root.shadnet.CreateJoinRoomResponse.decode(r, r.size(), $undefined, q + 1, m.details);
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return CreateRoomReply;
    })();

    shadnet.JoinRoomReply = (function() {

        const JoinRoomReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        JoinRoomReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        JoinRoomReply.prototype.memberId = 0;
        JoinRoomReply.prototype.maxSlots = 0;
        JoinRoomReply.prototype.flags = 0;
        JoinRoomReply.prototype.curMembers = 0;
        JoinRoomReply.prototype.details = null;

        JoinRoomReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.memberId != null && $Object.hasOwnProperty.call(m, "memberId") && m.memberId !== 0)
                w.uint32(16).uint32(m.memberId);
            if (m.maxSlots != null && $Object.hasOwnProperty.call(m, "maxSlots") && m.maxSlots !== 0)
                w.uint32(24).uint32(m.maxSlots);
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(32).uint32(m.flags);
            if (m.curMembers != null && $Object.hasOwnProperty.call(m, "curMembers") && m.curMembers !== 0)
                w.uint32(40).uint32(m.curMembers);
            if (m.details != null && $Object.hasOwnProperty.call(m, "details"))
                $root.shadnet.CreateJoinRoomResponse.encode(m.details, w.uint32(50).fork(), q + 1).ldelim();
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        JoinRoomReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.JoinRoomReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.memberId = v;
                        else
                            delete m.memberId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxSlots = v;
                        else
                            delete m.maxSlots;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.curMembers = v;
                        else
                            delete m.curMembers;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        m.details = $root.shadnet.CreateJoinRoomResponse.decode(r, r.size(), $undefined, q + 1, m.details);
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return JoinRoomReply;
    })();

    shadnet.MatchingIntSearchFilter = (function() {

        const MatchingIntSearchFilter = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingIntSearchFilter.prototype.op = 0;
        MatchingIntSearchFilter.prototype.attrId = 0;
        MatchingIntSearchFilter.prototype.attrValue = 0;

        MatchingIntSearchFilter.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.op != null && $Object.hasOwnProperty.call(m, "op") && m.op !== 0)
                w.uint32(8).uint32(m.op);
            if (m.attrId != null && $Object.hasOwnProperty.call(m, "attrId") && m.attrId !== 0)
                w.uint32(16).uint32(m.attrId);
            if (m.attrValue != null && $Object.hasOwnProperty.call(m, "attrValue") && m.attrValue !== 0)
                w.uint32(24).uint32(m.attrValue);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingIntSearchFilter.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingIntSearchFilter();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.op = v;
                        else
                            delete m.op;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrId = v;
                        else
                            delete m.attrId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrValue = v;
                        else
                            delete m.attrValue;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingIntSearchFilter;
    })();

    shadnet.MatchingBinSearchFilter = (function() {

        const MatchingBinSearchFilter = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingBinSearchFilter.prototype.op = 0;
        MatchingBinSearchFilter.prototype.attrId = 0;
        MatchingBinSearchFilter.prototype.data = $util.newBuffer([]);

        MatchingBinSearchFilter.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.op != null && $Object.hasOwnProperty.call(m, "op") && m.op !== 0)
                w.uint32(8).uint32(m.op);
            if (m.attrId != null && $Object.hasOwnProperty.call(m, "attrId") && m.attrId !== 0)
                w.uint32(16).uint32(m.attrId);
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(26).bytes(m.data);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingBinSearchFilter.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingBinSearchFilter();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.op = v;
                        else
                            delete m.op;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.attrId = v;
                        else
                            delete m.attrId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingBinSearchFilter;
    })();

    shadnet.SearchRoomRequest = (function() {

        const SearchRoomRequest = function (p) {
            this.intFilters = [];
            this.binFilters = [];
            this.attrIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SearchRoomRequest.prototype.worldId = 0;
        SearchRoomRequest.prototype.lobbyId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        SearchRoomRequest.prototype.rangeFilterStart = 0;
        SearchRoomRequest.prototype.rangeFilterMax = 0;
        SearchRoomRequest.prototype.flagFilter = 0;
        SearchRoomRequest.prototype.flagAttr = 0;
        SearchRoomRequest.prototype.intFilters = $util.emptyArray;
        SearchRoomRequest.prototype.binFilters = $util.emptyArray;
        SearchRoomRequest.prototype.attrIds = $util.emptyArray;

        SearchRoomRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(8).uint32(m.worldId);
            if (m.lobbyId != null && $Object.hasOwnProperty.call(m, "lobbyId") && (typeof m.lobbyId === "object" ? m.lobbyId.low || m.lobbyId.high : m.lobbyId !== 0))
                w.uint32(16).uint64(m.lobbyId);
            if (m.rangeFilterStart != null && $Object.hasOwnProperty.call(m, "rangeFilterStart") && m.rangeFilterStart !== 0)
                w.uint32(24).uint32(m.rangeFilterStart);
            if (m.rangeFilterMax != null && $Object.hasOwnProperty.call(m, "rangeFilterMax") && m.rangeFilterMax !== 0)
                w.uint32(32).uint32(m.rangeFilterMax);
            if (m.flagFilter != null && $Object.hasOwnProperty.call(m, "flagFilter") && m.flagFilter !== 0)
                w.uint32(40).uint32(m.flagFilter);
            if (m.flagAttr != null && $Object.hasOwnProperty.call(m, "flagAttr") && m.flagAttr !== 0)
                w.uint32(48).uint32(m.flagAttr);
            if (m.intFilters != null && m.intFilters.length) {
                for (var i = 0; i < m.intFilters.length; ++i)
                    $root.shadnet.MatchingIntSearchFilter.encode(m.intFilters[i], w.uint32(58).fork(), q + 1).ldelim();
            }
            if (m.binFilters != null && m.binFilters.length) {
                for (var i = 0; i < m.binFilters.length; ++i)
                    $root.shadnet.MatchingBinSearchFilter.encode(m.binFilters[i], w.uint32(66).fork(), q + 1).ldelim();
            }
            if (m.attrIds != null && m.attrIds.length) {
                w.uint32(74).uint32s(m.attrIds);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SearchRoomRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SearchRoomRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lobbyId = v;
                        else
                            delete m.lobbyId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rangeFilterStart = v;
                        else
                            delete m.rangeFilterStart;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rangeFilterMax = v;
                        else
                            delete m.rangeFilterMax;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagFilter = v;
                        else
                            delete m.flagFilter;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flagAttr = v;
                        else
                            delete m.flagAttr;
                        continue;
                    }
                case 7: {
                        if (u !== 2)
                            break;
                        if (!(m.intFilters && m.intFilters.length))
                            m.intFilters = [];
                        m.intFilters.push($root.shadnet.MatchingIntSearchFilter.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 8: {
                        if (u !== 2)
                            break;
                        if (!(m.binFilters && m.binFilters.length))
                            m.binFilters = [];
                        m.binFilters.push($root.shadnet.MatchingBinSearchFilter.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 9: {
                        if (u === 2) {
                            if (!(m.attrIds && m.attrIds.length))
                                m.attrIds = [];
                            r.uint32s(m.attrIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.attrIds && m.attrIds.length))
                            m.attrIds = [];
                        m.attrIds.push(r.uint32());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SearchRoomRequest;
    })();

    shadnet.SearchRoomReply = (function() {

        const SearchRoomReply = function (p) {
            this.rooms = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SearchRoomReply.prototype.rooms = $util.emptyArray;
        SearchRoomReply.prototype.rangeStart = 0;
        SearchRoomReply.prototype.rangeTotal = 0;
        SearchRoomReply.prototype.rangeResult = 0;

        SearchRoomReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.rooms != null && m.rooms.length) {
                for (var i = 0; i < m.rooms.length; ++i)
                    $root.shadnet.MatchingRoomDataExternal.encode(m.rooms[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.rangeStart != null && $Object.hasOwnProperty.call(m, "rangeStart") && m.rangeStart !== 0)
                w.uint32(16).uint32(m.rangeStart);
            if (m.rangeTotal != null && $Object.hasOwnProperty.call(m, "rangeTotal") && m.rangeTotal !== 0)
                w.uint32(24).uint32(m.rangeTotal);
            if (m.rangeResult != null && $Object.hasOwnProperty.call(m, "rangeResult") && m.rangeResult !== 0)
                w.uint32(32).uint32(m.rangeResult);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SearchRoomReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SearchRoomReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.rooms && m.rooms.length))
                            m.rooms = [];
                        m.rooms.push($root.shadnet.MatchingRoomDataExternal.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rangeStart = v;
                        else
                            delete m.rangeStart;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rangeTotal = v;
                        else
                            delete m.rangeTotal;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.rangeResult = v;
                        else
                            delete m.rangeResult;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SearchRoomReply;
    })();

    shadnet.GetRoomDataExternalListRequest = (function() {

        const GetRoomDataExternalListRequest = function (p) {
            this.roomIds = [];
            this.attrIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRoomDataExternalListRequest.prototype.roomIds = $util.emptyArray;
        GetRoomDataExternalListRequest.prototype.attrIds = $util.emptyArray;

        GetRoomDataExternalListRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomIds != null && m.roomIds.length) {
                w.uint32(10).uint64s(m.roomIds);
            }
            if (m.attrIds != null && m.attrIds.length) {
                w.uint32(18).uint32s(m.attrIds);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRoomDataExternalListRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRoomDataExternalListRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u === 2) {
                            if (!(m.roomIds && m.roomIds.length))
                                m.roomIds = [];
                            r.uint64s(m.roomIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.roomIds && m.roomIds.length))
                            m.roomIds = [];
                        m.roomIds.push(r.uint64());
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.attrIds && m.attrIds.length))
                                m.attrIds = [];
                            r.uint32s(m.attrIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.attrIds && m.attrIds.length))
                            m.attrIds = [];
                        m.attrIds.push(r.uint32());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRoomDataExternalListRequest;
    })();

    shadnet.GetRoomDataExternalListReply = (function() {

        const GetRoomDataExternalListReply = function (p) {
            this.rooms = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRoomDataExternalListReply.prototype.rooms = $util.emptyArray;

        GetRoomDataExternalListReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.rooms != null && m.rooms.length) {
                for (var i = 0; i < m.rooms.length; ++i)
                    $root.shadnet.MatchingRoomDataExternal.encode(m.rooms[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRoomDataExternalListReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRoomDataExternalListReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.rooms && m.rooms.length))
                            m.rooms = [];
                        m.rooms.push($root.shadnet.MatchingRoomDataExternal.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRoomDataExternalListReply;
    })();

    shadnet.GetRoomMemberDataExternalListRequest = (function() {

        const GetRoomMemberDataExternalListRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRoomMemberDataExternalListRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        GetRoomMemberDataExternalListRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRoomMemberDataExternalListRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRoomMemberDataExternalListRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRoomMemberDataExternalListRequest;
    })();

    shadnet.GetRoomMemberDataExternalListReply = (function() {

        const GetRoomMemberDataExternalListReply = function (p) {
            this.members = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRoomMemberDataExternalListReply.prototype.members = $util.emptyArray;

        GetRoomMemberDataExternalListReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.members != null && m.members.length) {
                for (var i = 0; i < m.members.length; ++i)
                    $root.shadnet.MatchingRoomMemberDataExternal.encode(m.members[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRoomMemberDataExternalListReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRoomMemberDataExternalListReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.members && m.members.length))
                            m.members = [];
                        m.members.push($root.shadnet.MatchingRoomMemberDataExternal.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRoomMemberDataExternalListReply;
    })();

    shadnet.MatchingUserInfo = (function() {

        const MatchingUserInfo = function (p) {
            this.userBinAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingUserInfo.prototype.npid = "";
        MatchingUserInfo.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        MatchingUserInfo.prototype.platform = 0;
        MatchingUserInfo.prototype.userBinAttrs = $util.emptyArray;

        MatchingUserInfo.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(16).uint64(m.accountId);
            if (m.platform != null && $Object.hasOwnProperty.call(m, "platform") && m.platform !== 0)
                w.uint32(24).uint32(m.platform);
            if (m.userBinAttrs != null && m.userBinAttrs.length) {
                for (var i = 0; i < m.userBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.userBinAttrs[i], w.uint32(34).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingUserInfo.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingUserInfo();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.platform = v;
                        else
                            delete m.platform;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if (!(m.userBinAttrs && m.userBinAttrs.length))
                            m.userBinAttrs = [];
                        m.userBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingUserInfo;
    })();

    shadnet.SetUserInfoRequest = (function() {

        const SetUserInfoRequest = function (p) {
            this.userBinAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetUserInfoRequest.prototype.serverId = 0;
        SetUserInfoRequest.prototype.userBinAttrs = $util.emptyArray;

        SetUserInfoRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.serverId != null && $Object.hasOwnProperty.call(m, "serverId") && m.serverId !== 0)
                w.uint32(8).uint32(m.serverId);
            if (m.userBinAttrs != null && m.userBinAttrs.length) {
                for (var i = 0; i < m.userBinAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.userBinAttrs[i], w.uint32(18).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetUserInfoRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetUserInfoRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.serverId = v;
                        else
                            delete m.serverId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.userBinAttrs && m.userBinAttrs.length))
                            m.userBinAttrs = [];
                        m.userBinAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetUserInfoRequest;
    })();

    shadnet.SetUserInfoReply = (function() {

        const SetUserInfoReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetUserInfoReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetUserInfoReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetUserInfoReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                r.skipType(t & 7, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetUserInfoReply;
    })();

    shadnet.GetUserInfoListRequest = (function() {

        const GetUserInfoListRequest = function (p) {
            this.npids = [];
            this.attrIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetUserInfoListRequest.prototype.npids = $util.emptyArray;
        GetUserInfoListRequest.prototype.attrIds = $util.emptyArray;
        GetUserInfoListRequest.prototype.option = 0;

        GetUserInfoListRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npids != null && m.npids.length) {
                for (var i = 0; i < m.npids.length; ++i)
                    w.uint32(10).string(m.npids[i]);
            }
            if (m.attrIds != null && m.attrIds.length) {
                w.uint32(18).uint32s(m.attrIds);
            }
            if (m.option != null && $Object.hasOwnProperty.call(m, "option") && m.option !== 0)
                w.uint32(24).int32(m.option);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetUserInfoListRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetUserInfoListRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.npids && m.npids.length))
                            m.npids = [];
                        m.npids.push(r.stringVerify());
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.attrIds && m.attrIds.length))
                                m.attrIds = [];
                            r.uint32s(m.attrIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.attrIds && m.attrIds.length))
                            m.attrIds = [];
                        m.attrIds.push(r.uint32());
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.option = v;
                        else
                            delete m.option;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetUserInfoListRequest;
    })();

    shadnet.GetUserInfoListReply = (function() {

        const GetUserInfoListReply = function (p) {
            this.users = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetUserInfoListReply.prototype.users = $util.emptyArray;

        GetUserInfoListReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.users != null && m.users.length) {
                for (var i = 0; i < m.users.length; ++i)
                    $root.shadnet.MatchingUserInfo.encode(m.users[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetUserInfoListReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetUserInfoListReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.users && m.users.length))
                            m.users = [];
                        m.users.push($root.shadnet.MatchingUserInfo.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetUserInfoListReply;
    })();

    shadnet.MatchingWorld = (function() {

        const MatchingWorld = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        MatchingWorld.prototype.worldId = 0;
        MatchingWorld.prototype.lobbiesNum = 0;
        MatchingWorld.prototype.maxLobbyMembers = 0;
        MatchingWorld.prototype.lobbyMembersNum = 0;
        MatchingWorld.prototype.roomsNum = 0;
        MatchingWorld.prototype.roomMembersNum = 0;

        MatchingWorld.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.worldId != null && $Object.hasOwnProperty.call(m, "worldId") && m.worldId !== 0)
                w.uint32(8).uint32(m.worldId);
            if (m.lobbiesNum != null && $Object.hasOwnProperty.call(m, "lobbiesNum") && m.lobbiesNum !== 0)
                w.uint32(16).uint32(m.lobbiesNum);
            if (m.maxLobbyMembers != null && $Object.hasOwnProperty.call(m, "maxLobbyMembers") && m.maxLobbyMembers !== 0)
                w.uint32(24).uint32(m.maxLobbyMembers);
            if (m.lobbyMembersNum != null && $Object.hasOwnProperty.call(m, "lobbyMembersNum") && m.lobbyMembersNum !== 0)
                w.uint32(32).uint32(m.lobbyMembersNum);
            if (m.roomsNum != null && $Object.hasOwnProperty.call(m, "roomsNum") && m.roomsNum !== 0)
                w.uint32(40).uint32(m.roomsNum);
            if (m.roomMembersNum != null && $Object.hasOwnProperty.call(m, "roomMembersNum") && m.roomMembersNum !== 0)
                w.uint32(48).uint32(m.roomMembersNum);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        MatchingWorld.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.MatchingWorld();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.worldId = v;
                        else
                            delete m.worldId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.lobbiesNum = v;
                        else
                            delete m.lobbiesNum;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.maxLobbyMembers = v;
                        else
                            delete m.maxLobbyMembers;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.lobbyMembersNum = v;
                        else
                            delete m.lobbyMembersNum;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.roomsNum = v;
                        else
                            delete m.roomsNum;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.roomMembersNum = v;
                        else
                            delete m.roomMembersNum;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return MatchingWorld;
    })();

    shadnet.GetWorldInfoListRequest = (function() {

        const GetWorldInfoListRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetWorldInfoListRequest.prototype.serverId = 0;

        GetWorldInfoListRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.serverId != null && $Object.hasOwnProperty.call(m, "serverId") && m.serverId !== 0)
                w.uint32(8).uint32(m.serverId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetWorldInfoListRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetWorldInfoListRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.serverId = v;
                        else
                            delete m.serverId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetWorldInfoListRequest;
    })();

    shadnet.GetWorldInfoListReply = (function() {

        const GetWorldInfoListReply = function (p) {
            this.worlds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetWorldInfoListReply.prototype.worlds = $util.emptyArray;

        GetWorldInfoListReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.worlds != null && m.worlds.length) {
                for (var i = 0; i < m.worlds.length; ++i)
                    $root.shadnet.MatchingWorld.encode(m.worlds[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetWorldInfoListReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetWorldInfoListReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.worlds && m.worlds.length))
                            m.worlds = [];
                        m.worlds.push($root.shadnet.MatchingWorld.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetWorldInfoListReply;
    })();

    shadnet.RequestSignalingInfosReply = (function() {

        const RequestSignalingInfosReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RequestSignalingInfosReply.prototype.targetNpid = "";
        RequestSignalingInfosReply.prototype.targetIp = "";
        RequestSignalingInfosReply.prototype.targetPort = 0;
        RequestSignalingInfosReply.prototype.targetMemberId = 0;

        RequestSignalingInfosReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.targetNpid != null && $Object.hasOwnProperty.call(m, "targetNpid") && m.targetNpid !== "")
                w.uint32(10).string(m.targetNpid);
            if (m.targetIp != null && $Object.hasOwnProperty.call(m, "targetIp") && m.targetIp !== "")
                w.uint32(18).string(m.targetIp);
            if (m.targetPort != null && $Object.hasOwnProperty.call(m, "targetPort") && m.targetPort !== 0)
                w.uint32(24).uint32(m.targetPort);
            if (m.targetMemberId != null && $Object.hasOwnProperty.call(m, "targetMemberId") && m.targetMemberId !== 0)
                w.uint32(32).uint32(m.targetMemberId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RequestSignalingInfosReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RequestSignalingInfosReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.targetNpid = v;
                        else
                            delete m.targetNpid;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.targetIp = v;
                        else
                            delete m.targetIp;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.targetPort = v;
                        else
                            delete m.targetPort;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.targetMemberId = v;
                        else
                            delete m.targetMemberId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RequestSignalingInfosReply;
    })();

    shadnet.LeaveRoomReply = (function() {

        const LeaveRoomReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LeaveRoomReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        LeaveRoomReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LeaveRoomReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LeaveRoomReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LeaveRoomReply;
    })();

    shadnet.SetRoomDataInternalReply = (function() {

        const SetRoomDataInternalReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomDataInternalReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        SetRoomDataInternalReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomDataInternalReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomDataInternalReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomDataInternalReply;
    })();

    shadnet.SetRoomMemberDataInternalReply = (function() {

        const SetRoomMemberDataInternalReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomMemberDataInternalReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        SetRoomMemberDataInternalReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomMemberDataInternalReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomMemberDataInternalReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomMemberDataInternalReply;
    })();

    shadnet.SetRoomDataExternalReply = (function() {

        const SetRoomDataExternalReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetRoomDataExternalReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        SetRoomDataExternalReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetRoomDataExternalReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetRoomDataExternalReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetRoomDataExternalReply;
    })();

    shadnet.KickoutRoomMemberReply = (function() {

        const KickoutRoomMemberReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        KickoutRoomMemberReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        KickoutRoomMemberReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        KickoutRoomMemberReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.KickoutRoomMemberReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return KickoutRoomMemberReply;
    })();

    shadnet.SendRoomMessageRequest = (function() {

        const SendRoomMessageRequest = function (p) {
            this.dstMemberIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SendRoomMessageRequest.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        SendRoomMessageRequest.prototype.castType = 0;
        SendRoomMessageRequest.prototype.dstMemberIds = $util.emptyArray;
        SendRoomMessageRequest.prototype.msg = $util.newBuffer([]);
        SendRoomMessageRequest.prototype.option = 0;

        SendRoomMessageRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.castType != null && $Object.hasOwnProperty.call(m, "castType") && m.castType !== 0)
                w.uint32(16).uint32(m.castType);
            if (m.dstMemberIds != null && m.dstMemberIds.length) {
                w.uint32(26).uint32s(m.dstMemberIds);
            }
            if (m.msg != null && $Object.hasOwnProperty.call(m, "msg") && m.msg.length)
                w.uint32(34).bytes(m.msg);
            if (m.option != null && $Object.hasOwnProperty.call(m, "option") && m.option !== 0)
                w.uint32(40).int32(m.option);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SendRoomMessageRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SendRoomMessageRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.castType = v;
                        else
                            delete m.castType;
                        continue;
                    }
                case 3: {
                        if (u === 2) {
                            if (!(m.dstMemberIds && m.dstMemberIds.length))
                                m.dstMemberIds = [];
                            r.uint32s(m.dstMemberIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.dstMemberIds && m.dstMemberIds.length))
                            m.dstMemberIds = [];
                        m.dstMemberIds.push(r.uint32());
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.msg = v;
                        else
                            delete m.msg;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.option = v;
                        else
                            delete m.option;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SendRoomMessageRequest;
    })();

    shadnet.SendRoomMessageReply = (function() {

        const SendRoomMessageReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SendRoomMessageReply.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        SendRoomMessageReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(8).uint64(m.roomId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SendRoomMessageReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SendRoomMessageReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SendRoomMessageReply;
    })();

    shadnet.GetTokenReply = (function() {

        const GetTokenReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetTokenReply.prototype.token = "";
        GetTokenReply.prototype.userId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        GetTokenReply.prototype.npid = "";

        GetTokenReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.token != null && $Object.hasOwnProperty.call(m, "token") && m.token !== "")
                w.uint32(10).string(m.token);
            if (m.userId != null && $Object.hasOwnProperty.call(m, "userId") && (typeof m.userId === "object" ? m.userId.low || m.userId.high : m.userId !== 0))
                w.uint32(16).uint64(m.userId);
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(26).string(m.npid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetTokenReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetTokenReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.token = v;
                        else
                            delete m.token;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.userId = v;
                        else
                            delete m.userId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetTokenReply;
    })();

    shadnet.LookupOnlineIdRequest = (function() {

        const LookupOnlineIdRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LookupOnlineIdRequest.prototype.npid = "";

        LookupOnlineIdRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(10).string(m.npid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LookupOnlineIdRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LookupOnlineIdRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LookupOnlineIdRequest;
    })();

    shadnet.LookupOnlineIdReply = (function() {

        const LookupOnlineIdReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        LookupOnlineIdReply.prototype.accountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        LookupOnlineIdReply.prototype.npid = "";

        LookupOnlineIdReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.accountId != null && $Object.hasOwnProperty.call(m, "accountId") && (typeof m.accountId === "object" ? m.accountId.low || m.accountId.high : m.accountId !== 0))
                w.uint32(8).uint64(m.accountId);
            if (m.npid != null && $Object.hasOwnProperty.call(m, "npid") && m.npid !== "")
                w.uint32(18).string(m.npid);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        LookupOnlineIdReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.LookupOnlineIdReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.accountId = v;
                        else
                            delete m.accountId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.npid = v;
                        else
                            delete m.npid;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return LookupOnlineIdReply;
    })();

    shadnet.GetAuthorizationCodeRequest = (function() {

        const GetAuthorizationCodeRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetAuthorizationCodeRequest.prototype.clientId = "";
        GetAuthorizationCodeRequest.prototype.scope = "";

        GetAuthorizationCodeRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.clientId != null && $Object.hasOwnProperty.call(m, "clientId") && m.clientId !== "")
                w.uint32(10).string(m.clientId);
            if (m.scope != null && $Object.hasOwnProperty.call(m, "scope") && m.scope !== "")
                w.uint32(18).string(m.scope);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetAuthorizationCodeRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetAuthorizationCodeRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.clientId = v;
                        else
                            delete m.clientId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.scope = v;
                        else
                            delete m.scope;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetAuthorizationCodeRequest;
    })();

    shadnet.GetAuthorizationCodeReply = (function() {

        const GetAuthorizationCodeReply = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetAuthorizationCodeReply.prototype.code = "";
        GetAuthorizationCodeReply.prototype.expiresIn = 0;

        GetAuthorizationCodeReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.code != null && $Object.hasOwnProperty.call(m, "code") && m.code !== "")
                w.uint32(10).string(m.code);
            if (m.expiresIn != null && $Object.hasOwnProperty.call(m, "expiresIn") && m.expiresIn !== 0)
                w.uint32(16).uint32(m.expiresIn);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetAuthorizationCodeReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetAuthorizationCodeReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.code = v;
                        else
                            delete m.code;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.expiresIn = v;
                        else
                            delete m.expiresIn;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetAuthorizationCodeReply;
    })();

    shadnet.NotifyRoomEvent = (function() {

        const NotifyRoomEvent = function (p) {
            this.binAttrs = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyRoomEvent.prototype.ctxId = 0;
        NotifyRoomEvent.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        NotifyRoomEvent.prototype.event = 0;
        NotifyRoomEvent.prototype.eventCause = 0;
        NotifyRoomEvent.prototype.errorCode = 0;
        NotifyRoomEvent.prototype.member = null;
        NotifyRoomEvent.prototype.binAttrs = $util.emptyArray;
        NotifyRoomEvent.prototype.flags = 0;
        NotifyRoomEvent.prototype.hasPasswdMask = false;
        NotifyRoomEvent.prototype.passwdSlotMask = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        NotifyRoomEvent.prototype.prevOwnerMemberId = 0;

        NotifyRoomEvent.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ctxId != null && $Object.hasOwnProperty.call(m, "ctxId") && m.ctxId !== 0)
                w.uint32(8).uint32(m.ctxId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(16).uint64(m.roomId);
            if (m.event != null && $Object.hasOwnProperty.call(m, "event") && m.event !== 0)
                w.uint32(24).uint32(m.event);
            if (m.eventCause != null && $Object.hasOwnProperty.call(m, "eventCause") && m.eventCause !== 0)
                w.uint32(32).uint32(m.eventCause);
            if (m.errorCode != null && $Object.hasOwnProperty.call(m, "errorCode") && m.errorCode !== 0)
                w.uint32(40).int32(m.errorCode);
            if (m.member != null && $Object.hasOwnProperty.call(m, "member"))
                $root.shadnet.MatchingRoomMemberData.encode(m.member, w.uint32(50).fork(), q + 1).ldelim();
            if (m.binAttrs != null && m.binAttrs.length) {
                for (var i = 0; i < m.binAttrs.length; ++i)
                    $root.shadnet.MatchingBinAttr.encode(m.binAttrs[i], w.uint32(58).fork(), q + 1).ldelim();
            }
            if (m.flags != null && $Object.hasOwnProperty.call(m, "flags") && m.flags !== 0)
                w.uint32(64).uint32(m.flags);
            if (m.hasPasswdMask != null && $Object.hasOwnProperty.call(m, "hasPasswdMask") && m.hasPasswdMask !== false)
                w.uint32(72).bool(m.hasPasswdMask);
            if (m.passwdSlotMask != null && $Object.hasOwnProperty.call(m, "passwdSlotMask") && (typeof m.passwdSlotMask === "object" ? m.passwdSlotMask.low || m.passwdSlotMask.high : m.passwdSlotMask !== 0))
                w.uint32(80).uint64(m.passwdSlotMask);
            if (m.prevOwnerMemberId != null && $Object.hasOwnProperty.call(m, "prevOwnerMemberId") && m.prevOwnerMemberId !== 0)
                w.uint32(88).uint32(m.prevOwnerMemberId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyRoomEvent.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyRoomEvent();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ctxId = v;
                        else
                            delete m.ctxId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.event = v;
                        else
                            delete m.event;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.eventCause = v;
                        else
                            delete m.eventCause;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.errorCode = v;
                        else
                            delete m.errorCode;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        m.member = $root.shadnet.MatchingRoomMemberData.decode(r, r.size(), $undefined, q + 1, m.member);
                        continue;
                    }
                case 7: {
                        if (u !== 2)
                            break;
                        if (!(m.binAttrs && m.binAttrs.length))
                            m.binAttrs = [];
                        m.binAttrs.push($root.shadnet.MatchingBinAttr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.flags = v;
                        else
                            delete m.flags;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasPasswdMask = v;
                        else
                            delete m.hasPasswdMask;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.passwdSlotMask = v;
                        else
                            delete m.passwdSlotMask;
                        continue;
                    }
                case 11: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.prevOwnerMemberId = v;
                        else
                            delete m.prevOwnerMemberId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyRoomEvent;
    })();

    shadnet.NotifyRoomMessage = (function() {

        const NotifyRoomMessage = function (p) {
            this.dstMemberIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        NotifyRoomMessage.prototype.ctxId = 0;
        NotifyRoomMessage.prototype.roomId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        NotifyRoomMessage.prototype.srcMemberId = 0;
        NotifyRoomMessage.prototype.event = 0;
        NotifyRoomMessage.prototype.castType = 0;
        NotifyRoomMessage.prototype.dstMemberIds = $util.emptyArray;
        NotifyRoomMessage.prototype.srcNpid = "";
        NotifyRoomMessage.prototype.srcAccountId = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        NotifyRoomMessage.prototype.srcPlatform = 0;
        NotifyRoomMessage.prototype.msg = $util.newBuffer([]);

        NotifyRoomMessage.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ctxId != null && $Object.hasOwnProperty.call(m, "ctxId") && m.ctxId !== 0)
                w.uint32(8).uint32(m.ctxId);
            if (m.roomId != null && $Object.hasOwnProperty.call(m, "roomId") && (typeof m.roomId === "object" ? m.roomId.low || m.roomId.high : m.roomId !== 0))
                w.uint32(16).uint64(m.roomId);
            if (m.srcMemberId != null && $Object.hasOwnProperty.call(m, "srcMemberId") && m.srcMemberId !== 0)
                w.uint32(24).uint32(m.srcMemberId);
            if (m.event != null && $Object.hasOwnProperty.call(m, "event") && m.event !== 0)
                w.uint32(32).uint32(m.event);
            if (m.castType != null && $Object.hasOwnProperty.call(m, "castType") && m.castType !== 0)
                w.uint32(40).uint32(m.castType);
            if (m.dstMemberIds != null && m.dstMemberIds.length) {
                w.uint32(50).uint32s(m.dstMemberIds);
            }
            if (m.srcNpid != null && $Object.hasOwnProperty.call(m, "srcNpid") && m.srcNpid !== "")
                w.uint32(58).string(m.srcNpid);
            if (m.srcAccountId != null && $Object.hasOwnProperty.call(m, "srcAccountId") && (typeof m.srcAccountId === "object" ? m.srcAccountId.low || m.srcAccountId.high : m.srcAccountId !== 0))
                w.uint32(64).uint64(m.srcAccountId);
            if (m.srcPlatform != null && $Object.hasOwnProperty.call(m, "srcPlatform") && m.srcPlatform !== 0)
                w.uint32(72).uint32(m.srcPlatform);
            if (m.msg != null && $Object.hasOwnProperty.call(m, "msg") && m.msg.length)
                w.uint32(82).bytes(m.msg);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        NotifyRoomMessage.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.NotifyRoomMessage();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.ctxId = v;
                        else
                            delete m.ctxId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.roomId = v;
                        else
                            delete m.roomId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.srcMemberId = v;
                        else
                            delete m.srcMemberId;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.event = v;
                        else
                            delete m.event;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.castType = v;
                        else
                            delete m.castType;
                        continue;
                    }
                case 6: {
                        if (u === 2) {
                            if (!(m.dstMemberIds && m.dstMemberIds.length))
                                m.dstMemberIds = [];
                            r.uint32s(m.dstMemberIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.dstMemberIds && m.dstMemberIds.length))
                            m.dstMemberIds = [];
                        m.dstMemberIds.push(r.uint32());
                        continue;
                    }
                case 7: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.srcNpid = v;
                        else
                            delete m.srcNpid;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.srcAccountId = v;
                        else
                            delete m.srcAccountId;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.srcPlatform = v;
                        else
                            delete m.srcPlatform;
                        continue;
                    }
                case 10: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.msg = v;
                        else
                            delete m.msg;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return NotifyRoomMessage;
    })();

    shadnet.TusVariable = (function() {

        const TusVariable = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusVariable.prototype.ownerNpId = "";
        TusVariable.prototype.set = false;
        TusVariable.prototype.variable = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusVariable.prototype.oldVariable = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusVariable.prototype.lastChangedDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusVariable.prototype.lastChangedAuthorNpId = "";
        TusVariable.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusVariable.prototype.lastChangedAuthorAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;

        TusVariable.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.set != null && $Object.hasOwnProperty.call(m, "set") && m.set !== false)
                w.uint32(16).bool(m.set);
            if (m.variable != null && $Object.hasOwnProperty.call(m, "variable") && (typeof m.variable === "object" ? m.variable.low || m.variable.high : m.variable !== 0))
                w.uint32(24).int64(m.variable);
            if (m.oldVariable != null && $Object.hasOwnProperty.call(m, "oldVariable") && (typeof m.oldVariable === "object" ? m.oldVariable.low || m.oldVariable.high : m.oldVariable !== 0))
                w.uint32(32).int64(m.oldVariable);
            if (m.lastChangedDate != null && $Object.hasOwnProperty.call(m, "lastChangedDate") && (typeof m.lastChangedDate === "object" ? m.lastChangedDate.low || m.lastChangedDate.high : m.lastChangedDate !== 0))
                w.uint32(40).uint64(m.lastChangedDate);
            if (m.lastChangedAuthorNpId != null && $Object.hasOwnProperty.call(m, "lastChangedAuthorNpId") && m.lastChangedAuthorNpId !== "")
                w.uint32(50).string(m.lastChangedAuthorNpId);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(56).int64(m.ownerAccountId);
            if (m.lastChangedAuthorAccountId != null && $Object.hasOwnProperty.call(m, "lastChangedAuthorAccountId") && (typeof m.lastChangedAuthorAccountId === "object" ? m.lastChangedAuthorAccountId.low || m.lastChangedAuthorAccountId.high : m.lastChangedAuthorAccountId !== 0))
                w.uint32(64).int64(m.lastChangedAuthorAccountId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusVariable.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusVariable();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.set = v;
                        else
                            delete m.set;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.variable = v;
                        else
                            delete m.variable;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.oldVariable = v;
                        else
                            delete m.oldVariable;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastChangedDate = v;
                        else
                            delete m.lastChangedDate;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.lastChangedAuthorNpId = v;
                        else
                            delete m.lastChangedAuthorNpId;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastChangedAuthorAccountId = v;
                        else
                            delete m.lastChangedAuthorAccountId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusVariable;
    })();

    shadnet.TusDataStatus = (function() {

        const TusDataStatus = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusDataStatus.prototype.ownerNpId = "";
        TusDataStatus.prototype.set = false;
        TusDataStatus.prototype.lastChangedDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusDataStatus.prototype.lastChangedAuthorNpId = "";
        TusDataStatus.prototype.dataSize = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusDataStatus.prototype.info = $util.newBuffer([]);
        TusDataStatus.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusDataStatus.prototype.lastChangedAuthorAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;

        TusDataStatus.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.set != null && $Object.hasOwnProperty.call(m, "set") && m.set !== false)
                w.uint32(16).bool(m.set);
            if (m.lastChangedDate != null && $Object.hasOwnProperty.call(m, "lastChangedDate") && (typeof m.lastChangedDate === "object" ? m.lastChangedDate.low || m.lastChangedDate.high : m.lastChangedDate !== 0))
                w.uint32(24).uint64(m.lastChangedDate);
            if (m.lastChangedAuthorNpId != null && $Object.hasOwnProperty.call(m, "lastChangedAuthorNpId") && m.lastChangedAuthorNpId !== "")
                w.uint32(34).string(m.lastChangedAuthorNpId);
            if (m.dataSize != null && $Object.hasOwnProperty.call(m, "dataSize") && (typeof m.dataSize === "object" ? m.dataSize.low || m.dataSize.high : m.dataSize !== 0))
                w.uint32(40).uint64(m.dataSize);
            if (m.info != null && $Object.hasOwnProperty.call(m, "info") && m.info.length)
                w.uint32(50).bytes(m.info);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(56).int64(m.ownerAccountId);
            if (m.lastChangedAuthorAccountId != null && $Object.hasOwnProperty.call(m, "lastChangedAuthorAccountId") && (typeof m.lastChangedAuthorAccountId === "object" ? m.lastChangedAuthorAccountId.low || m.lastChangedAuthorAccountId.high : m.lastChangedAuthorAccountId !== 0))
                w.uint32(64).int64(m.lastChangedAuthorAccountId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusDataStatus.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusDataStatus();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.set = v;
                        else
                            delete m.set;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastChangedDate = v;
                        else
                            delete m.lastChangedDate;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.lastChangedAuthorNpId = v;
                        else
                            delete m.lastChangedAuthorNpId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.dataSize = v;
                        else
                            delete m.dataSize;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.info = v;
                        else
                            delete m.info;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastChangedAuthorAccountId = v;
                        else
                            delete m.lastChangedAuthorAccountId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusDataStatus;
    })();

    shadnet.TusSetMultiSlotVariableRequest = (function() {

        const TusSetMultiSlotVariableRequest = function (p) {
            this.slotIds = [];
            this.values = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusSetMultiSlotVariableRequest.prototype.ownerNpId = "";
        TusSetMultiSlotVariableRequest.prototype.slotIds = $util.emptyArray;
        TusSetMultiSlotVariableRequest.prototype.values = $util.emptyArray;
        TusSetMultiSlotVariableRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusSetMultiSlotVariableRequest.prototype.virtualUser = "";

        TusSetMultiSlotVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotIds != null && m.slotIds.length) {
                w.uint32(18).int32s(m.slotIds);
            }
            if (m.values != null && m.values.length) {
                w.uint32(26).int64s(m.values);
            }
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(32).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(42).string(m.virtualUser);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusSetMultiSlotVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusSetMultiSlotVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.slotIds && m.slotIds.length))
                                m.slotIds = [];
                            r.int32s(m.slotIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.slotIds && m.slotIds.length))
                            m.slotIds = [];
                        m.slotIds.push(r.int32());
                        continue;
                    }
                case 3: {
                        if (u === 2) {
                            if (!(m.values && m.values.length))
                                m.values = [];
                            r.int64s(m.values);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.values && m.values.length))
                            m.values = [];
                        m.values.push(r.int64());
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusSetMultiSlotVariableRequest;
    })();

    shadnet.TusGetMultiSlotVariableRequest = (function() {

        const TusGetMultiSlotVariableRequest = function (p) {
            this.slotIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetMultiSlotVariableRequest.prototype.ownerNpId = "";
        TusGetMultiSlotVariableRequest.prototype.slotIds = $util.emptyArray;
        TusGetMultiSlotVariableRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusGetMultiSlotVariableRequest.prototype.virtualUser = "";

        TusGetMultiSlotVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotIds != null && m.slotIds.length) {
                w.uint32(18).int32s(m.slotIds);
            }
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(24).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(34).string(m.virtualUser);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetMultiSlotVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetMultiSlotVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.slotIds && m.slotIds.length))
                                m.slotIds = [];
                            r.int32s(m.slotIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.slotIds && m.slotIds.length))
                            m.slotIds = [];
                        m.slotIds.push(r.int32());
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetMultiSlotVariableRequest;
    })();

    shadnet.TusAddAndGetVariableRequest = (function() {

        const TusAddAndGetVariableRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusAddAndGetVariableRequest.prototype.ownerNpId = "";
        TusAddAndGetVariableRequest.prototype.slotId = 0;
        TusAddAndGetVariableRequest.prototype.inValue = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusAddAndGetVariableRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusAddAndGetVariableRequest.prototype.virtualUser = "";
        TusAddAndGetVariableRequest.prototype.hasAuthorCheck = false;
        TusAddAndGetVariableRequest.prototype.isLastChangedAuthor = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusAddAndGetVariableRequest.prototype.hasDateCheck = false;
        TusAddAndGetVariableRequest.prototype.isLastChangedDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusAddAndGetVariableRequest.prototype.isLastChangedAuthorNpId = "";

        TusAddAndGetVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(16).int32(m.slotId);
            if (m.inValue != null && $Object.hasOwnProperty.call(m, "inValue") && (typeof m.inValue === "object" ? m.inValue.low || m.inValue.high : m.inValue !== 0))
                w.uint32(24).int64(m.inValue);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(32).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(42).string(m.virtualUser);
            if (m.hasAuthorCheck != null && $Object.hasOwnProperty.call(m, "hasAuthorCheck") && m.hasAuthorCheck !== false)
                w.uint32(48).bool(m.hasAuthorCheck);
            if (m.isLastChangedAuthor != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthor") && (typeof m.isLastChangedAuthor === "object" ? m.isLastChangedAuthor.low || m.isLastChangedAuthor.high : m.isLastChangedAuthor !== 0))
                w.uint32(56).int64(m.isLastChangedAuthor);
            if (m.hasDateCheck != null && $Object.hasOwnProperty.call(m, "hasDateCheck") && m.hasDateCheck !== false)
                w.uint32(64).bool(m.hasDateCheck);
            if (m.isLastChangedDate != null && $Object.hasOwnProperty.call(m, "isLastChangedDate") && (typeof m.isLastChangedDate === "object" ? m.isLastChangedDate.low || m.isLastChangedDate.high : m.isLastChangedDate !== 0))
                w.uint32(72).uint64(m.isLastChangedDate);
            if (m.isLastChangedAuthorNpId != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthorNpId") && m.isLastChangedAuthorNpId !== "")
                w.uint32(82).string(m.isLastChangedAuthorNpId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusAddAndGetVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusAddAndGetVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.inValue = v;
                        else
                            delete m.inValue;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 5: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasAuthorCheck = v;
                        else
                            delete m.hasAuthorCheck;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedAuthor = v;
                        else
                            delete m.isLastChangedAuthor;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasDateCheck = v;
                        else
                            delete m.hasDateCheck;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedDate = v;
                        else
                            delete m.isLastChangedDate;
                        continue;
                    }
                case 10: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.isLastChangedAuthorNpId = v;
                        else
                            delete m.isLastChangedAuthorNpId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusAddAndGetVariableRequest;
    })();

    shadnet.TusVariableResponse = (function() {

        const TusVariableResponse = function (p) {
            this.variables = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusVariableResponse.prototype.variables = $util.emptyArray;
        TusVariableResponse.prototype.total = 0;

        TusVariableResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.variables != null && m.variables.length) {
                for (var i = 0; i < m.variables.length; ++i)
                    $root.shadnet.TusVariable.encode(m.variables[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.total != null && $Object.hasOwnProperty.call(m, "total") && m.total !== 0)
                w.uint32(16).uint32(m.total);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusVariableResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusVariableResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.variables && m.variables.length))
                            m.variables = [];
                        m.variables.push($root.shadnet.TusVariable.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.total = v;
                        else
                            delete m.total;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusVariableResponse;
    })();

    shadnet.TusSetDataRequest = (function() {

        const TusSetDataRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusSetDataRequest.prototype.ownerNpId = "";
        TusSetDataRequest.prototype.slotId = 0;
        TusSetDataRequest.prototype.data = $util.newBuffer([]);
        TusSetDataRequest.prototype.info = $util.newBuffer([]);
        TusSetDataRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusSetDataRequest.prototype.virtualUser = "";
        TusSetDataRequest.prototype.hasAuthorCheck = false;
        TusSetDataRequest.prototype.isLastChangedAuthor = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusSetDataRequest.prototype.hasDateCheck = false;
        TusSetDataRequest.prototype.isLastChangedDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusSetDataRequest.prototype.isLastChangedAuthorNpId = "";

        TusSetDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(16).int32(m.slotId);
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(26).bytes(m.data);
            if (m.info != null && $Object.hasOwnProperty.call(m, "info") && m.info.length)
                w.uint32(34).bytes(m.info);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(40).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(50).string(m.virtualUser);
            if (m.hasAuthorCheck != null && $Object.hasOwnProperty.call(m, "hasAuthorCheck") && m.hasAuthorCheck !== false)
                w.uint32(56).bool(m.hasAuthorCheck);
            if (m.isLastChangedAuthor != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthor") && (typeof m.isLastChangedAuthor === "object" ? m.isLastChangedAuthor.low || m.isLastChangedAuthor.high : m.isLastChangedAuthor !== 0))
                w.uint32(64).int64(m.isLastChangedAuthor);
            if (m.hasDateCheck != null && $Object.hasOwnProperty.call(m, "hasDateCheck") && m.hasDateCheck !== false)
                w.uint32(72).bool(m.hasDateCheck);
            if (m.isLastChangedDate != null && $Object.hasOwnProperty.call(m, "isLastChangedDate") && (typeof m.isLastChangedDate === "object" ? m.isLastChangedDate.low || m.isLastChangedDate.high : m.isLastChangedDate !== 0))
                w.uint32(80).uint64(m.isLastChangedDate);
            if (m.isLastChangedAuthorNpId != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthorNpId") && m.isLastChangedAuthorNpId !== "")
                w.uint32(90).string(m.isLastChangedAuthorNpId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusSetDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusSetDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.info = v;
                        else
                            delete m.info;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 6: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasAuthorCheck = v;
                        else
                            delete m.hasAuthorCheck;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedAuthor = v;
                        else
                            delete m.isLastChangedAuthor;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasDateCheck = v;
                        else
                            delete m.hasDateCheck;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedDate = v;
                        else
                            delete m.isLastChangedDate;
                        continue;
                    }
                case 11: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.isLastChangedAuthorNpId = v;
                        else
                            delete m.isLastChangedAuthorNpId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusSetDataRequest;
    })();

    shadnet.TusGetDataRequest = (function() {

        const TusGetDataRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetDataRequest.prototype.ownerNpId = "";
        TusGetDataRequest.prototype.slotId = 0;
        TusGetDataRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusGetDataRequest.prototype.virtualUser = "";

        TusGetDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(16).int32(m.slotId);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(24).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(34).string(m.virtualUser);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetDataRequest;
    })();

    shadnet.TusGetDataResponse = (function() {

        const TusGetDataResponse = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetDataResponse.prototype.status = null;
        TusGetDataResponse.prototype.data = $util.newBuffer([]);

        TusGetDataResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.status != null && $Object.hasOwnProperty.call(m, "status"))
                $root.shadnet.TusDataStatus.encode(m.status, w.uint32(10).fork(), q + 1).ldelim();
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(18).bytes(m.data);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetDataResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetDataResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        m.status = $root.shadnet.TusDataStatus.decode(r, r.size(), $undefined, q + 1, m.status);
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetDataResponse;
    })();

    shadnet.TusGetMultiSlotDataStatusRequest = (function() {

        const TusGetMultiSlotDataStatusRequest = function (p) {
            this.slotIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetMultiSlotDataStatusRequest.prototype.ownerNpId = "";
        TusGetMultiSlotDataStatusRequest.prototype.slotIds = $util.emptyArray;
        TusGetMultiSlotDataStatusRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusGetMultiSlotDataStatusRequest.prototype.virtualUser = "";

        TusGetMultiSlotDataStatusRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotIds != null && m.slotIds.length) {
                w.uint32(18).int32s(m.slotIds);
            }
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(24).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(34).string(m.virtualUser);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetMultiSlotDataStatusRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetMultiSlotDataStatusRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.slotIds && m.slotIds.length))
                                m.slotIds = [];
                            r.int32s(m.slotIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.slotIds && m.slotIds.length))
                            m.slotIds = [];
                        m.slotIds.push(r.int32());
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetMultiSlotDataStatusRequest;
    })();

    shadnet.TusGetMultiUserDataStatusRequest = (function() {

        const TusGetMultiUserDataStatusRequest = function (p) {
            this.ownerNpIds = [];
            this.virtualUsers = [];
            this.ownerAccountIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetMultiUserDataStatusRequest.prototype.slotId = 0;
        TusGetMultiUserDataStatusRequest.prototype.ownerNpIds = $util.emptyArray;
        TusGetMultiUserDataStatusRequest.prototype.virtualUsers = $util.emptyArray;
        TusGetMultiUserDataStatusRequest.prototype.ownerAccountIds = $util.emptyArray;

        TusGetMultiUserDataStatusRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(8).int32(m.slotId);
            if (m.ownerNpIds != null && m.ownerNpIds.length) {
                for (var i = 0; i < m.ownerNpIds.length; ++i)
                    w.uint32(18).string(m.ownerNpIds[i]);
            }
            if (m.virtualUsers != null && m.virtualUsers.length) {
                for (var i = 0; i < m.virtualUsers.length; ++i)
                    w.uint32(26).string(m.virtualUsers[i]);
            }
            if (m.ownerAccountIds != null && m.ownerAccountIds.length) {
                w.uint32(34).int64s(m.ownerAccountIds);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetMultiUserDataStatusRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetMultiUserDataStatusRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.ownerNpIds && m.ownerNpIds.length))
                            m.ownerNpIds = [];
                        m.ownerNpIds.push(r.stringVerify());
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if (!(m.virtualUsers && m.virtualUsers.length))
                            m.virtualUsers = [];
                        m.virtualUsers.push(r.stringVerify());
                        continue;
                    }
                case 4: {
                        if (u === 2) {
                            if (!(m.ownerAccountIds && m.ownerAccountIds.length))
                                m.ownerAccountIds = [];
                            r.int64s(m.ownerAccountIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.ownerAccountIds && m.ownerAccountIds.length))
                            m.ownerAccountIds = [];
                        m.ownerAccountIds.push(r.int64());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetMultiUserDataStatusRequest;
    })();

    shadnet.TusGetFriendsDataStatusRequest = (function() {

        const TusGetFriendsDataStatusRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetFriendsDataStatusRequest.prototype.slotId = 0;
        TusGetFriendsDataStatusRequest.prototype.includeSelf = false;
        TusGetFriendsDataStatusRequest.prototype.max = 0;
        TusGetFriendsDataStatusRequest.prototype.sortType = 0;
        TusGetFriendsDataStatusRequest.prototype.startOffset = 0;

        TusGetFriendsDataStatusRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(8).int32(m.slotId);
            if (m.includeSelf != null && $Object.hasOwnProperty.call(m, "includeSelf") && m.includeSelf !== false)
                w.uint32(16).bool(m.includeSelf);
            if (m.max != null && $Object.hasOwnProperty.call(m, "max") && m.max !== 0)
                w.uint32(24).uint32(m.max);
            if (m.sortType != null && $Object.hasOwnProperty.call(m, "sortType") && m.sortType !== 0)
                w.uint32(32).int32(m.sortType);
            if (m.startOffset != null && $Object.hasOwnProperty.call(m, "startOffset") && m.startOffset !== 0)
                w.uint32(40).uint32(m.startOffset);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetFriendsDataStatusRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetFriendsDataStatusRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.includeSelf = v;
                        else
                            delete m.includeSelf;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.max = v;
                        else
                            delete m.max;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.sortType = v;
                        else
                            delete m.sortType;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.startOffset = v;
                        else
                            delete m.startOffset;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetFriendsDataStatusRequest;
    })();

    shadnet.TusGetFriendsVariableRequest = (function() {

        const TusGetFriendsVariableRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetFriendsVariableRequest.prototype.slotId = 0;
        TusGetFriendsVariableRequest.prototype.includeSelf = false;
        TusGetFriendsVariableRequest.prototype.max = 0;
        TusGetFriendsVariableRequest.prototype.sortType = 0;
        TusGetFriendsVariableRequest.prototype.startOffset = 0;

        TusGetFriendsVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(8).int32(m.slotId);
            if (m.includeSelf != null && $Object.hasOwnProperty.call(m, "includeSelf") && m.includeSelf !== false)
                w.uint32(16).bool(m.includeSelf);
            if (m.max != null && $Object.hasOwnProperty.call(m, "max") && m.max !== 0)
                w.uint32(24).uint32(m.max);
            if (m.sortType != null && $Object.hasOwnProperty.call(m, "sortType") && m.sortType !== 0)
                w.uint32(32).int32(m.sortType);
            if (m.startOffset != null && $Object.hasOwnProperty.call(m, "startOffset") && m.startOffset !== 0)
                w.uint32(40).uint32(m.startOffset);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetFriendsVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetFriendsVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.includeSelf = v;
                        else
                            delete m.includeSelf;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.max = v;
                        else
                            delete m.max;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.sortType = v;
                        else
                            delete m.sortType;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.startOffset = v;
                        else
                            delete m.startOffset;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetFriendsVariableRequest;
    })();

    shadnet.TusDataStatusResponse = (function() {

        const TusDataStatusResponse = function (p) {
            this.statuses = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusDataStatusResponse.prototype.statuses = $util.emptyArray;
        TusDataStatusResponse.prototype.total = 0;

        TusDataStatusResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.statuses != null && m.statuses.length) {
                for (var i = 0; i < m.statuses.length; ++i)
                    $root.shadnet.TusDataStatus.encode(m.statuses[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.total != null && $Object.hasOwnProperty.call(m, "total") && m.total !== 0)
                w.uint32(16).uint32(m.total);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusDataStatusResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusDataStatusResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.statuses && m.statuses.length))
                            m.statuses = [];
                        m.statuses.push($root.shadnet.TusDataStatus.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.total = v;
                        else
                            delete m.total;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusDataStatusResponse;
    })();

    shadnet.TusTryAndSetVariableRequest = (function() {

        const TusTryAndSetVariableRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusTryAndSetVariableRequest.prototype.ownerNpId = "";
        TusTryAndSetVariableRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusTryAndSetVariableRequest.prototype.virtualUser = "";
        TusTryAndSetVariableRequest.prototype.slotId = 0;
        TusTryAndSetVariableRequest.prototype.opeType = 0;
        TusTryAndSetVariableRequest.prototype.value = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusTryAndSetVariableRequest.prototype.hasCompare = false;
        TusTryAndSetVariableRequest.prototype.compareValue = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusTryAndSetVariableRequest.prototype.hasAuthorCheck = false;
        TusTryAndSetVariableRequest.prototype.isLastChangedAuthor = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusTryAndSetVariableRequest.prototype.hasDateCheck = false;
        TusTryAndSetVariableRequest.prototype.isLastChangedDate = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TusTryAndSetVariableRequest.prototype.isLastChangedAuthorNpId = "";

        TusTryAndSetVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(16).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(26).string(m.virtualUser);
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(32).int32(m.slotId);
            if (m.opeType != null && $Object.hasOwnProperty.call(m, "opeType") && m.opeType !== 0)
                w.uint32(40).int32(m.opeType);
            if (m.value != null && $Object.hasOwnProperty.call(m, "value") && (typeof m.value === "object" ? m.value.low || m.value.high : m.value !== 0))
                w.uint32(48).int64(m.value);
            if (m.hasCompare != null && $Object.hasOwnProperty.call(m, "hasCompare") && m.hasCompare !== false)
                w.uint32(56).bool(m.hasCompare);
            if (m.compareValue != null && $Object.hasOwnProperty.call(m, "compareValue") && (typeof m.compareValue === "object" ? m.compareValue.low || m.compareValue.high : m.compareValue !== 0))
                w.uint32(64).int64(m.compareValue);
            if (m.hasAuthorCheck != null && $Object.hasOwnProperty.call(m, "hasAuthorCheck") && m.hasAuthorCheck !== false)
                w.uint32(72).bool(m.hasAuthorCheck);
            if (m.isLastChangedAuthor != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthor") && (typeof m.isLastChangedAuthor === "object" ? m.isLastChangedAuthor.low || m.isLastChangedAuthor.high : m.isLastChangedAuthor !== 0))
                w.uint32(80).int64(m.isLastChangedAuthor);
            if (m.hasDateCheck != null && $Object.hasOwnProperty.call(m, "hasDateCheck") && m.hasDateCheck !== false)
                w.uint32(88).bool(m.hasDateCheck);
            if (m.isLastChangedDate != null && $Object.hasOwnProperty.call(m, "isLastChangedDate") && (typeof m.isLastChangedDate === "object" ? m.isLastChangedDate.low || m.isLastChangedDate.high : m.isLastChangedDate !== 0))
                w.uint32(96).uint64(m.isLastChangedDate);
            if (m.isLastChangedAuthorNpId != null && $Object.hasOwnProperty.call(m, "isLastChangedAuthorNpId") && m.isLastChangedAuthorNpId !== "")
                w.uint32(106).string(m.isLastChangedAuthorNpId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusTryAndSetVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusTryAndSetVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.opeType = v;
                        else
                            delete m.opeType;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.value = v;
                        else
                            delete m.value;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasCompare = v;
                        else
                            delete m.hasCompare;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.compareValue = v;
                        else
                            delete m.compareValue;
                        continue;
                    }
                case 9: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasAuthorCheck = v;
                        else
                            delete m.hasAuthorCheck;
                        continue;
                    }
                case 10: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedAuthor = v;
                        else
                            delete m.isLastChangedAuthor;
                        continue;
                    }
                case 11: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasDateCheck = v;
                        else
                            delete m.hasDateCheck;
                        continue;
                    }
                case 12: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.isLastChangedDate = v;
                        else
                            delete m.isLastChangedDate;
                        continue;
                    }
                case 13: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.isLastChangedAuthorNpId = v;
                        else
                            delete m.isLastChangedAuthorNpId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusTryAndSetVariableRequest;
    })();

    shadnet.TusDeleteMultiSlotDataRequest = (function() {

        const TusDeleteMultiSlotDataRequest = function (p) {
            this.slotIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusDeleteMultiSlotDataRequest.prototype.ownerNpId = "";
        TusDeleteMultiSlotDataRequest.prototype.slotIds = $util.emptyArray;
        TusDeleteMultiSlotDataRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;
        TusDeleteMultiSlotDataRequest.prototype.virtualUser = "";

        TusDeleteMultiSlotDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.slotIds != null && m.slotIds.length) {
                w.uint32(18).int32s(m.slotIds);
            }
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(24).int64(m.ownerAccountId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(34).string(m.virtualUser);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusDeleteMultiSlotDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusDeleteMultiSlotDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.slotIds && m.slotIds.length))
                                m.slotIds = [];
                            r.int32s(m.slotIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.slotIds && m.slotIds.length))
                            m.slotIds = [];
                        m.slotIds.push(r.int32());
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusDeleteMultiSlotDataRequest;
    })();

    shadnet.TusDeleteMultiSlotVariableRequest = (function() {

        const TusDeleteMultiSlotVariableRequest = function (p) {
            this.slotIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusDeleteMultiSlotVariableRequest.prototype.ownerNpId = "";
        TusDeleteMultiSlotVariableRequest.prototype.virtualUser = "";
        TusDeleteMultiSlotVariableRequest.prototype.slotIds = $util.emptyArray;
        TusDeleteMultiSlotVariableRequest.prototype.ownerAccountId = $util.Long ? $util.Long.fromBits(0,0,false) : 0;

        TusDeleteMultiSlotVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.ownerNpId != null && $Object.hasOwnProperty.call(m, "ownerNpId") && m.ownerNpId !== "")
                w.uint32(10).string(m.ownerNpId);
            if (m.virtualUser != null && $Object.hasOwnProperty.call(m, "virtualUser") && m.virtualUser !== "")
                w.uint32(18).string(m.virtualUser);
            if (m.slotIds != null && m.slotIds.length) {
                w.uint32(26).int32s(m.slotIds);
            }
            if (m.ownerAccountId != null && $Object.hasOwnProperty.call(m, "ownerAccountId") && (typeof m.ownerAccountId === "object" ? m.ownerAccountId.low || m.ownerAccountId.high : m.ownerAccountId !== 0))
                w.uint32(32).int64(m.ownerAccountId);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusDeleteMultiSlotVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusDeleteMultiSlotVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.ownerNpId = v;
                        else
                            delete m.ownerNpId;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.virtualUser = v;
                        else
                            delete m.virtualUser;
                        continue;
                    }
                case 3: {
                        if (u === 2) {
                            if (!(m.slotIds && m.slotIds.length))
                                m.slotIds = [];
                            r.int32s(m.slotIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.slotIds && m.slotIds.length))
                            m.slotIds = [];
                        m.slotIds.push(r.int32());
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.int64()) === "object" ? v.low || v.high : v !== 0)
                            m.ownerAccountId = v;
                        else
                            delete m.ownerAccountId;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusDeleteMultiSlotVariableRequest;
    })();

    shadnet.TusGetMultiUserVariableRequest = (function() {

        const TusGetMultiUserVariableRequest = function (p) {
            this.ownerAccountIds = [];
            this.virtualUsers = [];
            this.ownerNpIds = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TusGetMultiUserVariableRequest.prototype.slotId = 0;
        TusGetMultiUserVariableRequest.prototype.ownerAccountIds = $util.emptyArray;
        TusGetMultiUserVariableRequest.prototype.virtualUsers = $util.emptyArray;
        TusGetMultiUserVariableRequest.prototype.ownerNpIds = $util.emptyArray;

        TusGetMultiUserVariableRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(8).int32(m.slotId);
            if (m.ownerAccountIds != null && m.ownerAccountIds.length) {
                w.uint32(18).int64s(m.ownerAccountIds);
            }
            if (m.virtualUsers != null && m.virtualUsers.length) {
                for (var i = 0; i < m.virtualUsers.length; ++i)
                    w.uint32(26).string(m.virtualUsers[i]);
            }
            if (m.ownerNpIds != null && m.ownerNpIds.length) {
                for (var i = 0; i < m.ownerNpIds.length; ++i)
                    w.uint32(34).string(m.ownerNpIds[i]);
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TusGetMultiUserVariableRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TusGetMultiUserVariableRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 2: {
                        if (u === 2) {
                            if (!(m.ownerAccountIds && m.ownerAccountIds.length))
                                m.ownerAccountIds = [];
                            r.int64s(m.ownerAccountIds);
                            continue;
                        }
                        if (u !== 0)
                            break;
                        if (!(m.ownerAccountIds && m.ownerAccountIds.length))
                            m.ownerAccountIds = [];
                        m.ownerAccountIds.push(r.int64());
                        continue;
                    }
                case 3: {
                        if (u !== 2)
                            break;
                        if (!(m.virtualUsers && m.virtualUsers.length))
                            m.virtualUsers = [];
                        m.virtualUsers.push(r.stringVerify());
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if (!(m.ownerNpIds && m.ownerNpIds.length))
                            m.ownerNpIds = [];
                        m.ownerNpIds.push(r.stringVerify());
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TusGetMultiUserVariableRequest;
    })();

    shadnet.TssGetDataRequest = (function() {

        const TssGetDataRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TssGetDataRequest.prototype.slotId = 0;
        TssGetDataRequest.prototype.hasOffset = false;
        TssGetDataRequest.prototype.offset = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TssGetDataRequest.prototype.hasLastByte = false;
        TssGetDataRequest.prototype.lastByte = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TssGetDataRequest.prototype.hasIfParam = false;
        TssGetDataRequest.prototype.ifType = 0;
        TssGetDataRequest.prototype.ifLastModified = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        TssGetDataRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.slotId != null && $Object.hasOwnProperty.call(m, "slotId") && m.slotId !== 0)
                w.uint32(8).int32(m.slotId);
            if (m.hasOffset != null && $Object.hasOwnProperty.call(m, "hasOffset") && m.hasOffset !== false)
                w.uint32(16).bool(m.hasOffset);
            if (m.offset != null && $Object.hasOwnProperty.call(m, "offset") && (typeof m.offset === "object" ? m.offset.low || m.offset.high : m.offset !== 0))
                w.uint32(24).uint64(m.offset);
            if (m.hasLastByte != null && $Object.hasOwnProperty.call(m, "hasLastByte") && m.hasLastByte !== false)
                w.uint32(32).bool(m.hasLastByte);
            if (m.lastByte != null && $Object.hasOwnProperty.call(m, "lastByte") && (typeof m.lastByte === "object" ? m.lastByte.low || m.lastByte.high : m.lastByte !== 0))
                w.uint32(40).uint64(m.lastByte);
            if (m.hasIfParam != null && $Object.hasOwnProperty.call(m, "hasIfParam") && m.hasIfParam !== false)
                w.uint32(48).bool(m.hasIfParam);
            if (m.ifType != null && $Object.hasOwnProperty.call(m, "ifType") && m.ifType !== 0)
                w.uint32(56).int32(m.ifType);
            if (m.ifLastModified != null && $Object.hasOwnProperty.call(m, "ifLastModified") && (typeof m.ifLastModified === "object" ? m.ifLastModified.low || m.ifLastModified.high : m.ifLastModified !== 0))
                w.uint32(64).uint64(m.ifLastModified);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TssGetDataRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TssGetDataRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.slotId = v;
                        else
                            delete m.slotId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasOffset = v;
                        else
                            delete m.hasOffset;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.offset = v;
                        else
                            delete m.offset;
                        continue;
                    }
                case 4: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasLastByte = v;
                        else
                            delete m.hasLastByte;
                        continue;
                    }
                case 5: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastByte = v;
                        else
                            delete m.lastByte;
                        continue;
                    }
                case 6: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.hasIfParam = v;
                        else
                            delete m.hasIfParam;
                        continue;
                    }
                case 7: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.ifType = v;
                        else
                            delete m.ifType;
                        continue;
                    }
                case 8: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.ifLastModified = v;
                        else
                            delete m.ifLastModified;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TssGetDataRequest;
    })();

    shadnet.TssGetDataResponse = (function() {

        const TssGetDataResponse = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TssGetDataResponse.prototype.statusCodeType = 0;
        TssGetDataResponse.prototype.lastModified = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TssGetDataResponse.prototype.contentLength = $util.Long ? $util.Long.fromBits(0,0,true) : 0;
        TssGetDataResponse.prototype.data = $util.newBuffer([]);

        TssGetDataResponse.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.statusCodeType != null && $Object.hasOwnProperty.call(m, "statusCodeType") && m.statusCodeType !== 0)
                w.uint32(8).int32(m.statusCodeType);
            if (m.lastModified != null && $Object.hasOwnProperty.call(m, "lastModified") && (typeof m.lastModified === "object" ? m.lastModified.low || m.lastModified.high : m.lastModified !== 0))
                w.uint32(16).uint64(m.lastModified);
            if (m.contentLength != null && $Object.hasOwnProperty.call(m, "contentLength") && (typeof m.contentLength === "object" ? m.contentLength.low || m.contentLength.high : m.contentLength !== 0))
                w.uint32(24).uint64(m.contentLength);
            if (m.data != null && $Object.hasOwnProperty.call(m, "data") && m.data.length)
                w.uint32(34).bytes(m.data);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TssGetDataResponse.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TssGetDataResponse();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.statusCodeType = v;
                        else
                            delete m.statusCodeType;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.lastModified = v;
                        else
                            delete m.lastModified;
                        continue;
                    }
                case 3: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.contentLength = v;
                        else
                            delete m.contentLength;
                        continue;
                    }
                case 4: {
                        if (u !== 2)
                            break;
                        if ((v = r.bytes()).length)
                            m.data = v;
                        else
                            delete m.data;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TssGetDataResponse;
    })();

    shadnet.TrophyEntry = (function() {

        const TrophyEntry = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        TrophyEntry.prototype.trophyId = 0;
        TrophyEntry.prototype.timestamp = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        TrophyEntry.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.trophyId != null && $Object.hasOwnProperty.call(m, "trophyId") && m.trophyId !== 0)
                w.uint32(8).int32(m.trophyId);
            if (m.timestamp != null && $Object.hasOwnProperty.call(m, "timestamp") && (typeof m.timestamp === "object" ? m.timestamp.low || m.timestamp.high : m.timestamp !== 0))
                w.uint32(16).uint64(m.timestamp);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        TrophyEntry.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.TrophyEntry();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.trophyId = v;
                        else
                            delete m.trophyId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.timestamp = v;
                        else
                            delete m.timestamp;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return TrophyEntry;
    })();

    shadnet.UnlockTrophyRequest = (function() {

        const UnlockTrophyRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        UnlockTrophyRequest.prototype.trophyId = 0;
        UnlockTrophyRequest.prototype.timestamp = $util.Long ? $util.Long.fromBits(0,0,true) : 0;

        UnlockTrophyRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.trophyId != null && $Object.hasOwnProperty.call(m, "trophyId") && m.trophyId !== 0)
                w.uint32(8).int32(m.trophyId);
            if (m.timestamp != null && $Object.hasOwnProperty.call(m, "timestamp") && (typeof m.timestamp === "object" ? m.timestamp.low || m.timestamp.high : m.timestamp !== 0))
                w.uint32(16).uint64(m.timestamp);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        UnlockTrophyRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.UnlockTrophyRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.int32())
                            m.trophyId = v;
                        else
                            delete m.trophyId;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (typeof (v = r.uint64()) === "object" ? v.low || v.high : v !== 0)
                            m.timestamp = v;
                        else
                            delete m.timestamp;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return UnlockTrophyRequest;
    })();

    shadnet.SyncTrophiesRequest = (function() {

        const SyncTrophiesRequest = function (p) {
            this.trophies = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SyncTrophiesRequest.prototype.trophies = $util.emptyArray;

        SyncTrophiesRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.trophies != null && m.trophies.length) {
                for (var i = 0; i < m.trophies.length; ++i)
                    $root.shadnet.TrophyEntry.encode(m.trophies[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SyncTrophiesRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SyncTrophiesRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.trophies && m.trophies.length))
                            m.trophies = [];
                        m.trophies.push($root.shadnet.TrophyEntry.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SyncTrophiesRequest;
    })();

    shadnet.SyncTrophiesReply = (function() {

        const SyncTrophiesReply = function (p) {
            this.trophies = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SyncTrophiesReply.prototype.trophies = $util.emptyArray;

        SyncTrophiesReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.trophies != null && m.trophies.length) {
                for (var i = 0; i < m.trophies.length; ++i)
                    $root.shadnet.TrophyEntry.encode(m.trophies[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SyncTrophiesReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SyncTrophiesReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.trophies && m.trophies.length))
                            m.trophies = [];
                        m.trophies.push($root.shadnet.TrophyEntry.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SyncTrophiesReply;
    })();

    shadnet.SetClientVersionRequest = (function() {

        const SetClientVersionRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetClientVersionRequest.prototype.version = "";

        SetClientVersionRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.version != null && $Object.hasOwnProperty.call(m, "version") && m.version !== "")
                w.uint32(10).string(m.version);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetClientVersionRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetClientVersionRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.version = v;
                        else
                            delete m.version;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetClientVersionRequest;
    })();

    shadnet.SetSignalingAddrRequest = (function() {

        const SetSignalingAddrRequest = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        SetSignalingAddrRequest.prototype.addr = "";
        SetSignalingAddrRequest.prototype.port = 0;

        SetSignalingAddrRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.addr != null && $Object.hasOwnProperty.call(m, "addr") && m.addr !== "")
                w.uint32(10).string(m.addr);
            if (m.port != null && $Object.hasOwnProperty.call(m, "port") && m.port !== 0)
                w.uint32(16).uint32(m.port);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        SetSignalingAddrRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.SetSignalingAddrRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.addr = v;
                        else
                            delete m.addr;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.port = v;
                        else
                            delete m.port;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return SetSignalingAddrRequest;
    })();

    shadnet.RelayAddr = (function() {

        const RelayAddr = function (p) {
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        RelayAddr.prototype.addr = "";
        RelayAddr.prototype.port = 0;

        RelayAddr.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.addr != null && $Object.hasOwnProperty.call(m, "addr") && m.addr !== "")
                w.uint32(10).string(m.addr);
            if (m.port != null && $Object.hasOwnProperty.call(m, "port") && m.port !== 0)
                w.uint32(16).uint32(m.port);
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        RelayAddr.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.RelayAddr();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if ((v = r.stringVerify()).length)
                            m.addr = v;
                        else
                            delete m.addr;
                        continue;
                    }
                case 2: {
                        if (u !== 0)
                            break;
                        if (v = r.uint32())
                            m.port = v;
                        else
                            delete m.port;
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return RelayAddr;
    })();

    shadnet.GetRelaysRequest = (function() {

        const GetRelaysRequest = function (p) {
            this.reachable = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRelaysRequest.prototype.serving = false;
        GetRelaysRequest.prototype.reachable = $util.emptyArray;

        GetRelaysRequest.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.serving != null && $Object.hasOwnProperty.call(m, "serving") && m.serving !== false)
                w.uint32(8).bool(m.serving);
            if (m.reachable != null && m.reachable.length) {
                for (var i = 0; i < m.reachable.length; ++i)
                    $root.shadnet.RelayAddr.encode(m.reachable[i], w.uint32(18).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRelaysRequest.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m, v;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRelaysRequest();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 0)
                            break;
                        if (v = r.bool())
                            m.serving = v;
                        else
                            delete m.serving;
                        continue;
                    }
                case 2: {
                        if (u !== 2)
                            break;
                        if (!(m.reachable && m.reachable.length))
                            m.reachable = [];
                        m.reachable.push($root.shadnet.RelayAddr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRelaysRequest;
    })();

    shadnet.GetRelaysReply = (function() {

        const GetRelaysReply = function (p) {
            this.relays = [];
            if (p)
                for (var ks = $Object.keys(p), i = 0; i < ks.length; ++i)
                    if (p[ks[i]] != null && ks[i] !== "__proto__")
                        this[ks[i]] = p[ks[i]];
        };

        GetRelaysReply.prototype.relays = $util.emptyArray;

        GetRelaysReply.encode = function (m, w, q) {
            if (!w)
                w = $Writer.create();
            if (q === $undefined)
                q = 0;
            if (q > $util.recursionLimit)
                throw $Error("max depth exceeded");
            if (m.relays != null && m.relays.length) {
                for (var i = 0; i < m.relays.length; ++i)
                    $root.shadnet.RelayAddr.encode(m.relays[i], w.uint32(10).fork(), q + 1).ldelim();
            }
            if (m.$unknowns != null && $Object.hasOwnProperty.call(m, "$unknowns"))
                for (var i = 0; i < m.$unknowns.length; ++i)
                    w.raw(m.$unknowns[i]);
            return w;
        };

        GetRelaysReply.decode = function (r, l, z, q, g) {
            if (!(r instanceof $Reader))
                r = $Reader.create(r);
            if (q === $undefined)
                q = 0;
            if (q > $Reader.recursionLimit)
                throw $Error("max depth exceeded");
            var c, m;
            if (l === $undefined)
                c = r.len;
            else {
                c = r.pos + l;
                if (c > r.len)
                    throw $RangeError("index out of range");
                l = r.len;
                r.len = c;
            }
            m = g || new $root.shadnet.GetRelaysReply();
            while (r.pos < c) {
                var s = r.pos;
                var t = r.tag();
                if (t === z) {
                    z = $undefined;
                    break;
                }
                var u = t & 7;
                switch (t >>>= 3) {
                case 1: {
                        if (u !== 2)
                            break;
                        if (!(m.relays && m.relays.length))
                            m.relays = [];
                        m.relays.push($root.shadnet.RelayAddr.decode(r, r.size(), $undefined, q + 1));
                        continue;
                    }
                }
                r.skipType(u, q, t);
                if (!r.discardUnknown) {
                    $util.makeProp(m, "$unknowns", false);
                    (m.$unknowns || (m.$unknowns = [])).push(r.raw(s, r.pos));
                }
            }
            if (l !== $undefined) {
                if (r.pos !== c)
                    throw $RangeError("index out of range");
                r.len = l;
            }
            if (z !== $undefined)
                throw $Error("missing end group");
            return m;
        };

        return GetRelaysReply;
    })();

    return shadnet;
})();

export {
  $root as default
};
