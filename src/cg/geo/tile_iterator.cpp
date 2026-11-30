// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

#include "cg/geo/tile_iterator.h"

#include "cg/geo/tile_count.h"

#include <QtGlobal>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace cg::geo {
namespace {

qint64 calcRectTilesTotal(const RectI& r) noexcept {
    if (r.isEmpty()) {
        return 0;
    }
    qint64 total = r.width();
    total *= r.height();
    return total;
}

// Types.pas CenterPoint(ARect) = (ARect.Right - ARect.Left) div 2 + ARect.Left (and the same for
// Y): NOT (Left+Right)/2 -- the two differ for a negative odd sum.
PointI centerOf(const RectI& r) noexcept {
    return {(r.right - r.left) / 2 + r.left, (r.bottom - r.top) / 2 + r.top};
}

} // namespace

// --- TileIteratorByRect ---------------------------------------------------------------------

TileIteratorByRect::TileIteratorByRect(TileRect rect, qint64 tilesToProcess, std::optional<PointI> startPoint)
    : rect_(std::move(rect)), tilesTotal_(calcRectTilesTotal(rect_.rect())),
      startPoint_(startPoint.value_or(rect_.rect().topLeft())) {
    if (tilesTotal_ > 0 && tilesToProcess != -1) {
        Q_ASSERT(tilesToProcess <= tilesTotal_);
        tilesTotal_ = tilesToProcess;
    }
    reset();
}

bool TileIteratorByRect::next(PointI& tile) {
    if (eoi_) {
        return false;
    }
    tile = current_;
    const RectI r = rect_.rect();
    current_.rx()++;
    if (current_.x() >= r.right) {
        current_.rx() = r.left;
        current_.ry()++;
        if (current_.y() >= r.bottom) {
            eoi_ = true;
        }
    }
    ++processedCount_;
    eoi_ = eoi_ || (processedCount_ >= tilesTotal_);
    return true;
}

void TileIteratorByRect::reset() {
    processedCount_ = 0;
    eoi_ = rect_.rect().isEmpty() || tilesTotal_ <= 0;
    if (!eoi_) {
        current_ = startPoint_;
    }
}

// --- TileIteratorSpiralByRect ----------------------------------------------------------------

TileIteratorSpiralByRect::TileIteratorSpiralByRect(const TileRect& rect)
    : TileIteratorSpiralByRect(rect, centerOf(rect.rect())) {}

TileIteratorSpiralByRect::TileIteratorSpiralByRect(TileRect rect, PointI centre)
    : rect_(std::move(rect)), tilesTotal_(calcRectTilesTotal(rect_.rect())), centre_(centre),
      maxRadius_(getMaxRing(centre_, rect_.rect())) {
    reset();
}

bool TileIteratorSpiralByRect::checkPoint(PointI p) const noexcept {
    const RectI r = rect_.rect();
    return p.x() >= r.left && p.y() >= r.top && p.x() < r.right && p.y() < r.bottom;
}

int TileIteratorSpiralByRect::getMaxRing(PointI centre, const RectI& rect) noexcept {
    int result = centre.x() - rect.left;
    int rad = rect.right - centre.x();
    if (rad > result) {
        result = rad;
    }
    rad = centre.y() - rect.top;
    if (rad > result) {
        result = rad;
    }
    rad = rect.bottom - centre.y();
    if (rad > result) {
        result = rad;
    }
    return result;
}

int TileIteratorSpiralByRect::getTilesInRingCount(int ring) noexcept {
    if (ring == 0) {
        return 1;
    }
    if (ring > 0) {
        return (ring * 2) * 4;
    }
    return 0;
}

// GetDeltaByRingAndIndex, u_TileIteratorSpiralByRect.pas:96-143. The ring is split into eight
// segments of exactly `ring` tiles each; the +-1 offsets and the eight-way split (rather than a
// naive four-sided walk with sides of 2*ring) are load-bearing for the exact iteration order.
PointI TileIteratorSpiralByRect::getDeltaByRingAndIndex(int ring, int index) noexcept {
    if (ring <= 0) {
        return {0, 0};
    }
    const int tilesInLine = ring;
    const int lineIndex = index / tilesInLine;
    const int indexInLine = index - lineIndex * tilesInLine;
    switch (lineIndex) {
    case 0:
        return {1 + indexInLine, -ring};
    case 1:
        return {ring, 1 - ring + indexInLine};
    case 2:
        return {ring, 1 + indexInLine};
    case 3:
        return {ring - 1 - indexInLine, ring};
    case 4:
        return {-1 - indexInLine, ring};
    case 5:
        return {-ring, ring - 1 - indexInLine};
    case 6:
        return {-ring, -1 - indexInLine};
    case 7:
        return {1 - ring + indexInLine, -ring};
    default:
        return {0, 0};
    }
}

