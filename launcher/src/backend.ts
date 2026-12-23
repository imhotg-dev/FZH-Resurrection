import type { MockHooks } from "./backend.mock";
import { LANGS, t, tr, type Lang, type Msg, type Params } from "./i18n";

export type { Msg } from "./i18n";

export type LauncherLanguage = Lang;
export const LAUNCHER_LANGUAGES: readonly LauncherLanguage[] = LANGS;

export const GAME_LANGUAGES = ["default", "it-IT", "en-US", "en-GB", "fr-FR", "de-DE", "es-ES", "pt-PT", "ru-RU", "pl-PL"] as const;
export type GameLanguage = (typeof GAME_LANGUAGES)[number];

export const FRAME_RATES = ["60", "90", "120"] as const;
export type FrameRate = (typeof FRAME_RATES)[number];

export const PIXEL_DENSITIES = ["0.5", "0.7", "0.85", "1.0", "1.2", "1.4", "1.6", "1.8", "2.0"] as const;
export type PixelDensity = (typeof PIXEL_DENSITIES)[number];

export const SHADOW_QUALITIES = ["0", "1", "2", "3", "4", "5"] as const;
export type ShadowQuality = (typeof SHADOW_QUALITIES)[number];

export const SHADOW_RESOLUTIONS = ["512", "1024", "2048", "4096"] as const;
export const AMBIENT_OCCLUSION_LEVELS = ["0", "1", "2", "3"] as const;
export const REFLECTION_QUALITIES = ["0", "1", "2", "3", "4"] as const;
export const DETAIL_MODES = ["0", "1", "2"] as const;
export const TEXTURE_POOLS = ["1000", "1200", "1500", "2000", "3000"] as const;
export const EFFECTS = ["default", "high", "max"] as const;

export const ANISOTROPIC_FILTERS = ["4", "8", "16"] as const;
export type AnisotropicFiltering = (typeof ANISOTROPIC_FILTERS)[number];

export const ANTIALIASING_MODES = ["none", "taa", "msaa"] as const;
export type Antialiasing = (typeof ANTIALIASING_MODES)[number];

/** The inputs of the headset's controllers a gamepad button can be bound to, or none. */
export const CONTROLLER_INPUTS = ["a", "b", "x", "y", "lgrip", "rgrip", "ltrigger", "rtrigger", "lstick", "rstick", "menu", "none"] as const;
export type ControllerInput = (typeof CONTROLLER_INPUTS)[number];

/** The input held while the right stick gives the directional buttons. */
export const DPAD_SHIFTS = ["rgrip", "lgrip", "menu", "rstick"] as const;
export type DpadShift = (typeof DPAD_SHIFTS)[number];

/** Where the left stick walks: where the weapon points (as in the game) or where the head faces. */
export const WALK_DIRECTIONS = ["weapon", "head"] as const;
export type WalkDirection = (typeof WALK_DIRECTIONS)[number];
export const GUN_HANDS = ["right", "left"] as const;
export type GunHand = (typeof GUN_HANDS)[number];

/** Whose field of view the game draws: the headset's own or a PlayStation VR's. */
export const FOV_SOURCES = ["headset", "psvr"] as const;
export type FovSource = (typeof FOV_SOURCES)[number];

