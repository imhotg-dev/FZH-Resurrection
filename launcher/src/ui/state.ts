import {
  DEFAULT_SETTINGS,
  type AppInfo,
  type ControllerCheck,
  type AudioDevices,
  type Backend,
  type DumpInfo,
  type DumpKind,
  type FriendsState,
  type Hardware,
  type GameFiles,
  type InstallInfo,
  type InstallPlan,
  type InstallProgress,
  type NatType,
  type RelayList,
  type Leftover,
  type Msg,
  type ServerStatus,
  type Session,
  type Settings,
  type ShaderCacheState,
  type ShaderPackState,
  type UpdateProgress,
} from "../backend";
import { t } from "../i18n";
import type { ScreenId } from "./meta";

export let backend: Backend;
export function setBackend(b: Backend): void {
  backend = b;
}

export const APP = t("app.name");

export const S: Settings = { ...DEFAULT_SETTINGS };
export const SAVED: Settings = { ...DEFAULT_SETTINGS };

export type AvatarChoice = number | "img";

export const PR = {
  in: false,
  id: "",
  av: 0 as AvatarChoice,
  img: null as string | null,
  email: "",
  newf: "",
  /** Another launcher, a game or another PC holds the account: a launch is refused until it lets go. */
  elsewhere: false,
};

export const DP = { id: "", av: 0 as AvatarChoice, img: null as string | null };

/** The recovery code of the account just registered, shown once until the player confirms they saved it; empty otherwise. */
export const REC = { code: "", problem: null as Msg | null };

export const app = {
  scr: "play" as ScreenId,
  run: false,
  stopping: false,
  log: [] as [string, Msg][],
  wz: 0 as number | null,
  host: false,
  info: { launcherVersion: "", emulatorCommit: "", defaultServer: "", updates: false, hosting: false } as AppInfo,
  devices: { inputs: [], outputs: [] } as AudioDevices,
  pub: { online: false, players: null, region: "", network: false, progression: false } as ServerStatus,
  friends: { friends: [], incoming: [], outgoing: [] } as FriendsState,
  /** Who invited the player to a match since the game last started, newest first. */
  invites: [] as string[],
};

/** Game files. prep: 0 not prepared, 1 preparing, 2 ready. err/found: the last rejected folder; note: a rejected counterpart; prepErr: the last preparation error. */
export const F = {
  base: null as DumpInfo | null,
  update: null as DumpInfo | null,
  prep: 0 as 0 | 1 | 2,
  err: null as Msg | null,
  found: null as Msg | null,
  note: null as Msg | null,
  prepErr: null as Msg | null,
  /** Where the chosen PKG files are extracted; null when neither half is a PKG file. */
  inst: null as InstallInfo | null,
  leftovers: [] as Leftover[],
  /** What installing needs at the current location; planErr when the PKG files could not be read. */
  plan: null as InstallPlan | null,
  planErr: null as Msg | null,
  instErr: null as Msg | null,
  prog: null as InstallProgress | null,
  /** When the running installation started and how much was there then, for the time left. */
  progStart: null as { t: number; done: number } | null,
};

/** The half still to choose after the game folder held only one. */
export const missing = (): DumpKind | null => (F.base && !F.update ? "update" : F.update && !F.base ? "base" : null);

export const pkgChosen = (): boolean => F.base?.source === "pkg" || F.update?.source === "pkg";

/** A PKG file is chosen and not extracted yet. */
export const needsInstall = (): boolean => pkgChosen() && !F.inst?.complete;

export const installing = (): boolean => !!F.inst?.running;

export function applyFiles(files: GameFiles): void {
  F.base = files.base;
  F.update = files.update;
  F.prep = files.prepared ? 2 : 0;
  F.inst = files.install;
  F.leftovers = files.leftovers;
}

export const CHECK: ControllerCheck = { profile: "", presses: {} };

export const CACHE: ShaderCacheState = { status: "ready", round: 0, rounds: 8, minRounds: 2, roundSeconds: 0 };

export const SP: ShaderPackState = { status: "pending", percent: 0, pipelines: null, added: null, reason: null, blocksPlay: false, storeBytes: 0 };

/** The shaders are being prepared from the game files, or a newer shared list downloads: no game until it ends. */
export const shadersBusy = (): boolean => SP.status === "preparing" || SP.status === "downloading";

export type UpdatePhase = "idle" | "checking" | "latest" | "available" | "downloading" | "ready" | "failed";

export const UPD = {
  cur: "",
  next: "",
  notes: [] as string[],
  phase: "idle" as UpdatePhase,
  hidden: false,
  prog: null as UpdateProgress | null,
  err: null as Msg | null,
};

/** The relay list of `server` ("" for the community server). data: undefined until the first answer, null when the server has no list; failed: the last request got no answer; asked: when the last request started. */
export const HW: Hardware = { ramMb: null, gpuName: null, vramMb: null };

/** The NAT type, asked once per start. data: undefined until the first answer. */
export const NAT = { data: undefined as NatType | undefined, busy: false };
export const RELAYS = { server: "", data: undefined as RelayList | null | undefined, failed: false, asked: 0, busy: false };

export const ts = (): string => new Date().toTimeString().slice(0, 8);

/** A log line: a translatable message, or raw text (emulator output). */
export function log(m: Msg | string, time = ts()): void {
  app.log.push([time, typeof m === "string" ? { message: m } : m]);
  if (app.log.length > 80) app.log.shift();
}

export const logMsg = (key: string, params: Msg["params"] = {}): Msg => ({ key, params });

export const dirtyS = (): boolean => (Object.keys(S) as (keyof Settings)[]).some((k) => S[k] !== SAVED[k]);
export const dirtyP = (): boolean => PR.in && (DP.id !== PR.id || DP.av !== PR.av || DP.img !== PR.img);
export const dirty = (): boolean => dirtyS() || dirtyP();

/** The `{server}` parameter: "community server" or "private server <address>", without the article. */
export const srvName = (): Msg =>
  SAVED.usePrivateServer ? { key: "server.private", params: { address: SAVED.privateServer } } : { key: "server.official" };

export const canPlay = (): boolean => F.prep === 2 && PR.in && CACHE.status !== "warming" && !installing() && !shadersBusy();

export function applySession(s: Session): void {
  PR.in = true;
  PR.id = s.onlineId;
  PR.av = s.avatar === "image" ? "img" : s.avatar;
  PR.img = s.image;
  PR.email = s.email;
  Object.assign(DP, { id: PR.id, av: PR.av, img: PR.img });
}

export function setSetting(k: keyof Settings, v: unknown): void {
  (S as unknown as Record<string, unknown>)[k] = v;
}