bool TileIteratorSpiralByRect::next(PointI& tile) {
    bool result = false;
    while (!eoi_ && !result) {
        const PointI delta = getDeltaByRingAndIndex(currentRing_, indexInRing_);
        tile = {centre_.x() + delta.x(), centre_.y() + delta.y()};
        ++indexInRing_;
        if (indexInRing_ >= getTilesInRingCount(currentRing_)) {
            ++currentRing_;
            indexInRing_ = 0;
            if (currentRing_ > maxRadius_) {
                eoi_ = true;
            }
        }
        result = checkPoint(tile);
    }
    return result;
}

void TileIteratorSpiralByRect::reset() {
    eoi_ = rect_.rect().isEmpty();
    currentRing_ = 0;
    indexInRing_ = 0;
}

// --- TileIteratorByPolygon -------------------------------------------------------------------

namespace {

RectI computeTilesRectRaw(const ProjectionPtr& projection,
                          const std::shared_ptr<const IGeometryProjectedPolygon>& polygon) {
    if (!projection || !polygon) {
        return {};
    }
    return roundRect(projection->pixelRectFloat2TileRectFloat(polygon->bounds()), RectRounding::Outside);
}

} // namespace

TileIteratorByPolygon::TileIteratorByPolygon(ProjectionPtr projection,
                                             const std::shared_ptr<const IGeometryProjectedPolygon>& polygon,
                                             qint64 tilesToProcess, std::optional<PointI> startPoint)
    : projection_(std::move(projection)), polygon_(polygon),
      rect_(projection_, computeTilesRectRaw(projection_, polygon)),
      startPoint_(startPoint.value_or(rect_.rect().topLeft())), tilesTotal_(tilesToProcess),
      stopOnProcessedTilesCount_(tilesToProcess != -1) {
    if (!polygon_) {
        // u_TileIteratorByPolygon.pas:95-97: Assert(False); MakeEmptySetup -- but SASPlanet.dproj's
        // Base property group (shared by every configuration, including Debug) sets
        // DCC_AssertionsAtRuntime=False, so Assert() never raises in any legacy build; legacy
        // always falls through to MakeEmptySetup for a null projected polygon. This IS a reachable,
        // legitimate case here too: TileIteratorFactory::makeTileIterator passes a null projected
        // polygon straight through when nothing survives projection (u_TileIteratorFactory.pas:91's
        // Supports(nil) == False fallthrough). Q_ASSERT would be fatal in this build (no NDEBUG),
        // unlike legacy's compiled-out Assert, so it is omitted here to match legacy's actual
        // (assertions-disabled) runtime behavior: empty setup, no crash.
        makeEmptySetup();
        return;
    }
    if (auto single = std::dynamic_pointer_cast<const IGeometryProjectedSinglePolygon>(polygon_)) {
        singleLine_ = std::move(single);
    } else if (auto multi = std::dynamic_pointer_cast<const IGeometryProjectedMultiPolygon>(polygon_)) {
        multiProjected_ = multi;
        if (multi->count() == 1) {
            singleLine_ = multi->item(0);
        } else {
            computeColumnRanges();
        }
    } else {
        // legacy: Assert(False); MakeEmptySetup; Exit -- neither concrete hierarchy implements
        // this branch, so it is unreachable in practice.
        Q_ASSERT(false);
        makeEmptySetup();
        return;
    }
    reset();
}

void TileIteratorByPolygon::makeEmptySetup() {
    // u_TileIteratorByPolygon.pas:235-244: also resets FTilesRect/FStartPoint to zero, so the two
    // unreachable-in-practice "neither single nor multi" / "null polygon" branches above cannot
    // leave rect_ holding the polygon's (possibly non-empty) bounds with a null multiProjected_.
    tilesTotal_ = 0;
    rect_ = TileRect(projection_, RectI{});
    startPoint_ = PointI{0, 0};
    reset();
}

void TileIteratorByPolygon::computeColumnRanges() {
    // A part meets the pixel box of column c when its bounds do (isIntersecProjectedRect is inclusive):
    // ceil(left) - 1 <= c <= floor(right), in tile units (a division by 256, exact).
    std::vector<std::pair<int, int>> ranges;
    for (std::size_t i = 0; i < multiProjected_->count(); ++i) {
        const DoubleRect tiles =
            projection_->pixelRectFloat2TileRectFloat(multiProjected_->item(i)->bounds());
        ranges.emplace_back(static_cast<int>(std::ceil(tiles.left)) - 1,
                            static_cast<int>(std::floor(tiles.right)));
    }
    std::ranges::sort(ranges);
    columnRanges_.clear();
    for (const auto& range : ranges) {
        if (!columnRanges_.empty() && range.first <= columnRanges_.back().second + 1) {
            columnRanges_.back().second = std::max(columnRanges_.back().second, range.second);
        } else {
            columnRanges_.push_back(range);
        }
    }
}

