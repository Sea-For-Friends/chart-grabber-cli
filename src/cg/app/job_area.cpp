// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// New code (no legacy unit). See job_area.h.
#include "cg/app/job_area.h"

#include "cg/app/area_cut.h"
#include "cg/app/gpx_route_reader.h"
#include "cg/core/config_provider_ini.h"
#include "cg/geo/config_provider_helpers.h"
#include "cg/geo/point_stream.h"

#include <QFile>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <vector>

namespace cg::app {

namespace {

constexpr double kMaxLat = 85.0511;
constexpr double kSwappedWidth =
    270.0; // a box from west across 180 to east wider than this is likely swapped
constexpr double kClamp =
    179.9999999; // a corridor point this close to +-180 was clamped by the corridor code

std::unexpected<CliError> refuse(const QString& text) {
    return std::unexpected(CliError{3, text});
}

using Polygon = std::shared_ptr<const geo::IGeometryLonLatPolygon>;
using Points = std::vector<geo::LonLat>;

// One ring of an area in one world (between -180 and 180), with the holes that lie in it.
struct Piece {
    int world = 0;
    Points outer;
    std::vector<Points> holes;
};

// True when the smallest arc of the world that covers all the boxes holds the 180 degree meridian: the boxes
// are the parts of one area that lies across it: the gap between the boxes that holds the seam is not the
// biggest one.
bool partsLieAcrossTheSeam(std::vector<geo::LonLatRect> boxes) {
    if (boxes.size() < 2) {
        return false;
    }
    std::ranges::sort(boxes, {}, &geo::LonLatRect::left);
    std::vector<std::pair<double, double>> merged;
    for (const geo::LonLatRect& box : boxes) {
        if (!merged.empty() && box.left <= merged.back().second) {
            merged.back().second = std::max(merged.back().second, box.right);
        } else {
            merged.emplace_back(box.left, box.right);
        }
    }
    if (merged.size() < 2) {
        return false;
    }
    double seamGap = merged.front().first + 360.0 - merged.back().second;
    double biggest = 0;
    for (std::size_t i = 1; i < merged.size(); ++i) {
        biggest = std::max(biggest, merged[i].first - merged[i - 1].second);
    }
    return biggest > seamGap + 1e-6; // segments at -90.1 and 89.9 are not one area by rounding
}

// The area is the marked one (one rule per part, kept in the session) when a ring was cut at 180, or when its
// parts, seen by `boxes`, lie across the seam. A multi-polygon only.
Polygon markIfAcross(Polygon polygon, bool cut, const std::vector<geo::LonLatRect>& boxes) {
    const auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(polygon);
    if (!multi || !(cut || partsLieAcrossTheSeam(boxes))) {
        return polygon;
    }
    return std::make_shared<const geo::GeometryLonLatCrossingPolygon>(multi);
}

// A ring in more than one world was cut at the seam.
bool wasCut(const std::vector<Piece>& pieces) {
    return std::ranges::any_of(pieces,
                               [&](const Piece& piece) { return piece.world != pieces.front().world; });
}

// The pieces become one polygon; `cut`: a ring was cut at 180.
Polygon assemble(const geo::GeometryLonLatFactory& factory, const std::vector<Piece>& pieces, bool cut) {
    auto builder = factory.makePolygonBuilder();
    std::vector<geo::LonLatRect> boxes;
    for (const Piece& piece : pieces) {
        builder.addOuter(std::make_shared<const Points>(piece.outer));
        for (const Points& hole : piece.holes) {
            builder.addHole(std::make_shared<const Points>(hole));
        }
        const auto [low, high] = std::ranges::minmax(piece.outer, {}, &geo::LonLat::lon);
        boxes.push_back(geo::LonLatRect{low.lon, 0, high.lon, 0});
    }
    auto polygon = std::dynamic_pointer_cast<const geo::IGeometryLonLatPolygon>(builder.makeStaticAndClear());
    return markIfAcross(std::move(polygon), cut, boxes);
}

bool containsPoint(const Points& ring, geo::LonLat p) { // even-odd, in lon/lat
    bool in = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        if ((ring[i].lat > p.lat) != (ring[j].lat > p.lat) &&
            p.lon < (ring[j].lon - ring[i].lon) * (p.lat - ring[i].lat) / (ring[j].lat - ring[i].lat) +
                        ring[i].lon) {
            in = !in;
        }
    }
    return in;
}

// A point strictly inside the ring (a hole cut by the seam has vertices on the border of its owner): the
// middle of a diagonal that lies inside, else the mean of the corners.
geo::LonLat pointInside(const Points& ring) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        for (std::size_t j = i + 2; j < ring.size(); ++j) {
            const geo::LonLat middle{(ring[i].lon + ring[j].lon) / 2, (ring[i].lat + ring[j].lat) / 2};
            if (containsPoint(ring, middle)) {
                return middle;
            }
        }
    }
    geo::LonLat mean{0, 0};
    for (const geo::LonLat& p : ring) {
        mean.lon += p.lon / static_cast<double>(ring.size());
        mean.lat += p.lat / static_cast<double>(ring.size());
    }
    return mean;
}

