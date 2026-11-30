// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// No legacy DUnit test exercises TileIterator/*.pas directly (grep of Test/*.pas finds only
// u_CalcTilesInPolygon_Test.pas, which is tile_count.cpp). A minimal set: row-major order, Int64
// widening, empty rect, reset/start-point-wrap semantics, the spiral order asserted tile-by-tile
// for one odd- and one even-sized rect, and one polygon-clipped column-major case.

#include "cg/geo/datum.h"
#include "cg/geo/geometry_factory.h"
#include "cg/geo/geometry_projected.h"
#include "cg/geo/hash_seed.h"
#include "cg/geo/projection_set.h"
#include "cg/geo/projection_type.h"
#include "cg/geo/tile_count.h"
#include "cg/geo/tile_iterator.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <set>
#include <vector>

using cg::geo::DatumFactory;
using cg::geo::DoublePoint;
using cg::geo::DoubleRect;
using cg::geo::GeometryProjectedContour;
using cg::geo::GeometryProjectedContourPtr;
using cg::geo::GeometryProjectedSinglePolygon;
using cg::geo::HashSeed;
using cg::geo::kProjEpsgGoogle;
using cg::geo::kTileSplitQuadrate256x256;
using cg::geo::PointI;
using cg::geo::ProjectedPointsPtr;
using cg::geo::ProjectionPtr;
using cg::geo::ProjectionSetFactory;
using cg::geo::RectI;
using cg::geo::ScanOrder;
using cg::geo::TileIteratorByParts;
using cg::geo::TileIteratorByPolygon;
using cg::geo::TileIteratorByRect;
using cg::geo::TileIteratorSpiralByRect;
using cg::geo::TileRect;

namespace {

// TileIteratorByRect/TileIteratorSpiralByRect never dereference TileRect::projection() (only
// TileIteratorByPolygon does, to convert pixel<->tile); a null projection is safe for those two
// and keeps these cases free of ProjectionSetFactory/DatumFactory setup.
TileRect makeRect(RectI r) {
    return TileRect(ProjectionPtr(), r);
}

ProjectionSetFactory makeSetFactory() {
    auto datums = std::make_shared<const DatumFactory>(HashSeed{});
    return ProjectionSetFactory{HashSeed{}, datums};
}

ProjectionPtr atZoom(ProjectionSetFactory& factory, int epsg, quint8 zoom) {
    return factory.byCode(epsg, kTileSplitQuadrate256x256)->zoom(zoom);
}

ProjectedPointsPtr makePoints(std::vector<DoublePoint> pts) {
    return std::make_shared<const std::vector<DoublePoint>>(std::move(pts));
}

std::vector<PointI> collectAll(cg::geo::ITileIterator& iter) {
    std::vector<PointI> out;
    PointI t;
    while (iter.next(t)) {
        out.push_back(t);
    }
    return out;
}

} // namespace

TEST(TileIteratorByRect, RowMajorOrder) {
    // u_TileIteratorByRect.pas:130-147. X sweeps [left,right) then wraps to the next Y.
    TileIteratorByRect iter(makeRect({0, 0, 3, 2}));
    EXPECT_EQ(iter.scanOrder(), ScanOrder::Rows);
    EXPECT_EQ(iter.tilesTotal(), 6);
    const std::vector<PointI> expected = {{0, 0}, {1, 0}, {2, 0}, {0, 1}, {1, 1}, {2, 1}};
    EXPECT_EQ(collectAll(iter), expected);
}

TEST(TileIteratorByRect, TilesTotalWidensToInt64) {
    // u_TileIteratorByRect.pas:87-92: FTilesTotal := (Right-Left); FTilesTotal := FTilesTotal *
    // (Bottom-Top) -- two statements so the multiply happens in Int64, not Integer. 100000 *
    // 100000 = 1e10 overflows a 32-bit int (max ~2.1e9).
    TileIteratorByRect iter(makeRect({0, 0, 100000, 100000}));
    EXPECT_EQ(iter.tilesTotal(), static_cast<qint64>(100000) * 100000);
}

TEST(TileIteratorByRect, EmptyRectYieldsNothing) {
    TileIteratorByRect iter(makeRect({5, 5, 5, 5}));
    EXPECT_EQ(iter.tilesTotal(), 0);
    PointI t;
    EXPECT_FALSE(iter.next(t));
    iter.reset();
    EXPECT_FALSE(iter.next(t));
}