export interface Settings {
  launcherLanguage: LauncherLanguage;
  /** "off", "default" or an id from listAudioDevices().inputs */
  microphone: string;
  /** "default" or an id from listAudioDevices().outputs */
  audioOutput: string;
  gameLanguage: GameLanguage;
  gripRight: number;
  gripUp: number;
  gripForward: number;
  /** Degrees: muzzle up, muzzle to the right, clockwise seen from behind. */
  gripPitch: number;
  gripYaw: number;
  gripRoll: number;
  /** The input of the headset's controllers each gamepad button is bound to (SHADPS4_XR_BINDINGS). */
  bindCross: ControllerInput;
  bindCircle: ControllerInput;
  bindSquare: ControllerInput;
  bindTriangle: ControllerInput;
  bindL1: ControllerInput;
  bindR1: ControllerInput;
  bindL2: ControllerInput;
  bindR2: ControllerInput;
  bindL3: ControllerInput;
  bindR3: ControllerInput;
  bindOptions: ControllerInput;
  /** Held while the right stick gives the directional buttons (SHADPS4_XR_DPAD_SHIFT). */
  dpadShift: DpadShift;
  /** SHADPS4_VR_MOVE_DIRECTION=head for "head". */
  walkDirection: WalkDirection;
  frameRate: FrameRate;
  asyncShaders: boolean;
  pixelDensity: PixelDensity;
  sharpness: number;
  /** Percent, 100 for the picture as the game draws it (SHADPS4_VR_BRIGHTNESS). */
  brightness: number;
  /** SHADPS4_VR_FOV_OF=headset for "headset": fieldOfView is then a share of the headset's own. */
  fovSource: FovSource;
  fieldOfView: number;
  shadowQuality: ShadowQuality;
  anisotropicFiltering: AnisotropicFiltering;
  antialiasing: Antialiasing;
  shadowResolution: (typeof SHADOW_RESOLUTIONS)[number];
  /** r.Shadow.DistanceScale, 1 as the game has it. */
  shadowDistance: number;
  /** r.ViewDistanceScale, 1 as the game has it. */
  viewDistance: number;
  ambientOcclusion: (typeof AMBIENT_OCCLUSION_LEVELS)[number];
  reflections: (typeof REFLECTION_QUALITIES)[number];
  detailMode: (typeof DETAIL_MODES)[number];
  texturePool: (typeof TEXTURE_POOLS)[number];
  effects: (typeof EFFECTS)[number];
  /** Frames per second in the game window (emulator --show-fps). */
  fpsCounter: boolean;
  /** Frame timing in the emulator log (SHADPS4_FRAME_STATS=1). */
  frameStats: boolean;
  /** Mod: no "face the camera" warning when the player turns round (optional game patch). */
  modFreeTurn: boolean;
  /** Mod: the game shows the headset controllers' buttons, as they are bound, where it shows PlayStation ones. */
  modControllerIcons: boolean;
  /** Mod: the other controller near the foregrip aims with both hands, without the full VR mode (SHADPS4_VR_TWO_HAND=1). */
  modTwoHandAim: boolean;
  /** Mod: in the full VR mode, two quick squeezes of the front grip keep the hand on it (SHADPS4_VR_GRIP_LOCK=1). */
  modGripDoubleLock: boolean;
  /** Mod: in the full VR mode, night vision goggles on dark maps (SHADPS4_VR_NIGHT_VISION=1). */
  modNightVision: boolean;
  /** Mod: Prepper and Cargo played at night (SHADPS4_VR_NIGHT_MAPS). */
  modNightPrepper: boolean;
  modNightCargo: boolean;
  /** Mod: the very dark maps lighter and Docks darker (SHADPS4_VR_MAP_BRIGHTNESS=1). */
  modMapBrightness: boolean;
  /** Mod: the full VR mode (free arm, reloading by hand, equipment from the body, head lift, fixed controls), stored under its old name (SHADPS4_VR_FULL_MODE=1). */
  modManualReload: boolean;
  /** The full VR mode's gun hand (SHADPS4_XR_PAD_HAND): with "left" the game plays left-handed and the controls are mirrored. */
  gunHand: GunHand;
  /** Floating dust round the player (SHADPS4_VR_DUST=1). */
  dust: boolean;
  /** No film grain, colour fringing, depth of field or motion blur (pak entries). */
  cleanPicture: boolean;
  /** Look for the original project's launcher updates; off in this build by default. */
  checkUpdates: boolean;
  /** Friends see the player as offline. Only setAppearOffline changes it; saveSettings keeps the stored value. */
  appearOffline: boolean;
  usePrivateServer: boolean;
  privateServer: string;
}