// A ring with continuous longitudes (and its holes in the same frame) cut into its worlds.
std::vector<Piece> cutPolygon(const Points& outer, const std::vector<Points>& holes,
                              const geo::IProjection& projection) {
    std::vector<Piece> pieces;
    for (WorldRings& world : cutIntoWorlds(outer, projection)) {
        for (Points& ring : world.rings) {
            pieces.push_back(Piece{world.world, std::move(ring), {}});
        }
    }
    for (const Points& hole : holes) {
        for (WorldRings& world : cutIntoWorlds(hole, projection)) {
            for (Points& ring : world.rings) {
                const geo::LonLat inside = pointInside(ring);
                Piece* home = nullptr;
                for (Piece& piece : pieces) {
                    if (piece.world == world.world && (!home || containsPoint(piece.outer, inside))) {
                        home = &piece;
                        if (containsPoint(piece.outer, inside)) {
                            break;
                        }
                    }
                }
                if (home) {
                    home->holes.push_back(std::move(ring));
                }
            }
        }
    }
    return pieces;
}

std::expected<Polygon, CliError> rectangleArea(const Job& job, const geo::GeometryLonLatFactory& factory,
                                               const std::function<void(const QString&)>& warn) {
    const geo::LonLatRect& box = job.bbox; // left = west, top = north, right = east, bottom = south
    const struct {
        double value;
        double limit;
        const char* what;
    } checks[] = {{box.left, 180.0, "west"},
                  {box.right, 180.0, "east"},
                  {box.bottom, kMaxLat, "south"},
                  {box.top, kMaxLat, "north"}};
    for (const auto& check : checks) {
        if (!(std::abs(check.value) <= check.limit)) {
            return refuse(QStringLiteral("bounding box: %1 value %2 is outside +-%3")
                              .arg(QLatin1String(check.what))
                              .arg(check.value)
                              .arg(check.limit));
        }
    }
    if (!(box.bottom < box.top)) {
        return refuse(QStringLiteral("bounding box: south must be below north"));
    }
    if (box.left < box.right) {
        return factory.createPolygonByRect(box);
    }
    // West above east (or the same meridian written as 180 and -180): from west to 180 and from -180 to east.
    // A part of no width is not made; 179,..,-180 is the box from 179 to 180.
    const bool westPart = box.left < 180.0;
    const bool eastPart = box.right > -180.0;
    if (box.left == box.right || (!westPart && !eastPart)) {
        return refuse(
            QStringLiteral("bounding box: west and east are the same longitude, the box has no width"));
    }
    const double width = 360.0 - (box.left - box.right);
    if (width > kSwappedWidth) {
        return refuse(QStringLiteral("bounding box: west %1 is above east %2, which makes an area %3° wide "
                                     "across the 180° meridian; are west and east swapped?")
                          .arg(box.left)
                          .arg(box.right)
                          .arg(width));
    }
    warn(QStringLiteral("bounding box: west is above east; the area goes across the 180° meridian and is %1° "
                        "wide")
             .arg(width));
    auto builder = factory.makePolygonBuilder();
    if (westPart) {
        builder.addPolygon(*factory.createPolygonByRect({box.left, box.top, 180.0, box.bottom}));
    }
    if (eastPart) {
        builder.addPolygon(*factory.createPolygonByRect({-180.0, box.top, box.right, box.bottom}));
    }
    auto polygon = std::dynamic_pointer_cast<const geo::IGeometryLonLatPolygon>(builder.makeStaticAndClear());
    const auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(polygon);
    if (multi) {
        return std::make_shared<const geo::GeometryLonLatCrossingPolygon>(multi);
    }
    return polygon;
}

