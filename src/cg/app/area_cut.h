// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#pragma once
// New code (no legacy unit). Ports: nothing.
//
// Rings across the 180 degree meridian. A ring is given with continuous ("unwrapped") longitudes, which may
// lie beyond +-180. It is cut in projected pixel space (x linear in longitude, y of the projection), because
// the edges of an area are straight there, at every multiple of the world width. Each side becomes separate
// closed rings: no edge runs along a cut unless the area itself has a border there.

#include "cg/geo/geo_types.h"
#include "cg/geo/projection.h"

#include <span>
#include <vector>

namespace cg::app {

struct WorldRings {
    int world = 0; // 0 = the world between -180 and 180, 1 = the next one east, -1 the west
    std::vector<std::vector<geo::LonLat>> rings; // separate closed rings (open form), longitude inside +-180
};

// The rings of `ring` in every world it reaches, ascending. A ring inside one world comes back as it is.
[[nodiscard]] std::vector<WorldRings> cutIntoWorlds(std::span<const geo::LonLat> ring,
                                                    const geo::IProjection& projection);

// Each step of a path goes the short way (more than 180 degrees is turned by 360); a step of exactly 180
// keeps its sign. The first longitude is kept.
[[nodiscard]] std::vector<double> unwrapLongitudes(std::span<const geo::LonLat> path);

} // namespace cg::app