bool TileIteratorByPolygon::advanceToPartColumn(const RectI& r) {
    const int x = current_.x();
    const auto it = std::ranges::lower_bound(columnRanges_, x, {}, &std::pair<int, int>::second);
    if (it == columnRanges_.end()) {
        current_.rx() = r.right;
        return false;
    }
    if (it->first > x) { // the same move to a new column as the end of next()'s inner loop
        current_.rx() = it->first;
        current_.ry() = r.top;
    }
    return current_.x() < r.right;
}

bool TileIteratorByPolygon::internalIntersectPolygon(const DoubleRect& r) {
    if (singleLine_) {
        return singleLine_->isRectIntersectPolygon(r);
    }
    if (lastUsedLine_ && lastUsedLine_->isRectIntersectPolygon(r)) {
        return true;
    }
    for (std::size_t i = 0; i < multiProjected_->count(); ++i) {
        const auto& line = multiProjected_->item(i);
        if (line.get() != lastUsedLine_.get() && line->isRectIntersectPolygon(r)) {
            lastUsedLine_ = line;
            return true;
        }
    }
    return false;
}

bool TileIteratorByPolygon::next(PointI& tile) {
    if (stopOnProcessedTilesCount_ && processedTilesCount_ >= tilesTotal_) {
        return false;
    }
    const RectI r = rect_.rect();
    bool result = false;
    while (current_.x() < r.right) {
        if (!columnRanges_.empty() && !advanceToPartColumn(r)) {
            break;
        }
        while (current_.y() < r.bottom) {
            const DoubleRect pixelRect = projection_->tilePos2PixelRectFloat(current_);
            if (internalIntersectPolygon(pixelRect)) {
                tile = current_;
                result = true;
            }
            current_.ry()++;
            if (result) {
                break;
            }
        }
        if (result) {
            break;
        }
        if (current_.y() >= r.bottom) {
            current_.ry() = r.top;
            current_.rx()++;
        }
    }
    if (result) {
        ++processedTilesCount_;
    }
    return result;
}

void TileIteratorByPolygon::reset() {
    lastUsedLine_.reset();
    processedTilesCount_ = 0;
    current_ = startPoint_;
}

qint64 TileIteratorByPolygon::tilesTotal() {
    // u_TileIteratorByPolygon.pas:144-150 GetTilesTotal: lazy, memoised, delegates to
    // CalcTileCountInProjectedPolygon -- a different algorithm from next() (recursive bisection,
    // not a per-tile scan), so this may legitimately differ from the count next() yields (a
    // deviation from legacy).
    if (tilesTotal_ < 0) {
        tilesTotal_ = calcTileCountInProjectedPolygon(*projection_, *polygon_);
    }
    return tilesTotal_;
}

// --- TileIteratorByParts ---------------------------------------------------------------------

namespace {

constexpr double kTileEdgePixels = 256.0;
constexpr double kHair = 1e-6; // pixels
constexpr double kThinPixels = 2.0;

// The part meets the box of the tile shrunk by the hair.
bool outlineHit(const IProjection& projection, const IGeometryProjectedSinglePolygon& polygon, int x, int y) {
    const DoubleRect box = projection.tilePos2PixelRectFloat(PointI{x, y});
    return polygon.isRectIntersectPolygon(
        DoubleRect{box.left + kHair, box.top + kHair, box.right - kHair, box.bottom - kHair});
}

RectI emptyIfNone(const RectI& r) {
    return r.right > r.left && r.bottom > r.top ? r : RectI{};
}

} // namespace