// A ring of a .hlg file: the text of its refusal, or nothing. An edge that turns more than 180 degrees of
// longitude (the closing edge too) is refused (a ring that turns round the world has such an edge); the edge
// from -180 to 180 (both within 1e-6) is the whole-width ring of a world rectangle and stays as it was, but
// only when the ring read the short way has no width.
std::optional<QString> hlgRingRefusal(std::span<const geo::LonLat> ring, const QString& file) {
    constexpr double kTolerance = 1e-6;
    if (ring.size() < 2) {
        return std::nullopt;
    }
    const std::vector<double> lons = unwrapLongitudes(ring);
    const auto [low, high] = std::ranges::minmax(lons);
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const geo::LonLat a = ring[i];
        const geo::LonLat b = ring[(i + 1) % ring.size()];
        if (std::abs(b.lon - a.lon) <= 180.0) {
            continue;
        }
        const bool wholeWidth =
            (std::abs(a.lon + 180.0) <= kTolerance && std::abs(b.lon - 180.0) <= kTolerance) ||
            (std::abs(a.lon - 180.0) <= kTolerance && std::abs(b.lon + 180.0) <= kTolerance);
        if (wholeWidth && high - low <= kTolerance) {
            continue;
        }
        QString text =
            QStringLiteral(
                "%1: a ring has an edge longer than 180° of longitude (from %2 to %3); it would "
                "go the long way round the world. Put a vertex in the middle of the edge, or write "
                "the longitudes past 180 (179 and 181) instead of 179 and -179")
                .arg(file)
                .arg(a.lon)
                .arg(b.lon);
        if (wholeWidth) { // the other vertices make this edge a real long one
            text += QStringLiteral(". A ring over the whole width needs a vertex in the middle of every edge "
                                   "from -180 to 180, this one too");
        }
        return text;
    }
    return std::nullopt;
}

