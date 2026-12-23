import {
  ANISOTROPIC_FILTERS,
  ANTIALIASING_MODES,
  CONTROLLER_INPUTS,
  DPAD_SHIFTS,
  FOV_SOURCES,
  FRAME_RATES,
  GAME_LANGUAGES,
  LAUNCHER_LANGUAGES,
  PIXEL_DENSITIES,
  SHADOW_QUALITIES,
  SHADOW_RESOLUTIONS,
  AMBIENT_OCCLUSION_LEVELS,
  REFLECTION_QUALITIES,
  DETAIL_MODES,
  TEXTURE_POOLS,
  EFFECTS,
  WALK_DIRECTIONS,
  GUN_HANDS,
  type PickKind,
  type Settings,
} from "../backend";
import { list, t } from "../i18n";

export type SettingKey = keyof Settings;

/** Label and note come from `meta.<key>.label` / `.note`; `x` is an `option.*` chip. */
export interface SettingMeta {
  t: "sel" | "seg" | "tog" | "sld" | "txt";
  o?: readonly string[];
  a?: readonly [number, number, number];
  u?: string;
  /** A slider with a field to type the value in: [field units per setting unit, unit shown, decimals]. */
  n?: readonly [number, string, number];
  x?: "notVerified" | "experimental";
  st?: boolean;
}

export const M: Partial<Record<SettingKey, SettingMeta>> = {
  launcherLanguage: { t: "sel", o: LAUNCHER_LANGUAGES },
  microphone: { t: "sel" },
  audioOutput: { t: "sel" },
  gameLanguage: { t: "sel", o: GAME_LANGUAGES },
  gripRight: { t: "sld", a: [-0.5, 0.5, 0.001], n: [1000, "mm", 0] },
  gripUp: { t: "sld", a: [-0.5, 0.5, 0.001], n: [1000, "mm", 0] },
  gripForward: { t: "sld", a: [-0.2, 0.8, 0.001], n: [1000, "mm", 0] },
  gripPitch: { t: "sld", a: [-90, 90, 0.1], n: [1, "°", 1] },
  gripYaw: { t: "sld", a: [-90, 90, 0.1], n: [1, "°", 1] },
  gripRoll: { t: "sld", a: [-90, 90, 0.1], n: [1, "°", 1] },
  bindCross: { t: "sel", o: CONTROLLER_INPUTS },
  bindCircle: { t: "sel", o: CONTROLLER_INPUTS },
  bindSquare: { t: "sel", o: CONTROLLER_INPUTS },
  bindTriangle: { t: "sel", o: CONTROLLER_INPUTS },
  bindL1: { t: "sel", o: CONTROLLER_INPUTS },
  bindR1: { t: "sel", o: CONTROLLER_INPUTS },
  bindL2: { t: "sel", o: CONTROLLER_INPUTS },
  bindR2: { t: "sel", o: CONTROLLER_INPUTS },
  bindL3: { t: "sel", o: CONTROLLER_INPUTS },
  bindR3: { t: "sel", o: CONTROLLER_INPUTS },
  bindOptions: { t: "sel", o: CONTROLLER_INPUTS },
  dpadShift: { t: "sel", o: DPAD_SHIFTS },
  walkDirection: { t: "seg", o: WALK_DIRECTIONS },
  gunHand: { t: "seg", o: GUN_HANDS },
  frameRate: { t: "seg", o: FRAME_RATES },
  asyncShaders: { t: "tog" },
  pixelDensity: { t: "sel", o: PIXEL_DENSITIES },
  sharpness: { t: "sld", a: [0, 1, 0.05] },
  brightness: { t: "sld", a: [50, 120, 5], u: "%" },
  fovSource: { t: "seg", o: FOV_SOURCES },
  fieldOfView: { t: "sld", a: [50, 100, 1], u: "%" },
  shadowQuality: { t: "seg", o: SHADOW_QUALITIES },
  shadowResolution: { t: "seg", o: SHADOW_RESOLUTIONS },
  shadowDistance: { t: "sld", a: [0.5, 2, 0.1], u: "×" },
  viewDistance: { t: "sld", a: [0.5, 3, 0.1], u: "×" },
  ambientOcclusion: { t: "seg", o: AMBIENT_OCCLUSION_LEVELS },
  reflections: { t: "seg", o: REFLECTION_QUALITIES },
  detailMode: { t: "seg", o: DETAIL_MODES },
  texturePool: { t: "seg", o: TEXTURE_POOLS },
  effects: { t: "seg", o: EFFECTS },
  anisotropicFiltering: { t: "seg", o: ANISOTROPIC_FILTERS, x: "notVerified" },
  antialiasing: { t: "seg", o: ANTIALIASING_MODES, st: true },
  fpsCounter: { t: "tog" },
  frameStats: { t: "tog" },
  modFreeTurn: { t: "tog" },
  modTwoHandAim: { t: "tog" },
  modGripDoubleLock: { t: "tog" },
  modNightVision: { t: "tog" },
  modNightPrepper: { t: "tog" },
  modNightCargo: { t: "tog" },
  modMapBrightness: { t: "tog" },
  modControllerIcons: { t: "tog" },
  modManualReload: { t: "tog", x: "experimental" },
  dust: { t: "tog" },
  cleanPicture: { t: "tog" },
  checkUpdates: { t: "tog" },
  usePrivateServer: { t: "tog" },
  privateServer: { t: "txt" },
};

