// SPDX-FileCopyrightText: Copyright 2026 shadPS4 Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <utility>
#include <vector>
#include <boost/icl/interval_set.hpp>
#include "common/types.h"

namespace VideoCore {

/// Memory with nothing in it for a target to read. Two kinds: memory that held targets the GPU
/// drew when the title gave it back (Unreal gives back and takes again the pooled memory of its
/// targets every few seconds, and moves them around in it), and large stretches of its pool the
/// title has just taken, which the texture cache watches for writes (TextureCache::NotePoolCommit).
/// What memory holds after the title takes it is not defined, and the title draws its targets
/// rather than writing them itself: a target made anew in such memory has nothing in memory to
/// read. Memory leaves the set when the title is seen writing to it, the GPU writes to it
/// through a buffer or an image that is no target is made in it.
class GivenBackTargets {
public:
    /// What to do with an image whose memory, or part of it, is given back.
    enum class Unmapped {
        Free,     ///< No target, or not all GPU drawn: freed, as any image.
        Noted,    ///< A drawn target that keeps some of its memory: freed, memory noted.
        SetAside, ///< A drawn target that loses all of its memory: noted and kept aside.
    };

    /// How much of its memory a target made anew has to read.
    enum class Read {
        All,   ///< All of it, as any image.
        None,  ///< Nothing.
        Holes, ///< Only the parts Holes gives; the rest starts as zeros.
    };

    /// `drawn`: a render or depth target the GPU drew, with nothing written over it since.
    Unmapped NoteUnmapped(bool drawn, VAddr begin, VAddr end, VAddr unmap_begin,
                          VAddr unmap_end) {
        if (!drawn) {
            return Unmapped::Free;
        }
        const VAddr from = std::max(begin, unmap_begin);
        const VAddr to = std::min(end, unmap_end);
        if (from < to) {
            memory += Interval::right_open(from, to);
        }
        return begin >= unmap_begin && end <= unmap_end ? Unmapped::SetAside : Unmapped::Noted;
    }

    /// The title has just taken [begin, end), and any write to it from now on is seen.
    void NoteTaken(VAddr begin, VAddr end) {
        if (begin < end) {
            memory += Interval::right_open(begin, end);
        }
    }

    /// The title or the GPU wrote to [begin, end), or an image that is no target was made there.
    void Forget(VAddr begin, VAddr end) {
        if (!memory.empty() && begin < end) {
            memory -= Interval::right_open(begin, end);
        }
    }

    /// What a target asked for in [begin, end), where no other image is, has to read. Holes are
    /// read alone only while they come to at most a sixteenth of the target; with more, the
    /// whole is read, as for any image.
    Read ReadFor(bool target, bool other_images, VAddr begin, VAddr end) const {
        if (!target || other_images || begin >= end || memory.empty()) {
            return Read::All;
        }
        const auto range = Interval::right_open(begin, end);
        if (boost::icl::contains(memory, range)) {
            return Read::None;
        }
        const u64 known = boost::icl::length(memory & range);
        const u64 size = end - begin;
        return known != 0 && size - known <= size / 16 ? Read::Holes : Read::All;
    }

    /// The parts of [begin, end) in the set, in order.
    std::vector<std::pair<VAddr, VAddr>> Known(VAddr begin, VAddr end) const {
        std::vector<std::pair<VAddr, VAddr>> result;
        if (begin < end) {
            for (const auto& part : memory & Interval::right_open(begin, end)) {
                result.emplace_back(part.lower(), part.upper());
            }
        }
        return result;
    }

    /// The parts of [begin, end) not in the set, in order.
    std::vector<std::pair<VAddr, VAddr>> Holes(VAddr begin, VAddr end) const {
        boost::icl::interval_set<VAddr> holes;
        holes += Interval::right_open(begin, end);
        holes -= memory;
        std::vector<std::pair<VAddr, VAddr>> result;
        for (const auto& hole : holes) {
            result.emplace_back(hole.lower(), hole.upper());
        }
        return result;
    }

private:
    using Interval = boost::icl::interval_set<VAddr>::interval_type;
    boost::icl::interval_set<VAddr> memory;
};

} // namespace VideoCore