std::expected<Polygon, CliError> polygonFileArea(const Job& job, const geo::GeometryLonLatFactory& factory,
                                                 const geo::IProjection& projection,
                                                 const std::function<void(const QString&)>& warn) {
    auto ini = core::ConfigProviderIni::open(job.polygonFile);
    if (!ini) {
        return refuse(ini.error().what());
    }
    const auto section = (*ini)->subItem(u"HIGHLIGHTING");
    if (!section) {
        return refuse(QStringLiteral("no [HIGHLIGHTING] section in %1").arg(job.polygonFile));
    }
    auto polygon = geo::readPolygon(*section, factory);
    if (!polygon) { // readPolygon gives null when no first point is found
        return refuse(QStringLiteral("no polygon in %1").arg(job.polygonFile));
    }
    std::vector<std::shared_ptr<const geo::IGeometryLonLatSinglePolygon>> singles;
    if (const auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(polygon)) {
        for (std::size_t i = 0; i < multi->count(); ++i) {
            singles.push_back(multi->item(i));
        }
    } else if (const auto single =
                   std::dynamic_pointer_cast<const geo::IGeometryLonLatSinglePolygon>(polygon)) {
        singles.push_back(single);
    } else {
        return polygon;
    }
    for (const auto& single : singles) {
        std::optional<QString> why = hlgRingRefusal(single->outerBorder()->points(), job.polygonFile);
        for (std::size_t h = 0; h < single->holeCount() && !why; ++h) {
            why = hlgRingRefusal(single->holeBorder(h)->points(), job.polygonFile);
        }
        if (why) {
            return refuse(*why);
        }
    }
    const auto beyond = [](const geo::IGeometryLonLatSinglePolygon& single) {
        const auto outside = [](const geo::LonLat& p) { return std::abs(p.lon) > 180.0; };
        if (std::ranges::any_of(single.outerBorder()->points(), outside)) {
            return true;
        }
        for (std::size_t h = 0; h < single.holeCount(); ++h) {
            if (std::ranges::any_of(single.holeBorder(h)->points(), outside)) {
                return true;
            }
        }
        return false;
    };
    if (!std::ranges::any_of(singles, [&](const auto& single) { return beyond(*single); })) {
        return polygon; // nothing to read in a new way: the file as it was
    }
    // A longitude beyond +-180 is the same place round the world: the ring is cut at the meridian, the holes
    // follow it. Holes are moved by whole turns into the frame of their outer ring.
    std::vector<Piece> pieces;
    bool wasCutAny = false;
    for (const auto& single : singles) {
        const auto outerPoints = single->outerBorder()->points();
        const Points outer(outerPoints.begin(), outerPoints.end());
        if (!beyond(*single)) {
            Piece piece{0, outer, {}};
            for (std::size_t h = 0; h < single->holeCount(); ++h) {
                const auto hole = single->holeBorder(h)->points();
                piece.holes.emplace_back(hole.begin(), hole.end());
            }
            pieces.push_back(std::move(piece));
            continue;
        }
        const bool onlyAHole = std::ranges::none_of(
            single->outerBorder()->points(), [](const geo::LonLat& p) { return std::abs(p.lon) > 180.0; });
        warn(QStringLiteral("%1: %2 has longitudes beyond 180°; it is wrapped round the world and read as an "
                            "area across the 180° meridian")
                 .arg(job.polygonFile,
                      onlyAHole ? QStringLiteral("a hole of a ring") : QStringLiteral("a ring")));
        const auto middle = [](const Points& ring) {
            const auto [low, high] =
                std::ranges::minmax(ring | std::views::transform([](const geo::LonLat& p) { return p.lon; }));
            return (low + high) / 2;
        };
        std::vector<Points> holes;
        for (std::size_t h = 0; h < single->holeCount(); ++h) {
            const auto hole = single->holeBorder(h)->points();
            Points moved(hole.begin(), hole.end());
            const double turns = std::round((middle(outer) - middle(moved)) / 360.0) * 360.0;
            for (geo::LonLat& p : moved) {
                p.lon += turns;
            }
            holes.push_back(std::move(moved));
        }
        std::vector<Piece> cut = cutPolygon(outer, holes, projection);
        wasCutAny = wasCutAny || wasCut(cut);
        pieces.insert(pieces.end(), std::make_move_iterator(cut.begin()), std::make_move_iterator(cut.end()));
    }
    if (pieces.empty()) {
        return refuse(QStringLiteral("no polygon in %1").arg(job.polygonFile));
    }
    return assemble(factory, pieces, wasCutAny);
}

// The corridor of one part of a route in its own frame: the longitudes are made continuous, turned so that
// the middle of the span is at 0, run through the ported corridor code, turned back and cut at the meridian.
std::expected<std::vector<Piece>, CliError> corridorPieces(const Points& part, double widthNm,
                                                           const geo::IProjection& projection,
                                                           const geo::GeometryLonLatFactory& factory,
                                                           const QString& file, bool& cutAtSeam) {
    const std::vector<double> lons = unwrapLongitudes(part);
    const auto [low, high] = std::ranges::minmax(lons);
    const double middle = (low + high) / 2;
    Points turned;
    for (std::size_t i = 0; i < part.size(); ++i) {
        turned.push_back({lons[i] - middle, part[i].lat});
    }
    const auto line =
        std::dynamic_pointer_cast<const geo::IGeometryLonLatLine>(factory.createLine(turned, nullptr));
    const auto corridor = line ? corridorByLine(*line, widthNm, projection, factory) : nullptr;
    std::vector<Points> rings;
    if (const auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(corridor)) {
        for (std::size_t i = 0; i < multi->count(); ++i) {
            const auto points = multi->item(i)->outerBorder()->points();
            rings.emplace_back(points.begin(), points.end());
        }
    } else if (const auto single =
                   std::dynamic_pointer_cast<const geo::IGeometryLonLatSinglePolygon>(corridor)) {
        const auto points = single->outerBorder()->points();
        rings.emplace_back(points.begin(), points.end());
    }
    std::vector<Piece> pieces;
    for (Points& ring : rings) {
        for (geo::LonLat& p : ring) {
            if (std::abs(p.lon) >= kClamp) { // the corridor code clamped a corner at the edge of the world
                return refuse(
                    QStringLiteral("the route in %1 spans %2° of longitude and with its corridor it "
                                   "reaches round the whole world; split the route into shorter ones")
                        .arg(file)
                        .arg(high - low));
            }
            p.lon += middle;
        }
        std::vector<Piece> cut = cutPolygon(ring, {}, projection);
        cutAtSeam = cutAtSeam || wasCut(cut);
        pieces.insert(pieces.end(), std::make_move_iterator(cut.begin()), std::make_move_iterator(cut.end()));
    }
    return pieces;
}