TEST(TileIteratorByRect, ResetAndStartPointWrapsToRectLeftNotStartX) {
    // "from here, row-major, N tiles" -- the X wrap on overflow resets to rect.left, never to the
    // supplied start X, and termination is by processed count, not by reaching the start row
    // again. Rect {2,5,6,8} (width 4, height 3, area 12), start (4,5), tilesToProcess=5:
    // (4,5),(5,5) fill the rest of the start row, then wrap to x=2 (not x=4) on row 6 for the
    // remaining 3.
    TileIteratorByRect iter(makeRect({2, 5, 6, 8}), 5, PointI{4, 5});
    EXPECT_EQ(iter.tilesTotal(), 5); // tilesToProcess overwrites the area (12) since area > 0.
    const std::vector<PointI> expected = {{4, 5}, {5, 5}, {2, 6}, {3, 6}, {4, 6}};
    EXPECT_EQ(collectAll(iter), expected);

    iter.reset(); // Reset once: replays the identical sequence from the same start point.
    EXPECT_EQ(collectAll(iter), expected);
}

TEST(TileIteratorSpiralByRect, OddSizedRectClockwiseOrder) {
    // Hand derivation for rect {-1,-1,2,2} (3x3, odd): centre = ((-1+2)/2, (-1+2)/2) = (0,0)
    // (Pascal/C++ truncating division). Ring 0 is just the centre. Ring 1 (R=1, 1 tile/segment,
    // 8 segments) walks GetDeltaByRingAndIndex lineIndex 0..7 with indexInLine=0 throughout:
    //   0: (+1,-1)->(1,-1)  1: (+1, 0)->(1,0)   2: (+1,+1)->(1,1)   3: ( 0,+1)->(0,1)
    //   4: (-1,+1)->(-1,1)  5: (-1, 0)->(-1,0)  6: (-1,-1)->(-1,-1) 7: ( 0,-1)->(0,-1)
    // all 8 fall inside the 3x3 rect (x,y in {-1,0,1}), giving all 9 cells. maxRing overshoots to
    // 2 (GetMaxRing uses right/bottom unadjusted), so ring 2's 16 candidates are generated and
    // rejected by CheckPoint before EOI -- they produce no extra output.
    TileIteratorSpiralByRect iter(makeRect({-1, -1, 2, 2}));
    EXPECT_EQ(iter.scanOrder(), ScanOrder::Spiral);
    EXPECT_EQ(iter.tilesTotal(), 9); // rect area, never consulted by next().
    const std::vector<PointI> expected = {{0, 0},  {1, -1}, {1, 0},   {1, 1}, {0, 1},
                                          {-1, 1}, {-1, 0}, {-1, -1}, {0, -1}};
    EXPECT_EQ(collectAll(iter), expected);
}

TEST(TileIteratorSpiralByRect, EvenSizedRectClockwiseOrder) {
    // Hand derivation for rect {0,0,2,2} (2x2, even): centre = (1,1). GetMaxRing = 1. Ring 0
    // yields (1,1). Ring 1 (R=1) walks the same 8 lineIndex deltas as above but centred on (1,1):
    // lineIndex 0,1,2,3,4 land on (2,0),(2,1),(2,2),(1,2),(0,2) -- all rejected, x or y == 2 is
    // outside the half-open [0,2) rect. lineIndex 5,6,7 land on (0,1),(0,0),(1,0) -- all accepted.
    TileIteratorSpiralByRect iter(makeRect({0, 0, 2, 2}));
    EXPECT_EQ(iter.tilesTotal(), 4);
    const std::vector<PointI> expected = {{1, 1}, {0, 1}, {0, 0}, {1, 0}};
    EXPECT_EQ(collectAll(iter), expected);
}