export const DEFAULT_SETTINGS: Settings = {
  launcherLanguage: "en",
  microphone: "default",
  audioOutput: "default",
  gameLanguage: "default",
  gripRight: 0,
  gripUp: 0.07,
  gripForward: 0.3,
  gripPitch: 0,
  gripYaw: 0,
  gripRoll: 0,
  bindCross: "a",
  bindCircle: "x",
  bindSquare: "b",
  bindTriangle: "y",
  bindL1: "lgrip",
  bindR1: "rgrip",
  bindL2: "ltrigger",
  bindR2: "rtrigger",
  bindL3: "lstick",
  bindR3: "rstick",
  bindOptions: "menu",
  dpadShift: "rgrip",
  walkDirection: "weapon",
  frameRate: "90",
  asyncShaders: true,
  pixelDensity: "1.0",
  sharpness: 0,
  brightness: 100,
  fovSource: "headset",
  fieldOfView: 100,
  shadowQuality: "3",
  anisotropicFiltering: "4",
  antialiasing: "none",
  shadowResolution: "2048",
  shadowDistance: 1,
  viewDistance: 1,
  ambientOcclusion: "0",
  reflections: "0",
  detailMode: "2",
  texturePool: "1200",
  effects: "default",
  fpsCounter: false,
  frameStats: false,
  modFreeTurn: false,
  modTwoHandAim: false,
  modGripDoubleLock: false,
  modNightVision: false,
  modNightPrepper: false,
  modNightCargo: false,
  modMapBrightness: false,
  modControllerIcons: false,
  modManualReload: false,
  gunHand: "right",
  dust: false,
  cleanPicture: true,
  checkUpdates: true,
  appearOffline: false,
  usePrivateServer: false,
  privateServer: "",
};

export interface AudioDevice {
  id: string;
  label: string;
}

export interface AudioDevices {
  inputs: AudioDevice[];
  outputs: AudioDevice[];
}

export type DumpKind = "base" | "update";
/** Which folder dialog: the game folder, the missing half after one was recognised, or where PKG files are installed. */
export type PickKind = "game" | DumpKind | "install";
/** A folder used in place, or a PKG file the launcher extracts first. */
export type DumpSource = "folder" | "pkg";

export interface DumpInfo {
  path: string;
  titleId: string;
  region: string;
  /** As in param.sfo, e.g. "01.00" or "01.83" */
  version: string;
  source: DumpSource;
}

/** Where the chosen PKG files are extracted. */
export interface InstallInfo {
  /** The parent folder the player chose (default under the launcher data folder). */
  location: string;
  /** The game folder inside it, e.g. <location>\\CUSA11182. */
  target: string;
  complete: boolean;
  running: boolean;
  /** Bytes of the game already extracted there. */
  size: number;
}

/** A folder extracted earlier from PKG files that the current choice does not use. */
export interface Leftover {
  target: string;
  size: number;
}

export interface InstallPlan {
  location: string;
  target: string;
  total: number;
  /** Already extracted there (complete files and resumable parts). */
  present: number;
  required: number;
  /** Free bytes on that drive; null when unknown. */
  free: number | null;
  /** Why the installation cannot start there, e.g. not enough space; null when it can. */
  error: Msg | null;
}

export interface InstallProgress {
  done: number;
  total: number;
  /** The file being extracted, relative to the game folder. */
  file: string;
}

export interface GameFiles {
  base: DumpInfo | null;
  update: DumpInfo | null;
  /** Folders linked, mod pak written, emulator patches installed. A merged folder has base.path === update.path. */
  prepared: boolean;
  /** Null when neither half is a PKG file. */
  install: InstallInfo | null;
  leftovers: Leftover[];
}

/** Result of selectGameFolder. `note` explains a rejected counterpart found next to the recognised half. */
export type FolderCheck =
  | { status: "ready"; files: GameFiles }
  | { status: "needUpdate"; base: DumpInfo; note: Msg | null }
  | { status: "needBase"; update: DumpInfo; note: Msg | null }
  | { status: "rejected"; path: string; found: Msg; error: Msg };

export type PrepareStage = "linking" | "mod" | "patches" | "done";

export interface PrepareProgress {
  stage: PrepareStage;
  percent: number;
}

export interface GameState {
  running: boolean;
  exitCode: number | null;
}

export type ShaderCacheStatus = "ready" | "empty" | "warming";