std::expected<Polygon, CliError> routeArea(const Job& job, const geo::GeometryLonLatFactory& factory,
                                           const geo::IProjection& projection,
                                           const std::function<void(const QString&)>& warn) {
    QFile file(job.routeFile);
    if (!file.open(QIODevice::ReadOnly)) {
        return refuse(QStringLiteral("%1: %2").arg(job.routeFile, file.errorString()));
    }
    auto read = readGpxRoutes(file);
    if (!read) {
        return std::unexpected(CliError{2, read.error().what()});
    }
    const GpxRoute* route = nullptr;
    if (job.routeName.isEmpty()) {
        if (!read->routes.empty()) {
            route = &read->routes.front();
        }
    } else {
        QStringList names;
        for (const GpxRoute& candidate : read->routes) {
            if (candidate.name == job.routeName) {
                route = &candidate;
                break;
            }
            names.push_back(candidate.name);
        }
        if (!route) {
            return refuse(QStringLiteral("no route named \"%1\" in %2; found: %3")
                              .arg(job.routeName, job.routeFile, names.join(QStringLiteral(", "))));
        }
    }
    if (read->skippedPoints > 0 || read->droppedParts > 0) {
        warn(QStringLiteral("%1: %2 point(s) with an invalid position (longitude beyond 180°, latitude "
                            "beyond 90° or not a number) skipped, %3 part(s) with a single point "
                            "dropped")
                 .arg(job.routeFile)
                 .arg(read->skippedPoints)
                 .arg(read->droppedParts));
    }
    if (!route) {
        return refuse(QStringLiteral("no route or track in %1").arg(job.routeFile));
    }
    std::size_t total = 0;
    bool longStep = false;
    for (const auto& part : route->parts) {
        total += part.size();
        for (std::size_t i = 1; i < part.size(); ++i) {
            longStep = longStep || std::abs(part[i].lon - part[i - 1].lon) > 180.0;
        }
    }
    if (total < 2) {
        return refuse(QStringLiteral("the route in %1 has fewer than two points").arg(job.routeFile));
    }
    const auto line = std::dynamic_pointer_cast<const geo::IGeometryLonLatLine>(route->toLine(factory));
    if (!line) {
        return refuse(QStringLiteral("the route in %1 has fewer than two points").arg(job.routeFile));
    }
    auto polygon = corridorByLine(*line, job.corridorNm, projection, factory);
    if (!polygon) {
        return refuse(QStringLiteral("no polygon from the route in %1").arg(job.routeFile));
    }
    // The ported corridor code clamps a corner at +-180. Only a route with a step over 180 degrees or a
    // corridor that reaches the edge is made again part by part; every other route keeps the result as it is.
    const auto reachesEdge = [&] {
        const auto outerReaches = [](const geo::IGeometryLonLatSinglePolygon& single) {
            return std::ranges::any_of(single.outerBorder()->points(),
                                       [](const geo::LonLat& p) { return std::abs(p.lon) >= kClamp; });
        };
        if (const auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(polygon)) {
            for (std::size_t i = 0; i < multi->count(); ++i) {
                if (outerReaches(*multi->item(i))) {
                    return true;
                }
            }
            return false;
        }
        const auto single = std::dynamic_pointer_cast<const geo::IGeometryLonLatSinglePolygon>(polygon);
        return single && outerReaches(*single);
    };
    if (!longStep && !reachesEdge()) {
        // parts on both sides of the seam are one area across it; seen by the extent of the route points, not
        // of the corridors, so a route that only comes near 180 from both sides is not one
        std::vector<geo::LonLatRect> boxes;
        for (const Points& part : route->parts) {
            const auto [low, high] = std::ranges::minmax(part, {}, &geo::LonLat::lon);
            boxes.push_back(geo::LonLatRect{low.lon, 0, high.lon, 0});
        }
        return markIfAcross(std::move(polygon), false, boxes);
    }
    std::vector<Piece> pieces;
    bool cutAtSeam = false;
    for (const Points& part : route->parts) {
        auto made = corridorPieces(part, job.corridorNm, projection, factory, job.routeFile, cutAtSeam);
        if (!made) {
            return std::unexpected(made.error());
        }
        pieces.insert(pieces.end(), std::make_move_iterator(made->begin()),
                      std::make_move_iterator(made->end()));
    }
    if (pieces.empty()) {
        return refuse(QStringLiteral("no polygon from the route in %1").arg(job.routeFile));
    }
    return assemble(factory, pieces, cutAtSeam);
}