TEST(TileIteratorByPolygon, ColumnMajorClippedOrder) {
    // Right triangle (0,0)-(600,0)-(0,600), hypotenuse x+y=600, at zoom 5 (pixel range up to
    // 8192, comfortably above 600 so no clamping). bounds/256 = {0,0,2.34,2.34}, rounded Outside
    // -> tiles rect {0,0,3,3} (9 candidate tiles). A tile [x0,x1)x[y0,y1) with x0,y0 >= 0 overlaps
    // the triangle iff its nearest-to-origin corner satisfies x0+y0 <= 600 (the triangle is
    // exactly the quadrant x,y>=0 intersected with that half-plane). Per-tile x0+y0 (tile edge is
    // 256): (0,0)=0 (0,1)=256 (0,2)=512 (1,0)=256 (1,1)=512 (1,2)=768 (2,0)=512 (2,1)=768
    // (2,2)=1024 -- every included/excluded tile clears the <=600 threshold by at least 88 (not a
    // boundary tangent), so (1,2),(2,1),(2,2) are cleanly excluded.
    auto factory = makeSetFactory();
    const ProjectionPtr projection = atZoom(factory, kProjEpsgGoogle, 5);

    const DoubleRect bounds{0, 0, 600, 600};
    const GeometryProjectedContourPtr outer =
        std::make_shared<const GeometryProjectedContour>(bounds, makePoints({{0, 0}, {600, 0}, {0, 600}}));
    const auto polygon = std::make_shared<const GeometryProjectedSinglePolygon>(
        bounds, outer, std::vector<GeometryProjectedContourPtr>{});

    TileIteratorByPolygon iter(projection, polygon);
    EXPECT_EQ(iter.scanOrder(), ScanOrder::Cols);
    ASSERT_EQ(iter.tilesRect().rect(), (RectI{0, 0, 3, 3}));

    const std::vector<PointI> expected = {{0, 0}, {0, 1}, {0, 2}, {1, 0}, {1, 1}, {2, 0}};
    EXPECT_EQ(collectAll(iter), expected);
    EXPECT_EQ(iter.tilesTotal(), static_cast<qint64>(expected.size()));
}

// ---- Walks of a polygon of several parts ----------------------------------------------------------------

namespace {

using SinglePtr = std::shared_ptr<const cg::geo::IGeometryProjectedSinglePolygon>;

SinglePtr rectPart(double left, double top, double right, double bottom) {
    const DoubleRect bounds{left, top, right, bottom};
    const GeometryProjectedContourPtr outer = std::make_shared<const GeometryProjectedContour>(
        bounds, makePoints({{left, top}, {right, top}, {right, bottom}, {left, bottom}}));
    return std::make_shared<const GeometryProjectedSinglePolygon>(bounds, outer,
                                                                  std::vector<GeometryProjectedContourPtr>{});
}

// A part that records the columns it was asked about.
class CountingPart final : public cg::geo::IGeometryProjectedSinglePolygon {
public:
    CountingPart(SinglePtr inner, std::set<int>& columns) : inner_(std::move(inner)), columns_(columns) {}
    DoubleRect bounds() const noexcept override { return inner_->bounds(); }
    bool isPointInPolygon(DoublePoint p) const override { return inner_->isPointInPolygon(p); }
    bool isPointOnBorder(DoublePoint p, double d) const override { return inner_->isPointOnBorder(p, d); }
    cg::geo::RectWithPolygonIntersection checkRectIntersection(const DoubleRect& r) const override {
        return inner_->checkRectIntersection(r);
    }
    bool isRectIntersectPolygon(const DoubleRect& r) const override {
        columns_.insert(static_cast<int>(r.left / 256));
        return inner_->isRectIntersectPolygon(r);
    }
    bool isRectIntersectBorder(const DoubleRect& r) const override {
        return inner_->isRectIntersectBorder(r);
    }
    double calcArea() const override { return inner_->calcArea(); }
    const GeometryProjectedContourPtr& outerBorder() const override { return inner_->outerBorder(); }
    std::size_t holeCount() const noexcept override { return inner_->holeCount(); }
    const GeometryProjectedContourPtr& holeBorder(std::size_t i) const override {
        return inner_->holeBorder(i);
    }

private:
    SinglePtr inner_;
    std::set<int>& columns_;
};

std::vector<cg::geo::TilePart>
partsOf(const std::shared_ptr<const cg::geo::IGeometryProjectedPolygon>& polygon) {
    std::vector<cg::geo::TilePart> parts;
    const auto multi = std::dynamic_pointer_cast<const cg::geo::IGeometryProjectedMultiPolygon>(polygon);
    for (std::size_t i = 0; i < multi->count(); ++i) {
        parts.push_back({multi->item(i), multi->item(i)->bounds()});
    }
    return parts;
}

std::shared_ptr<const cg::geo::IGeometryProjectedPolygon> multiOf(std::vector<SinglePtr> parts) {
    DoubleRect bounds = parts.front()->bounds();
    for (const SinglePtr& part : parts) {
        const DoubleRect b = part->bounds();
        bounds = DoubleRect{std::min(bounds.left, b.left), std::min(bounds.top, b.top),
                            std::max(bounds.right, b.right), std::max(bounds.bottom, b.bottom)};
    }
    return std::make_shared<const cg::geo::GeometryProjectedMultiPolygon>(bounds, std::move(parts));
}

} // namespace