TileIteratorByParts::TileIteratorByParts(ProjectionPtr projection, std::vector<TilePart> parts,
                                         qint64 tilesToProcess, std::optional<PointI> startPoint)
    : projection_(std::move(projection)), rect_(projection_, RectI{}), tilesTotal_(tilesToProcess),
      stopOnProcessedTilesCount_(tilesToProcess != -1) {
    const RectI world = projection_->tileRect();
    RectI all{};
    bool first = true;
    for (const TilePart& given : parts) {
        const DoubleRect b = given.bounds;
        Part part;
        part.polygon = given.polygon;
        part.forced = !part.polygon;
        // The tiles whose box, shrunk by the hair, meets the bounds (the test is inclusive).
        part.tiles = RectI{static_cast<int>(std::ceil((b.left + kHair) / kTileEdgePixels)) - 1,
                           static_cast<int>(std::ceil((b.top + kHair) / kTileEdgePixels)) - 1,
                           static_cast<int>(std::floor((b.right - kHair) / kTileEdgePixels)) + 1,
                           static_cast<int>(std::floor((b.bottom - kHair) / kTileEdgePixels)) + 1};
        if (part.tiles.right <= part.tiles.left || part.tiles.bottom <= part.tiles.top) {
            const int x = static_cast<int>(std::floor((b.left + b.right) / 2 / kTileEdgePixels));
            const int y = static_cast<int>(std::floor((b.top + b.bottom) / 2 / kTileEdgePixels));
            part.tiles = RectI{x, y, x + 1, y + 1};
            part.forced = true; // without the test: the tile of the part
        }
        part.tiles.left = std::max(part.tiles.left, world.left);
        part.tiles.top = std::max(part.tiles.top, world.top);
        part.tiles.right = std::min(part.tiles.right, world.right);
        part.tiles.bottom = std::min(part.tiles.bottom, world.bottom);
        part.tiles = emptyIfNone(part.tiles);
        if (part.tiles.right <= part.tiles.left) {
            continue;
        }
        // A part under two pixels in one direction may be thinned by the projection to a sliver that touches
        // no tile: only then it takes the tiles of its bounds.
        if (!part.forced && std::min(b.right - b.left, b.bottom - b.top) < kThinPixels) {
            bool any = false;
            for (int x = part.tiles.left; x < part.tiles.right && !any; ++x) {
                for (int y = part.tiles.top; y < part.tiles.bottom && !any; ++y) {
                    any = outlineHit(*projection_, *part.polygon, x, y);
                }
            }
            part.forced = !any;
        }
        if (first) {
            all = part.tiles;
            first = false;
        } else {
            all = RectI{std::min(all.left, part.tiles.left), std::min(all.top, part.tiles.top),
                        std::max(all.right, part.tiles.right), std::max(all.bottom, part.tiles.bottom)};
        }
        parts_.push_back(std::move(part));
    }
    given_ = std::move(parts);
    rect_ = TileRect(projection_, all);
    startPoint_ = startPoint.value_or(all.topLeft());
    current_ = startPoint_;
}

bool TileIteratorByParts::hit(int x, int y) const {
    for (const Part& part : parts_) {
        if (x < part.tiles.left || x >= part.tiles.right || y < part.tiles.top || y >= part.tiles.bottom) {
            continue;
        }
        if (part.forced) {
            return true;
        }
        if (outlineHit(*projection_, *part.polygon, x, y)) {
            return true;
        }
    }
    return false;
}

bool TileIteratorByParts::next(PointI& tile) {
    if (stopOnProcessedTilesCount_ && processedTilesCount_ >= tilesTotal_) {
        return false;
    }
    const RectI r = rect_.rect();
    while (current_.x() < r.right) {
        const int x = current_.x();
        int rowFrom = std::numeric_limits<int>::max();
        int rowTo = std::numeric_limits<int>::min();
        int nextColumn = std::numeric_limits<int>::max();
        for (const Part& part : parts_) {
            if (x >= part.tiles.left && x < part.tiles.right) {
                rowFrom = std::min(rowFrom, part.tiles.top);
                rowTo = std::max(rowTo, part.tiles.bottom);
            } else if (part.tiles.left > x) {
                nextColumn = std::min(nextColumn, part.tiles.left);
            }
        }
        if (rowTo == std::numeric_limits<int>::min()) { // no part here: the next column of a part
            if (nextColumn == std::numeric_limits<int>::max()) {
                break;
            }
            current_ = PointI{nextColumn, r.top};
            continue;
        }
        for (int y = std::max(current_.y(), rowFrom); y < rowTo; ++y) {
            if (hit(x, y)) {
                current_.ry() = y + 1;
                tile = PointI{x, y};
                ++processedTilesCount_;
                return true;
            }
        }
        current_ = PointI{x + 1, r.top};
    }
    current_.rx() = r.right;
    return false;
}

void TileIteratorByParts::reset() {
    processedTilesCount_ = 0;
    current_ = startPoint_;
}

qint64 TileIteratorByParts::tilesTotal() {
    if (tilesTotal_ < 0) {
        TileIteratorByParts walk(projection_, given_);
        qint64 count = 0;
        PointI tile;
        while (walk.next(tile)) {
            ++count;
        }
        tilesTotal_ = count;
    }
    return tilesTotal_;
}

} // namespace cg::geo