// A new job's area of several parts is walked part by part, so that the count, the budget and the walk agree
// (a crossing area is already marked).
std::expected<std::shared_ptr<const geo::IGeometryLonLatPolygon>, CliError>
markMultiPart(std::expected<std::shared_ptr<const geo::IGeometryLonLatPolygon>, CliError> area) {
    if (!area || geo::isPartsArea(**area)) {
        return area;
    }
    if (auto multi = std::dynamic_pointer_cast<const geo::IGeometryLonLatMultiPolygon>(*area)) {
        return std::make_shared<const geo::GeometryLonLatPartsPolygon>(std::move(multi));
    }
    return area;
}

std::expected<std::shared_ptr<const geo::IGeometryLonLatPolygon>, CliError>
buildAreaOfKind(const Job& job, const geo::GeometryLonLatFactory& factory,
                const geo::IProjection& corridorProjection, const std::function<void(const QString&)>& warn) {
    switch (job.areaKind) {
    case AreaKind::BBox:
        return rectangleArea(job, factory, warn);
    case AreaKind::PolygonFile:
        return polygonFileArea(job, factory, corridorProjection, warn);
    case AreaKind::Route:
        return routeArea(job, factory, corridorProjection, warn);
    case AreaKind::None:
        break;
    }
    return refuse(QStringLiteral("no area given")); // parseJob refuses this earlier (job.cpp)
}

} // namespace

std::expected<std::shared_ptr<const geo::IGeometryLonLatPolygon>, CliError>
buildArea(const Job& job, const geo::GeometryLonLatFactory& factory,
          const geo::IProjection& corridorProjection, const std::function<void(const QString&)>& warn) {
    return markMultiPart(buildAreaOfKind(job, factory, corridorProjection, warn));
}

// frm_Main.pas:7624-7636: TLonLatPointFilterLine2Poly fed to CreateLonLatPolygonByLonLatPathAndFilter.
std::shared_ptr<const geo::IGeometryLonLatPolygon> corridorByLine(const geo::IGeometryLonLatLine& line,
                                                                  double widthNm,
                                                                  const geo::IProjection& projection,
                                                                  const geo::GeometryLonLatFactory& factory) {
    const double radiusMetres = widthNm * 1852.0 / 2.0;
    std::vector<geo::DoublePoint> scratch;
    const geo::LonLatPointFilter filter = [&](geo::LonLatStream source) {
        return geo::LonLatStream(
            geo::line2Poly(std::move(source).release(), radiusMetres, projection, scratch));
    };
    return std::dynamic_pointer_cast<const geo::IGeometryLonLatPolygon>(
        factory.createPolygonByLineAndFilter(line, filter));
}

} // namespace cg::app