/** The shader cache and the warm-up, a tool for making a release that the UI does not offer: it only keeps PLAY off while one runs. */
export interface ShaderCacheState {
  status: ShaderCacheStatus;
  /** The round being played while warming, else 0. */
  round: number;
  /** The most rounds a warm-up plays. */
  rounds: number;
  /** The fewest rounds that can end it (two in a row with almost no new shaders). */
  minRounds: number;
  /** How long one round plays, from the input script; 0 when the script is missing. */
  roundSeconds: number;
}

export type ShaderPackStatus = "pending" | "downloading" | "preparing" | "ready" | "failed";

/** The "prepare shaders" step before PLAY: every shader of the game translated from the player's game files, and the shader list (bundled with the launcher, merged with the shared list from the server), when there is one, merged into the cache. `ready`: both done for this game. `pending` with `blocksPlay` false: the game is not prepared yet. `downloading`: a newer shared list is being fetched. */
export interface ShaderPackState {
  status: ShaderPackStatus;
  /** 0–100 while preparing. */
  percent: number;
  /** The pipelines the list names; null when this launcher has no usable list. */
  pipelines: number | null;
  /** Pipelines the preparation for this game added; null when not prepared yet or not merged. */
  added: number | null;
  /** Why the last attempt failed. */
  reason: Msg | null;
  /** PLAY answers `shaders_pending` while this is true. */
  blocksPlay: boolean;
  /** Bytes of the translated shaders on disk. */
  storeBytes: number;
}

export interface Session {
  onlineId: string;
  email: string;
  /** A preset index (0–4), or "image" for the player's own picture. */
  avatar: number | "image";
  /** The player's own picture as a `data:image/png;base64,` URL of a 256×256 PNG, kept even while a preset is chosen; null when there is none. */
  image: string | null;
}

export interface AccountState {
  session: Session | null;
  lastOnlineId: string;
  /** The server answered the launcher's last sign-in with "already signed in": another launcher, a game or another PC holds the account, and a launch is refused. */
  inUseElsewhere: boolean;
}

/** The account exists once this arrives: the code is shown once, even when `problem` says that storing it on this PC or signing in failed. */
export interface Registration {
  /** Five groups of five symbols; the launcher never stores it. */
  recoveryCode: string;
  /** Null when the account could not be stored on this PC. */
  session: Session | null;
  problem: Msg | null;
}

export interface ProfileUpdate {
  onlineId: string;
  avatar: number | "image";
  /** As `Session.image`; null deletes the stored picture. */
  image: string | null;
}

/** The avatar the server gives the game: 256×256 PNG, at most 256 KB. */
export const AVATAR_SIDE = 256;
export const AVATAR_MAX_BYTES = 256 * 1024;

export type Presence =
  | { state: "offline"; lastSeen: string | null }
  | { state: "online" }
  | { state: "menu" }
  | { state: "in-game"; mode: string };

export interface Friend {
  onlineId: string;
  online: boolean;
  presence: Presence;
}

export interface FriendsState {
  friends: Friend[];
  incoming: string[];
  outgoing: string[];
}

/** A friend invited the player to a match; the game answers it, the launcher only tells. */
export interface Invite {
  from: string;
}

export interface ServerStatus {
  /** network && progression */
  online: boolean;
  players: number | null;
  /** The server address; never shown in the UI. */
  region: string;
  /** shadNet (TCP 31313) reachable. */
  network: boolean;
  /** Progression backend (TCP 1338) reachable. */
  progression: boolean;
}

export interface Relay {
  /** English, as the list has it: "Europe", "North America", ... */
  region: string;
  location: string;
  operator: string;
  /** Null: the server has not checked it yet. */
  online: boolean | null;
}

/** The relays the server in use lists and what its own last check found; the launcher never asks a relay. */
export interface RelayList {
  /** ISO time of the server's last check; null before the first one. */
  checkedAt: string | null;
  relays: Relay[];
}

/** The player's NAT type as PlayStation names it: 1 open, 2 moderate, 3 strict; 0 when it could not be checked. */
export interface NatType {
  type: 0 | 1 | 2 | 3;
}

/** Installed RAM and the graphics card with the most dedicated video memory; null when unknown. */
export interface Hardware {
  ramMb: number | null;
  gpuName: string | null;
  vramMb: number | null;
}