export const SERVICES = {
  network: { ic: "server" },
  progression: { ic: "cpu" },
  relay: { ic: "cast" },
} as const;

export const GRIP_KEYS = ["gripRight", "gripUp", "gripForward", "gripPitch", "gripYaw", "gripRoll"] as const;

export const GRIP: Pick<Settings, (typeof GRIP_KEYS)[number]> = { gripRight: 0, gripUp: 0.07, gripForward: 0.3, gripPitch: 0, gripYaw: 0, gripRoll: 0 };

/** The gamepad's buttons in the order of the button map. */
export const BIND_KEYS = ["bindCross", "bindCircle", "bindSquare", "bindTriangle", "bindL1", "bindR1", "bindL2", "bindR2", "bindL3", "bindR3", "bindOptions"] as const;

export const BINDS: Pick<Settings, (typeof BIND_KEYS)[number] | "dpadShift"> = {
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
};

/** The full VR mode's fixed controls: controller, what the game gets, a note (shown read-only). */
/** For a left gun hand, the same mirrored. */
export const fixedControls = (left: boolean): [string, string, string][] =>
  list(left ? "screen.gamepad.fixedRowsLeft" : "screen.gamepad.fixedRows") as [string, string, string][];

/** Keys and the `key.*` text of what they do. */
export const KEYS: [string[], string][] = [
  [["F2"], "friendsPanel"],
  [["F10"], "fpsCounter"],
];

/** Screen, icon and, when a group starts there, its `nav.menuGroup.*` key. */
export const MENU: [ScreenId, string, string?][] = [
  ["play", "disc"],
  ["profile", "user", "multiplayer"],
  ["friends", "users"],
  ["graphics", "image", "setup"],
  ["gamepad", "pad"],
  ["mods", "patch"],
  ["settings", "sliders"],
  ["advanced", "tool", "more"],
  ["about", "info"],
];

export type ScreenId = "play" | "profile" | "friends" | "graphics" | "gamepad" | "mods" | "settings" | "advanced" | "about";

export const screenName = (id: ScreenId): string => t(`nav.menu.${id}`);

export const fileName = (k: PickKind): string => t(`file.${k}`);

export const wizardSteps = (): string[] => list("nav.wizardSteps").map(String);

export const WIZARD_LAST = 4;

export const licences = (): [string, string][] => list("licence") as [string, string][];
