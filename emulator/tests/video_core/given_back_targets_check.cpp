// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

// Checks of VideoCore::GivenBackTargets. A plain program, so that it builds with the emulator
// and needs nothing else: it prints each failed check and exits with 1 if there was one.

#include <cstdio>

#include "video_core/texture_cache/given_back_targets.h"

using VideoCore::GivenBackTargets;
using Unmapped = GivenBackTargets::Unmapped;
using Read = GivenBackTargets::Read;

namespace {

int failures = 0;

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #condition);                    \
            ++failures;                                                                            \
        }                                                                                          \
    } while (false)

constexpr VAddr Base = 0x20c0000000;
constexpr VAddr Target = 104576 * 1024;

bool None(const GivenBackTargets& given_back, bool target, bool other_images, VAddr begin,
          VAddr end) {
    return given_back.ReadFor(target, other_images, begin, end) == Read::None;
}

void TargetLosingAllOfItsMemoryIsSetAside() {
    GivenBackTargets given_back;
    CHECK(given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target) ==
          Unmapped::SetAside);
    CHECK(None(given_back, true, false, Base, Base + Target));
    // Within a larger range given back at once.
    CHECK(given_back.NoteUnmapped(true, Base + 2 * Target, Base + 3 * Target, Base,
                                  Base + 4 * Target) == Unmapped::SetAside);
}

void WhatIsNotADrawnTargetIsFreedAndNotNoted() {
    GivenBackTargets given_back;
    CHECK(given_back.NoteUnmapped(false, Base, Base + Target, Base, Base + Target) ==
          Unmapped::Free);
    CHECK(!None(given_back, true, false, Base, Base + Target));
}

void TargetKeepingSomeMemoryOnlyNotesWhatGoes() {
    GivenBackTargets given_back;
    const VAddr half = Base + Target / 2;
    CHECK(given_back.NoteUnmapped(true, Base, Base + Target, half, Base + 2 * Target) ==
          Unmapped::Noted);
    CHECK(None(given_back, true, false, half, Base + Target));
    CHECK(!None(given_back, true, false, Base, Base + Target));
    // Nothing beyond the target is noted, even if more memory went.
    CHECK(!None(given_back, true, false, half, Base + Target + 0x1000));
}

void TargetsMovedAroundTheGivenBackMemoryNeedNoReading() {
    GivenBackTargets given_back;
    given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target);
    given_back.NoteUnmapped(true, Base + Target, Base + 2 * Target, Base + Target,
                            Base + 2 * Target);
    // Straddling the two.
    CHECK(None(given_back, true, false, Base + Target / 2,
                                    Base + Target / 2 + Target));
}

void OnlyTargetsWhereNoImageIs() {
    GivenBackTargets given_back;
    given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target);
    CHECK(!None(given_back, false, false, Base, Base + Target));
    CHECK(!None(given_back, true, true, Base, Base + Target));
    CHECK(!None(given_back, true, false, Base, Base));
}

void WritesAndOtherImagesTakeMemoryOut() {
    GivenBackTargets given_back;
    given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target);
    // The title writes a page in the middle.
    given_back.Forget(Base + 0x10000, Base + 0x11000);
    CHECK(!None(given_back, true, false, Base, Base + Target));
    CHECK(None(given_back, true, false, Base, Base + 0x10000));
    CHECK(None(given_back, true, false, Base + 0x11000, Base + Target));
    // A texture is made in the rest.
    given_back.Forget(Base + 0x11000, Base + Target);
    CHECK(!None(given_back, true, false, Base + 0x11000, Base + 0x12000));
    // Given back once more, it counts again.
    given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target);
    CHECK(None(given_back, true, false, Base, Base + Target));
}

void MemoryJustTakenNeedsNoReading() {
    GivenBackTargets given_back;
    given_back.NoteTaken(Base, Base + Target);
    CHECK(None(given_back, true, false, Base, Base + Target));
    CHECK(given_back.Known(Base, Base + 2 * Target).size() == 1);
    // Not for a texture, nor where another image is.
    CHECK(given_back.ReadFor(false, false, Base, Base + Target) == Read::All);
    CHECK(given_back.ReadFor(true, true, Base, Base + Target) == Read::All);
    // Written, it has to be read again.
    given_back.Forget(Base, Base + Target);
    CHECK(given_back.ReadFor(true, false, Base, Base + Target) == Read::All);
}

void SmallHolesAreReadAlone() {
    GivenBackTargets given_back;
    given_back.NoteUnmapped(true, Base, Base + Target, Base, Base + Target);
    // The GPU writes a buffer in the middle (seen in FakeNews: 110 KiB at half the target).
    const VAddr hole = Base + Target / 2;
    given_back.Forget(hole, hole + 0x1b800);
    CHECK(given_back.ReadFor(true, false, Base, Base + Target) == Read::Holes);
    const auto holes = given_back.Holes(Base, Base + Target);
    CHECK(holes.size() == 1);
    CHECK(holes.size() == 1 && holes[0].first == hole && holes[0].second == hole + 0x1b800);
    CHECK(given_back.Known(Base, Base + Target).size() == 2);
    // Up to a sixteenth of the target.
    given_back.Forget(Base, Base + Target / 16 - 0x1b800);
    CHECK(given_back.ReadFor(true, false, Base, Base + Target) == Read::Holes);
    given_back.Forget(Base, Base + Target / 16);
    CHECK(given_back.ReadFor(true, false, Base, Base + Target) == Read::All);
    // Nothing known at all is no hole.
    CHECK(given_back.ReadFor(true, false, Base + 2 * Target, Base + 3 * Target) == Read::All);
    // An empty set has nothing known.
    CHECK(GivenBackTargets{}.ReadFor(true, false, Base, Base + Target) == Read::All);
}

} // namespace

int main() {
    TargetLosingAllOfItsMemoryIsSetAside();
    WhatIsNotADrawnTargetIsFreedAndNotNoted();
    TargetKeepingSomeMemoryOnlyNotesWhatGoes();
    TargetsMovedAroundTheGivenBackMemoryNeedNoReading();
    OnlyTargetsWhereNoImageIs();
    WritesAndOtherImagesTakeMemoryOut();
    MemoryJustTakenNeedsNoReading();
    SmallHolesAreReadAlone();
    if (failures != 0) {
        std::printf("given-back targets: %d checks failed\n", failures);
        return 1;
    }
    std::printf("given-back targets: all checks passed\n");
    return 0;
}