export interface HostingState {
  running: boolean;
  services: { network: boolean; progression: boolean; relay: boolean };
}

export interface AppInfo {
  launcherVersion: string;
  emulatorCommit: string;
  /** The server used when "private server" is off (build-time FZH_DEFAULT_SERVER). Never shown in the UI. */
  defaultServer: string;
  /** This build has an update key: false shows the version without update controls. */
  updates: boolean;
  /** Hosting the services from the launcher works: false disables "Host on this PC". */
  hosting: boolean;
}

export interface UpdateInfo {
  available: boolean;
  current: string;
  latest: string | null;
  notes: NoteGroup[];
}

/** A section of the release notes: a heading such as "Fixes" (null before any heading) and its items. */
export interface NoteGroup {
  heading: string | null;
  items: string[];
}

export interface UpdateProgress {
  downloaded: number;
  total: number | null;
}

export interface ProblemReport {
  description: string;
  attachLogs: boolean;
  attachSystem: boolean;
}

export interface LauncherState {
  setupCompleted: boolean;
}

/** `line` is English; `key` and `params` translate it. Emulator output has no key. */
export interface LogLine {
  time: string;
  line: string;
  key?: string;
  params?: Params;
}

/** The source repository, its licence, the bundled licence texts, the page where a problem report is filed, how to host a relay. */
export type ExternalLink = "source" | "licence" | "licences" | "issues" | "relays" | "volunteers" | "discord" | "imhotg";

export type BackendErrorCode =
  | "invalid_input"
  | "not_found"
  | "already_exists"
  | "already_friend"
  | "blocked"
  | "wrong_password"
  | "already_signed_in"
  | "unauthorized"
  | "not_signed_in"
  | "server_unreachable"
  | "game_running"
  | "game_not_ready"
  | "busy"
  | "shaders_pending"
  | "unsupported"
  | "io"
  | "internal";

/** `key` and `params` are the text for the player; `message` is the English fallback. */
export class BackendError extends Error {
  readonly code: BackendErrorCode;
  readonly key: string;
  readonly params: Params;
  constructor(code: BackendErrorCode, key: string, message: string, params: Params = {}) {
    super(message);
    this.name = "BackendError";
    this.code = code;
    this.key = key;
    this.params = params;
  }
  get msg(): Msg {
    return { key: this.key, params: this.params, message: this.message };
  }
}

export interface BackendEvents {
  log: LogLine;
  "game-state": GameState;
  "prepare-progress": PrepareProgress;
  "install-progress": InstallProgress;
  "cache-progress": ShaderCacheState;
  "shader-pack": ShaderPackState;
  friends: FriendsState;
  /** The server refused the stored account and the launcher signed it out (`session` null), or `inUseElsewhere` changed. */
  account: AccountState;
  invite: Invite;
  hosting: HostingState;
  "server-status": ServerStatus;
  "update-progress": UpdateProgress;
}

export type Unsubscribe = () => void;

export interface Backend {
  readonly kind: "tauri" | "mock";

  getAppInfo(): Promise<AppInfo>;
  getLauncherState(): Promise<LauncherState>;
  setSetupCompleted(done: boolean): Promise<void>;
  checkForUpdate(): Promise<UpdateInfo>;
  /** Downloads the update found by the last check; emits `update-progress`. */
  downloadUpdate(): Promise<void>;
  /** Starts the installer of the downloaded update: the launcher closes and opens again. */
  installUpdate(): Promise<void>;
  openLink(target: ExternalLink): Promise<void>;
  /** Asks where to save the report (dialog title in the launcher language); the full path, or null when the player cancels. */
  saveProblemReport(report: ProblemReport, title: string): Promise<string | null>;

  loadSettings(): Promise<Settings>;
  /** A change of server also changes the account: the one this PC remembers for the new server, or none (`getAccount` tells). */
  saveSettings(settings: Settings): Promise<Settings>;
  listAudioDevices(): Promise<AudioDevices>;