TEST(TileIteratorByPolygon, MultiPolygonWalkSkipsTheColumnsOfTheGapAndKeepsTheOrder) {
    auto factory = makeSetFactory();
    const ProjectionPtr projection = atZoom(factory, kProjEpsgGoogle, 6); // 16384 pixels, 64 columns
    // Parts a world apart, one edge of each exactly on a tile border (x = 512 and x = 15872 = 62 * 256).
    const SinglePtr west = rectPart(15872, 3000, 16384, 3300);
    const SinglePtr east = rectPart(0, 3010, 512, 3290);
    std::set<int> columns;
    const auto counted = multiOf(
        {std::make_shared<CountingPart>(west, columns), std::make_shared<CountingPart>(east, columns)});
    TileIteratorByPolygon iter(projection, counted);
    const std::vector<PointI> got = collectAll(iter);

    // Only the columns a part can touch: 0, 1, 2 (the border tile of x = 512), 61 (the border tile of x =
    // 15872), 62, 63.
    EXPECT_EQ(columns, (std::set<int>{0, 1, 2, 61, 62, 63}));

    // The same tiles in the same order as the walk of every column of the band.
    const auto whole = multiOf({west, east});
    std::vector<PointI> expected;
    for (int x = 0; x < 64; ++x) {
        for (int y = 11; y < 13; ++y) {
            if (whole->isRectIntersectPolygon(projection->tilePos2PixelRectFloat(PointI{x, y}))) {
                expected.push_back(PointI{x, y});
            }
        }
    }
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(got, expected);
    EXPECT_TRUE(std::ranges::is_sorted(
        got, [](PointI a, PointI b) { return a.x() != b.x() ? a.x() < b.x() : a.y() < b.y(); }));
}

TEST(TileIteratorByParts, ABorderOfATileTakesNoTileAndTheCountIsTheWalk) {
    auto factory = makeSetFactory();
    const ProjectionPtr projection = atZoom(factory, kProjEpsgGoogle, 4); // 4096 pixels, 16 columns
    // West part ends on the right edge of the world; east part ends exactly on the border x = 512.
    const auto area = multiOf({rectPart(3584, 300, 4096, 500), rectPart(0, 300, 512, 500)});
    TileIteratorByParts iter(projection, partsOf(area));
    EXPECT_EQ(iter.tilesTotal(), 4);
    EXPECT_EQ(iter.tilesRect().rect(), (RectI{0, 1, 16, 2}));
    const std::vector<PointI> expected = {{0, 1}, {1, 1}, {14, 1}, {15, 1}};
    EXPECT_EQ(collectAll(iter), expected);
}

TEST(TileIteratorByParts, APartThinnerThanAPixelAndTheWholeWorldTileAtZoomZero) {
    auto factory = makeSetFactory();
    const ProjectionPtr z4 = atZoom(factory, kProjEpsgGoogle, 4);
    // 0.0001 pixel wide, inside a tile: still one tile; the other part gives the others.
    const auto thin = multiOf({rectPart(4095.9999, 300, 4096, 500), rectPart(0, 300, 300, 500)});
    TileIteratorByParts thinIter(z4, partsOf(thin));
    EXPECT_EQ(thinIter.tilesTotal(), 3);
    const std::vector<PointI> expectedThin = {{0, 1}, {1, 1}, {15, 1}};
    EXPECT_EQ(collectAll(thinIter), expectedThin);

    // Zoom 0: both parts lie in the one tile; it is counted and walked once.
    const ProjectionPtr z0 = atZoom(factory, kProjEpsgGoogle, 0);
    const auto world = multiOf({rectPart(200, 100, 256, 150), rectPart(0, 100, 50, 150)});
    TileIteratorByParts z0Iter(z0, partsOf(world));
    EXPECT_EQ(z0Iter.tilesTotal(), 1);
    EXPECT_EQ(collectAll(z0Iter), (std::vector<PointI>{{0, 0}}));
}

