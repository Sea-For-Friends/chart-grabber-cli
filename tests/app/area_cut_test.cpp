// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// Tests for src/cg/app/area_cut (new code, no legacy unit). Expected values are literals worked out by hand.
#include "cg/app/area_cut.h"
#include "cg/geo/datum.h"
#include "cg/geo/projection_set.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using cg::app::cutIntoWorlds;
using cg::app::unwrapLongitudes;
using cg::geo::LonLat;

namespace {

using Ring = std::vector<LonLat>;

cg::geo::ProjectionPtr projection() {
    static const auto set =
        cg::geo::ProjectionSetFactory{cg::geo::HashSeed{},
                                      std::make_shared<const cg::geo::DatumFactory>(cg::geo::HashSeed{})}
            .byCode(3857, cg::geo::kTileSplitQuadrate256x256);
    return set->zoom(10);
}

std::pair<double, double> latRange(const Ring& ring) {
    const auto [low, high] = std::ranges::minmax(ring, {}, &LonLat::lat);
    return {low.lat, high.lat};
}

} // namespace

TEST(AreaCut, StepsGoTheShortWayAndExactly180KeepsItsSign) {
    const auto lons = [](const Ring& r) { return unwrapLongitudes(r); };
    EXPECT_EQ(lons({{179, 0}, {-179, 0}, {-170, 0}}), (std::vector<double>{179, 181, 190}));
    EXPECT_EQ(lons({{-179, 0}, {179, 0}}), (std::vector<double>{-179, -181}));
    EXPECT_EQ(lons({{90, 0}, {-90, 0}}), (std::vector<double>{90, -90})); // a step of -180 stays
    EXPECT_EQ(lons({{-90, 0}, {90, 0}}), (std::vector<double>{-90, 90})); // a step of +180 stays
    EXPECT_EQ(lons({{0, 0}, {180, 0}, {-180, 0}, {-170, 0}}), (std::vector<double>{0, 180, 180, 190}));
    EXPECT_EQ(lons({{100, 0}, {0, 0}, {-85, 0}}), (std::vector<double>{100, 0, -85}));
}

TEST(AreaCut, ARingInsideOneWorldComesBackAsItWas) {
    const Ring ring{{170, 10}, {179.5, 10}, {179.5, 0}, {170, 0}};
    const auto worlds = cutIntoWorlds(ring, *projection());
    ASSERT_EQ(worlds.size(), 1u);
    EXPECT_EQ(worlds[0].world, 0);
    ASSERT_EQ(worlds[0].rings.size(), 1u);
    EXPECT_EQ(worlds[0].rings[0], ring);
}

TEST(AreaCut, ARectangleOver180IsTwoRingsWithTheLongitudesOfTheSeamExact) {
    const Ring ring{{179, -17}, {181, -17}, {181, -18}, {179, -18}};
    const auto worlds = cutIntoWorlds(ring, *projection());
    ASSERT_EQ(worlds.size(), 2u);
    EXPECT_EQ(worlds[0].world, 0);
    EXPECT_EQ(worlds[1].world, 1);
    ASSERT_EQ(worlds[0].rings.size(), 1u);
    ASSERT_EQ(worlds[1].rings.size(), 1u);
    for (const LonLat& p : worlds[0].rings[0]) {
        EXPECT_GE(p.lon, 179);
        EXPECT_LE(p.lon, 180);
    }
    for (const LonLat& p : worlds[1].rings[0]) {
        EXPECT_GE(p.lon, -180);
        EXPECT_LE(p.lon, -179);
    }
    EXPECT_EQ(std::ranges::count_if(worlds[0].rings[0], [](const LonLat& p) { return p.lon == 180.0; }), 2);
    EXPECT_EQ(std::ranges::count_if(worlds[1].rings[0], [](const LonLat& p) { return p.lon == -180.0; }), 2);
}

// A "C" open to the east crosses 180 four times. The east side is two arms, two separate rings, and no edge
// joins them along the seam between latitude 2 and 8.
TEST(AreaCut, ARingThatCrossesTheSeamSeveralTimesBecomesSeparateRingsWithNoEdgeAlongTheSeam) {
    const Ring c{{170, 0}, {190, 0}, {190, 2}, {175, 2}, {175, 8}, {190, 8}, {190, 10}, {170, 10}};
    const auto worlds = cutIntoWorlds(c, *projection());
    ASSERT_EQ(worlds.size(), 2u);
    ASSERT_EQ(worlds[0].rings.size(), 1u); // the spine, west of 180
    ASSERT_EQ(worlds[1].rings.size(), 2u); // the two arms, east of 180
    for (const Ring& arm : worlds[1].rings) {
        const auto [low, high] = latRange(arm);
        const bool lower = low >= -1e-9 && high <= 2 + 1e-6;
        const bool upper = low >= 8 - 1e-6 && high <= 10 + 1e-9;
        EXPECT_TRUE(lower || upper) << low << " " << high;
        for (const LonLat& p : arm) {
            EXPECT_GE(p.lon, -180);
            EXPECT_LE(p.lon, -170);
        }
    }
    // The spine reaches 180 only between latitude 0..2 and 8..10, never in between.
    for (const LonLat& p : worlds[0].rings[0]) {
        if (p.lon == 180.0) {
            EXPECT_TRUE(p.lat <= 2 + 1e-6 || p.lat >= 8 - 1e-6) << p.lat;
        }
    }
}

TEST(AreaCut, ARingOnlyBeyond180LandsInTheNextWorldWholeAndOneBeyond540InTheOneAfter) {
    const auto next = cutIntoWorlds(Ring{{181, 10}, {183, 10}, {183, 0}, {181, 0}}, *projection());
    ASSERT_EQ(next.size(), 1u);
    EXPECT_EQ(next[0].world, 1);
    ASSERT_EQ(next[0].rings.size(), 1u);
    EXPECT_NEAR(next[0].rings[0].front().lon, -179, 1e-9);
    const auto west = cutIntoWorlds(Ring{{-183, 10}, {-181, 10}, {-181, 0}, {-183, 0}}, *projection());
    ASSERT_EQ(west.size(), 1u);
    EXPECT_EQ(west[0].world, -1);
    EXPECT_NEAR(west[0].rings[0].front().lon, 177, 1e-9);
}

// A comb: a spine west of 180 with three teeth that reach east of it. The east side is three separate rings.
TEST(AreaCut, ACombWithThreeTeethIsThreeRingsOnTheFarSide) {
    const Ring comb{{170, 0},  {190, 0},  {190, 2},  {175, 2},  {175, 10}, {190, 10}, {190, 12},
                    {175, 12}, {175, 20}, {190, 20}, {190, 22}, {175, 22}, {175, 30}, {170, 30}};
    const auto worlds = cutIntoWorlds(comb, *projection());
    ASSERT_EQ(worlds.size(), 2u);
    ASSERT_EQ(worlds[0].rings.size(), 1u);
    ASSERT_EQ(worlds[1].rings.size(), 3u);
    std::vector<double> lows;
    for (const Ring& tooth : worlds[1].rings) {
        const auto [low, high] = latRange(tooth);
        EXPECT_NEAR(high - low, 2, 1e-3);
        lows.push_back(low);
    }
    std::ranges::sort(lows);
    EXPECT_NEAR(lows[0], 0, 1e-6);
    EXPECT_NEAR(lows[1], 10, 1e-3);
    EXPECT_NEAR(lows[2], 20, 1e-3);
}