  getGameFiles(): Promise<GameFiles>;
  /** `title`: the folder dialog's title in the launcher language. */
  pickFolder(kind: PickKind, title: string): Promise<string | null>;
  /** `expect` null: the game folder; "base"/"update": the half the player was asked for. */
  selectGameFolder(path: string, expect: DumpKind | null): Promise<FolderCheck>;
  resetGameFiles(): Promise<GameFiles>;
  prepareGame(): Promise<GameFiles>;
  /** What installing the chosen PKG files needs at the current install location. */
  getInstallPlan(): Promise<InstallPlan>;
  setInstallLocation(path: string): Promise<InstallPlan>;
  /** Extracts the PKG files; resolves when done or cancelled (install.complete false then). */
  installGame(): Promise<GameFiles>;
  cancelInstall(): Promise<void>;
  /** Deletes a folder the launcher extracted (only the files it wrote). */
  deleteInstall(target: string): Promise<GameFiles>;

  getGameState(): Promise<GameState>;
  /** Resolves with a warning for the player when the server did not confirm the account for this game (the game starts anyway). */
  launchGame(): Promise<Msg | null>;
  stopGame(): Promise<void>;

  getShaderCache(): Promise<ShaderCacheState>;
  /** Removes the shader cache and the translated shaders, then starts preparing them again; pending when it cannot start now. */
  regenerateShaders(): Promise<ShaderPackState>;
  getShaderPack(): Promise<ShaderPackState>;
  /** Starts preparing the shaders now (PLAY while the list is pending, or Retry); progress comes as `shader-pack`. */
  prepareShaders(): Promise<ShaderPackState>;

  getAccount(): Promise<AccountState>;
  /** Signs in to an existing account with its recovery code (any case, dashes optional). */
  signIn(onlineId: string, recoveryCode: string): Promise<Session>;
  /** Creates an account with a new recovery code and signs in. */
  register(onlineId: string): Promise<Registration>;
  /** Also forgets the account of the server in use on this PC. */
  signOut(): Promise<void>;
  updateProfile(profile: ProfileUpdate): Promise<Session>;
  /** Sends the avatar the player sees (a 256×256 PNG data URL) to the server, where the game reads it; the outcome is also logged. */
  uploadAvatar(image: string): Promise<void>;
  setRecoveryEmail(email: string): Promise<Session>;

  getFriends(): Promise<FriendsState>;
  /** Shows the player offline to friends, or online again: at once, also in a running game, and until it is changed back. */
  setAppearOffline(on: boolean): Promise<void>;
  sendFriendRequest(onlineId: string): Promise<FriendsState>;
  acceptFriendRequest(onlineId: string): Promise<FriendsState>;
  declineFriendRequest(onlineId: string): Promise<FriendsState>;
  removeFriend(onlineId: string): Promise<FriendsState>;

  getServerStatus(): Promise<ServerStatus>;
  /** Null when the server in use publishes no relay list; fails when it cannot be asked. */
  getRelays(): Promise<RelayList | null>;
  /** Asks two public STUN servers; takes a few seconds when they do not answer. */
  getNatType(): Promise<NatType>;
  getHardware(): Promise<Hardware>;
  getHosting(): Promise<HostingState>;
  startHosting(): Promise<HostingState>;
  stopHosting(): Promise<HostingState>;

  on<K extends keyof BackendEvents>(event: K, handler: (payload: BackendEvents[K]) => void): Promise<Unsubscribe>;
}

export function isTauri(): boolean {
  return "__TAURI_INTERNALS__" in window;
}

export async function loadBackend(hooks: MockHooks): Promise<Backend> {
  const forceMock = new URLSearchParams(location.search).get("backend") === "mock";
  if (isTauri() && !forceMock) {
    const { createTauriBackend } = await import("./backend.tauri");
    return createTauriBackend();
  }
  const { createMockBackend } = await import("./backend.mock");
  return createMockBackend(hooks);
}

/** The text for the player of a failed call. */
export function errorMessage(e: unknown): string {
  if (e instanceof BackendError) return tr(e.msg) || t("toast.somethingWentWrong");
  if (e instanceof Error && e.message) return e.message;
  return typeof e === "string" && e ? e : t("toast.somethingWentWrong");
}