TEST(TileIteratorByParts, StartPointAndBudgetContinueTheSameWalkAndTheSplitCoversItOnce) {
    auto factory = makeSetFactory();
    const ProjectionPtr projection = atZoom(factory, kProjEpsgGoogle, 4);
    const auto area = multiOf({rectPart(3584, 300, 4096, 900), rectPart(0, 300, 512, 900)});
    TileIteratorByParts all(projection, partsOf(area));
    const std::vector<PointI> full = collectAll(all);
    ASSERT_EQ(full.size(), 12u); // 2 + 2 columns, rows 1..3 (y 300..900 is 256..1024: rows 1, 2, 3)
    TileIteratorByParts from(projection, partsOf(area), 5, full[4]);
    EXPECT_EQ(collectAll(from), (std::vector<PointI>(full.begin() + 4, full.begin() + 9)));

    TileIteratorByParts split(projection, partsOf(area));
    const cg::geo::PolygonSplit parts = cg::geo::splitByIterator(split, 3, 12);
    ASSERT_EQ(parts.tilesCount.size(), 3u);
    EXPECT_EQ(parts.tilesCount, (std::vector<qint64>{4, 4, 4}));
    EXPECT_EQ(parts.startPoints[1], full[4]);
    EXPECT_EQ(parts.startPoints[2], full[8]);
}

// A part under two pixels thin takes the tiles of its bounds only when its outline touches none: this sliver
// is 1.5 pixels wide, slanted over the border x = 256, and touches 4 of the 6 tiles of its bounds.
TEST(TileIteratorByParts, AThinPartTakesOnlyTheTilesItsOutlineTouches) {
    auto factory = makeSetFactory();
    const ProjectionPtr projection = atZoom(factory, kProjEpsgGoogle, 4);
    const DoubleRect bounds{255.5, 0, 257, 700};
    const GeometryProjectedContourPtr outer = std::make_shared<const GeometryProjectedContour>(
        bounds, makePoints({{255.5, 0}, {255.7, 0}, {257, 700}, {256.8, 700}}));
    const SinglePtr sliver = std::make_shared<const GeometryProjectedSinglePolygon>(
        bounds, outer, std::vector<GeometryProjectedContourPtr>{});
    const SinglePtr other = rectPart(1000, 0, 1100, 100);
    TileIteratorByParts iter(projection, {{sliver, sliver->bounds()}, {other, other->bounds()}});
    // the tiles of the bounds that the outline touches (the outline test of the polygon itself, on the shrunk
    // box)
    std::vector<PointI> expected;
    for (int x = 0; x < 5; ++x) {
        for (int y = 0; y < 3; ++y) {
            const DoubleRect box = projection->tilePos2PixelRectFloat(PointI{x, y});
            const bool inSliver =
                x <= 1 && sliver->isRectIntersectPolygon(DoubleRect{box.left + 1e-6, box.top + 1e-6,
                                                                    box.right - 1e-6, box.bottom - 1e-6});
            const bool inOther = x >= 3 && x <= 4 && y == 0;
            if (inSliver || inOther) {
                expected.push_back(PointI{x, y});
            }
        }
    }
    ASSERT_LT(expected.size(), 8u); // not all 6 tiles of the sliver's bounds and the 2 of the other part
    EXPECT_EQ(collectAll(iter), expected);
    EXPECT_EQ(iter.tilesTotal(), static_cast<qint64>(expected.size()));

    // a part the projection left nothing of takes the tile of its bounds
    TileIteratorByParts dropped(projection, {{nullptr, DoubleRect{300, 300, 300.5, 300.5}}});
    EXPECT_EQ(collectAll(dropped), (std::vector<PointI>{{1, 1}}));
}
