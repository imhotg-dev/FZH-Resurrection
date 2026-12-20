/** The memory a match needs with the chosen pixel density, antialiasing and texture memory. */

export type Verdict = "fits" | "close" | "card" | "ram" | "game";

export interface MemoryEstimate {
  /** What the game uses in a match, and what the emulator gives it, in MB. */
  usedMb: number;
  givenMb: number;
  ramGb: number;
  vramGb: number;
  /** Needed over available; null when that amount is unknown. */
  ramRatio: number | null;
  vramRatio: number | null;
  verdict: Verdict;
}

/** The emulator adds the most when the PC has at least this much RAM. */
const BIG_RAM_MB = 15360;
const MAX_EXTRA_MB = 4096;

/** What the emulator adds to the game's memory for `added` MB of render targets. */
export function extraMb(added: number, ramMb: number | null): number {
  if (ramMb !== null && ramMb >= BIG_RAM_MB) return MAX_EXTRA_MB;
  const needed = added - 406 + 512;
  return needed <= 0 ? 0 : Math.min(Math.ceil(needed / 256) * 256, MAX_EXTRA_MB);
}

/** The texture pool the game sets for itself, in MB. */
const GAME_TEXTURE_POOL_MB = 1200;

export function estimate(density: string, aa: string, ramMb: number | null, vramMb: number | null, texturePool = "1200"): MemoryEstimate {
  const d = Number(density);
  const d2 = d * d;
  const added = aa === "msaa" ? 1028 * d2 - 662 : aa === "taa" ? 854 * d2 - 578 : 448 * (d2 - 1);
  const usedMb = 4014 + Math.max(added, -600);
  const extra = extraMb(added, ramMb);
  const givenMb = 4608 + extra;
  const ramGb = (5888 + extra) / 1024 + 1.5;
  const vramGb = 1.4 + 1.05 * d2 * (aa === "msaa" ? 1.9 : aa === "taa" ? 1.2 : 1) + (Number(texturePool) - GAME_TEXTURE_POOL_MB) / 1024;
  const ramRatio = ramMb ? ramGb / (ramMb / 1024) : null;
  const vramRatio = vramMb ? vramGb / (vramMb / 1024) : null;
  const over = (r: number | null, limit: number) => r !== null && r > limit;
  const verdict: Verdict =
    usedMb > givenMb
      ? "game"
      : over(vramRatio, 0.95)
        ? "card"
        : over(ramRatio, 0.95)
          ? "ram"
          : over(ramRatio, 0.75) || over(vramRatio, 0.75) || usedMb / givenMb > 0.9
            ? "close"
            : "fits";
  return { usedMb, givenMb, ramGb, vramGb, ramRatio, vramRatio, verdict };
}

/** The colour of a ratio or a verdict: "ok", "warn" or "bad". */
export const tone = (r: number): string => (r > 0.95 ? "bad" : r > 0.75 ? "warn" : "ok");

export const verdictTone = (v: Verdict): string => (v === "fits" ? "ok" : v === "close" ? "warn" : "bad");
