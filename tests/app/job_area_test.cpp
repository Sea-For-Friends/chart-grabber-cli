// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// Tests for src/cg/app/job_area (new code; inherits MainForm/frm_Main.pas:7624-7636 and the ports of
// u_EnumDoublePointLine2Poly.pas:269-286, u_GeometryLonLatFactory.pas:1123-1150,
// u_ConfigProviderHelpers.pas:239-419). Expected values are literals: the Pascal passes the selection-shadow
// RADIUS to the filter; the port halves the total width, so the corridor of widthNm is
// 2 * radius = widthNm * 1852 metres wide.
#include "cg/app/job_area.h"
#include "cg/core/config_provider_ini.h"
#include "cg/core/ini_file.h"
#include "cg/geo/config_provider_helpers.h"
#include "cg/geo/datum.h"
#include "cg/geo/geometry_factory.h"
#include "cg/geo/geometry_lonlat.h"
#include "cg/geo/projection_set.h"
#include "cg/geo/tile_count.h"

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>
#include <vector>

using cg::app::AreaKind;
using cg::app::buildArea;
using cg::app::Job;
using cg::geo::GeometryLonLatFactory;
using cg::geo::IGeometryLonLatMultiPolygon;
using cg::geo::IGeometryLonLatSinglePolygon;
using cg::geo::LonLat;

namespace {

using Pts = std::vector<LonLat>;

struct Rig {
    GeometryLonLatFactory factory;
    cg::geo::ProjectionSetPtr set =
        cg::geo::ProjectionSetFactory{cg::geo::HashSeed{},
                                      std::make_shared<const cg::geo::DatumFactory>(cg::geo::HashSeed{})}
            .byCode(3857, cg::geo::kTileSplitQuadrate256x256);
    quint8 corridorZoom = 10;
    const cg::geo::IProjection& projection() const { return *set->zoom(corridorZoom); }
    QStringList warnings;
    std::expected<std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>, cg::app::CliError>
    build(const Job& job) {
        return buildArea(job, factory, projection(), [this](const QString& w) { warnings.push_back(w); });
    }
};

Job bboxJob(double west, double south, double east, double north) {
    Job job;
    job.areaKind = AreaKind::BBox;
    job.bbox = {west, north, east, south}; // left, top, right, bottom
    return job;
}

Job routeJob(const QString& file, const QString& name = {}, double widthNm = 4.0) {
    Job job;
    job.areaKind = AreaKind::Route;
    job.routeFile = file;
    job.routeName = name;
    job.corridorNm = widthNm;
    return job;
}

QString writeFile(const QTemporaryDir& dir, const QString& name, const QByteArray& content) {
    const QString path = dir.filePath(name);
    QFile file(path);
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(content);
    return path;
}

QByteArray gpx(const QByteArray& body) {
    return "<?xml version=\"1.0\"?>\n<gpx version=\"1.1\" xmlns=\"http://www.topografix.com/GPX/1/1\">\n" +
           body + "\n</gpx>\n";
}

QByteArray rtept(double lon, double lat) {
    return "<rtept lat=\"" + QByteArray::number(lat, 'f', 6) + "\" lon=\"" + QByteArray::number(lon, 'f', 6) +
           "\"/>";
}

QByteArray route(const QByteArray& name, const std::vector<LonLat>& pts) {
    QByteArray out = "<rte><name>" + name + "</name>";
    for (const LonLat& p : pts) {
        out += rtept(p.lon, p.lat);
    }
    return out + "</rte>";
}

std::vector<LonLat> outerOf(const std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>& polygon) {
    const auto single = std::dynamic_pointer_cast<const IGeometryLonLatSinglePolygon>(polygon);
    EXPECT_TRUE(single != nullptr);
    if (!single) {
        return {};
    }
    const auto points = single->outerBorder()->points();
    return {points.begin(), points.end()};
}

// Even-odd ray cast in lon/lat (the legs are short, the polygons small).
bool inside(const std::vector<LonLat>& ring, LonLat p) {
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

} // namespace

// ---- Rectangle ------------------------------------------------------------------------

TEST(JobArea, RectangleBoundsEqualTheBox) {
    Rig rig;
    const auto area = rig.build(bboxJob(-10.5, -20.25, 30.75, 40.125));
    ASSERT_TRUE(area.has_value());
    const auto bounds = (*area)->bounds();
    EXPECT_EQ(bounds.left, -10.5);
    EXPECT_EQ(bounds.bottom, -20.25);
    EXPECT_EQ(bounds.right, 30.75);
    EXPECT_EQ(bounds.top, 40.125);
    EXPECT_TRUE(rig.warnings.isEmpty());
}

TEST(JobArea, RectangleAcceptsTheLimitsThemselves) {
    Rig rig;
    const auto area = rig.build(bboxJob(-180, -85.0511, 180, 85.0511));
    ASSERT_TRUE(area.has_value());
    EXPECT_EQ((*area)->bounds().right, 180.0);
    EXPECT_EQ((*area)->bounds().top, 85.0511);
}

TEST(JobArea, RectangleRefusesAnEmptyBoxAndASouthNotBelowNorthEachWithItsOwnText) {
    struct Case {
        double w, s, e, n;
        const char* text;
    };
    const char* const noHeight = "bounding box: south must be below north";
    const char* const noWidth = "bounding box: west and east are the same longitude, the box has no width";
    // South equal to north and above it; west equal to east; 180 and -180 are one meridian.
    for (const Case c : {Case{1, 5, 2, 5, noHeight}, Case{1, 6, 2, 5, noHeight}, Case{10, 1, 10, 2, noWidth},
                         Case{180, 1, -180, 2, noWidth}, Case{-180, 1, -180, 2, noWidth}}) {
        Rig rig;
        const auto area = rig.build(bboxJob(c.w, c.s, c.e, c.n));
        ASSERT_FALSE(area.has_value()) << c.w << " " << c.s << " " << c.e << " " << c.n;
        EXPECT_EQ(area.error().exitCode, 3);
        EXPECT_EQ(area.error().message, QString::fromUtf8(c.text));
    }
}

TEST(JobArea, RectangleRefusesEachValueOutsideItsRangeNamingIt) {
    struct Case {
        double w, s, e, n;
        const char* what;
        const char* value;
        const char* limit;
    };
    const Case cases[] = {
        {-181, 0, 10, 10, "west", "-181", "180"},           {0, 0, 181, 10, "east", "181", "180"},
        {0, -86, 10, 10, "south", "-86", "85.0511"},        {0, 0, 10, 86, "north", "86", "85.0511"},
        {0, 0, 10, 85.0512, "north", "85.0512", "85.0511"},
    };
    for (const Case& c : cases) {
        Rig rig;
        const auto area = rig.build(bboxJob(c.w, c.s, c.e, c.n));
        ASSERT_FALSE(area.has_value()) << c.what;
        EXPECT_EQ(area.error().exitCode, 3);
        EXPECT_EQ(area.error().message,
                  QStringLiteral("bounding box: %1 value %2 is outside +-%3")
                      .arg(QLatin1String(c.what), QLatin1String(c.value), QLatin1String(c.limit)))
            << c.what;
    }
}

// ---- .hlg -----------------------------------------------------------------------------

namespace {

QString writeHlg(const QTemporaryDir& dir, const QString& section, const Pts& outer,
                 const GeometryLonLatFactory& f) {
    auto root = cg::core::ConfigProviderIni::wrap(std::make_shared<cg::core::IniFile>());
    auto writer = root->orCreateSubItem(section);
    if (!outer.empty()) {
        cg::geo::writePolygon(*writer, std::dynamic_pointer_cast<const cg::geo::IGeometryLonLatPolygon>(
                                           f.createPolygon(outer)));
    }
    const QString path = dir.filePath(QStringLiteral("area.hlg"));
    EXPECT_TRUE(root->file().saveAs(path).has_value());
    return path;
}

Job hlgJob(const QString& path) {
    Job job;
    job.areaKind = AreaKind::PolygonFile;
    job.polygonFile = path;
    return job;
}

} // namespace

TEST(JobArea, PolygonFileRoundTripGivesTheSamePoints) {
    Rig rig;
    QTemporaryDir dir;
    ASSERT_TRUE(dir.isValid());
    const Pts outer{{10.5, 20.25}, {30.5, 40.25}, {50.5, 20.75}, {30.25, 10.5}};
    const auto area = rig.build(hlgJob(writeHlg(dir, QStringLiteral("HIGHLIGHTING"), outer, rig.factory)));
    ASSERT_TRUE(area.has_value());
    EXPECT_EQ(outerOf(*area), outer);
}

TEST(JobArea, PolygonFileWithoutTheSectionIsRefused) {
    Rig rig;
    QTemporaryDir dir;
    const QString path = writeHlg(dir, QStringLiteral("OTHER"), {{1, 2}, {3, 4}, {5, 2}}, rig.factory);
    const auto area = rig.build(hlgJob(path));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_EQ(area.error().message, QStringLiteral("no [HIGHLIGHTING] section in %1").arg(path));
}

TEST(JobArea, PolygonFileWithAnEmptySectionIsRefused) {
    Rig rig;
    QTemporaryDir dir;
    const QString path = writeFile(dir, QStringLiteral("empty.hlg"), "[HIGHLIGHTING]\nSomething=1\n");
    const auto area = rig.build(hlgJob(path));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_EQ(area.error().message, QStringLiteral("no polygon in %1").arg(path));
}

// ---- Corridor width -------------------------------------------------------------------

namespace {

// The corridor of a two-point leg is a quadrilateral with flat ends (frm_Main.pas:7624-7636 gives line2Poly a
// radius). Its width across the middle of the leg: the geodesic distance between the midpoints of the two
// long sides. The long side of a start corner is the edge to the NEARER end corner.
double widthAcrossTheMiddle(const std::vector<LonLat>& ring, LonLat from, LonLat to) {
    const cg::geo::DatumFactory datums{cg::geo::HashSeed{}};
    const auto wgs84 = datums.byCode(6326);
    std::vector<LonLat> start;
    std::vector<LonLat> end;
    for (const LonLat& corner : ring) {
        (wgs84->calcDist(corner, from) < wgs84->calcDist(corner, to) ? start : end).push_back(corner);
    }
    EXPECT_EQ(start.size(), 2u);
    EXPECT_EQ(end.size(), 2u);
    if (start.size() != 2 || end.size() != 2) {
        return 0;
    }
    const auto nearer = [&](LonLat s) {
        return wgs84->calcDist(s, end[0]) < wgs84->calcDist(s, end[1]) ? end[0] : end[1];
    };
    const auto middle = [](LonLat a, LonLat b) { return LonLat{(a.lon + b.lon) / 2, (a.lat + b.lat) / 2}; };
    return wgs84->calcDist(middle(start[0], nearer(start[0])), middle(start[1], nearer(start[1])));
}

struct Leg {
    const char* what;
    LonLat from, to;
};

} // namespace

TEST(JobArea, CorridorIsTheTotalWidthAcrossTheMiddleOfTheLeg) {
    // Meridian, equator-parallel and diagonal legs at 0, 45 and 60 degrees of latitude.
    const Leg legs[] = {
        {"meridian 0", {10, 0}, {10, 0.3}},      {"parallel 0", {10, -0.1}, {10.3, -0.1}},
        {"diagonal 0", {10, 0}, {10.2, 0.2}},    {"meridian 45", {10, 45}, {10, 45.3}},
        {"parallel 45", {10, 45}, {10.4, 45}},   {"diagonal 45", {10, 45}, {10.3, 45.2}},
        {"meridian 60", {10, 60}, {10, 60.3}},   {"parallel 60", {10, 60}, {10.6, 60}},
        {"diagonal 60", {10, 60}, {10.4, 60.2}},
    };
    constexpr double widthNm = 4.0;
    for (const Leg& leg : legs) {
        Rig rig;
        QTemporaryDir dir;
        const QString file = writeFile(dir, QStringLiteral("r.gpx"), gpx(route("r", {leg.from, leg.to})));
        const auto area = rig.build(routeJob(file, {}, widthNm));
        ASSERT_TRUE(area.has_value()) << leg.what;
        const auto ring = outerOf(*area);
        ASSERT_EQ(ring.size(), 4u) << leg.what;
        const double width = widthAcrossTheMiddle(ring, leg.from, leg.to);
        // TOTAL width: 4 nm = 7408 m (a radius of 4 nm would give 14816 m).
        EXPECT_NEAR(width, 7408.0, 74.08) << leg.what << " measured " << width;
        // The leg lies inside, one step in from each flat end (the ends themselves are on the border).
        const auto along = [&](double t) {
            return LonLat{leg.from.lon + t * (leg.to.lon - leg.from.lon),
                          leg.from.lat + t * (leg.to.lat - leg.from.lat)};
        };
        for (const double t : {0.01, 0.25, 0.5, 0.75, 0.99}) {
            EXPECT_TRUE(inside(ring, along(t))) << leg.what << " t=" << t;
        }
    }
}

// ---- Legs and parts -------------------------------------------------------------------

TEST(JobArea, ThreeLegRouteGivesOneSinglePolygonContainingEveryRoutePoint) {
    Rig rig;
    QTemporaryDir dir;
    const std::vector<LonLat> pts{{10, 45}, {10.3, 45.1}, {10.5, 45.4}, {10.9, 45.5}};
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), gpx(route("r", pts)));
    const auto area = rig.build(routeJob(file, {}, 2.0));
    ASSERT_TRUE(area.has_value());
    const auto ring = outerOf(*area); // dynamic_cast to a single polygon: one polygon, not a multi-polygon
    ASSERT_GE(ring.size(), 6u);
    EXPECT_TRUE(inside(ring, pts[1]));
    EXPECT_TRUE(inside(ring, pts[2]));
    EXPECT_TRUE(inside(ring, {10.001, 45.0003})); // just in from the first end
    EXPECT_TRUE(inside(ring, {10.899, 45.4997})); // just in from the last end
    EXPECT_FALSE(inside(ring, {10.3, 45.4}));     // between the legs, far from both
    EXPECT_TRUE(rig.warnings.isEmpty());
}

TEST(JobArea, TrackWithTwoSegmentsGivesATwoPartPolygonAndNoWarning) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(
        dir, QStringLiteral("t.gpx"),
        gpx("<trk><name>T</name>"
            "<trkseg><trkpt lat=\"45\" lon=\"10\"/><trkpt lat=\"45\" lon=\"10.2\"/></trkseg>"
            "<trkseg><trkpt lat=\"46\" lon=\"12\"/><trkpt lat=\"46\" lon=\"12.2\"/></trkseg></trk>"));
    const auto area = rig.build(routeJob(file));
    ASSERT_TRUE(area.has_value());
    const auto multi = std::dynamic_pointer_cast<const IGeometryLonLatMultiPolygon>(*area);
    ASSERT_TRUE(multi != nullptr);
    EXPECT_EQ(multi->count(), 2u);
    EXPECT_TRUE(rig.warnings.isEmpty());
    EXPECT_FALSE(cg::geo::isCrossingArea(**area)); // two parts far from 180: not a crossing area
    EXPECT_TRUE(cg::geo::isPartsArea(**area));     // but a new job's multi-part area: walked part by part
}

// ---- Route choice ---------------------------------------------------------------------

namespace {

QByteArray twoRoutesAndATrack() {
    return gpx(route("Альфа", {{10, 45}, {10.2, 45}}) + route("beta", {{20, 50}, {20.2, 50}}) +
               "<trk><name>trk</name><trkseg><trkpt lat=\"30\" lon=\"30\"/><trkpt lat=\"30\" "
               "lon=\"30.2\"/></trkseg></trk>");
}

double centreLon(const std::vector<LonLat>& ring) {
    double sum = 0;
    for (const LonLat& p : ring) {
        sum += p.lon;
    }
    return sum / static_cast<double>(ring.size());
}

} // namespace

TEST(JobArea, RouteNamePicksTheNamedRoute) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), twoRoutesAndATrack());
    const auto area = rig.build(routeJob(file, QStringLiteral("beta")));
    ASSERT_TRUE(area.has_value());
    EXPECT_NEAR(centreLon(outerOf(*area)), 20.1, 0.01);
    const auto track = rig.build(routeJob(file, QStringLiteral("trk")));
    ASSERT_TRUE(track.has_value());
    EXPECT_NEAR(centreLon(outerOf(*track)), 30.1, 0.01);
}

TEST(JobArea, RouteNameMatchesNonAsciiExactly) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), twoRoutesAndATrack());
    const auto exact = rig.build(routeJob(file, QStringLiteral("Альфа")));
    ASSERT_TRUE(exact.has_value());
    EXPECT_NEAR(centreLon(outerOf(*exact)), 10.1, 0.01);
}

TEST(JobArea, RouteNameIsCaseSensitive) {
    // Documented rule: an exact, case-sensitive match on the name.
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), twoRoutesAndATrack());
    for (const QString& wrong : {QStringLiteral("BETA"), QStringLiteral("альфа")}) {
        const auto area = rig.build(routeJob(file, wrong));
        ASSERT_FALSE(area.has_value()) << wrong.toStdString();
        EXPECT_EQ(area.error().exitCode, 3);
    }
}

TEST(JobArea, UnknownRouteNameListsTheNamesFound) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), twoRoutesAndATrack());
    const auto area = rig.build(routeJob(file, QStringLiteral("gamma")));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_EQ(area.error().message,
              QStringLiteral("no route named \"gamma\" in %1; found: Альфа, beta, trk").arg(file));
}

TEST(JobArea, WithoutANameTheFirstRouteIsTakenBeforeAnyTrack) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), twoRoutesAndATrack());
    const auto area = rig.build(routeJob(file));
    ASSERT_TRUE(area.has_value());
    EXPECT_NEAR(centreLon(outerOf(*area)), 10.1, 0.01);
}

TEST(JobArea, WithoutANameAFileWithOnlyTracksTakesTheFirstTrack) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(
        dir, QStringLiteral("t.gpx"),
        gpx("<trk><name>one</name><trkseg><trkpt lat=\"40\" lon=\"5\"/><trkpt lat=\"40\" lon=\"5.2\"/>"
            "</trkseg></trk><trk><name>two</name><trkseg><trkpt lat=\"41\" lon=\"6\"/>"
            "<trkpt lat=\"41\" lon=\"6.2\"/></trkseg></trk>"));
    const auto area = rig.build(routeJob(file));
    ASSERT_TRUE(area.has_value());
    EXPECT_NEAR(centreLon(outerOf(*area)), 5.1, 0.01);
}

// ---- Skipped points, and the other refusals -------------------------------------------

TEST(JobArea, SkippedPointsGiveExactlyOneWarningWithBothCounts) {
    Rig rig;
    QTemporaryDir dir;
    const QString file =
        writeFile(dir, QStringLiteral("r.gpx"),
                  gpx("<rte><name>r</name><rtept lat=\"45\" lon=\"10\"/><rtept lat=\"95\" lon=\"10\"/>"
                      "<rtept lat=\"x\" lon=\"10\"/><rtept lat=\"45\" lon=\"10.2\"/></rte>"
                      "<trk><name>t</name><trkseg><trkpt lat=\"1\" lon=\"1\"/></trkseg></trk>"));
    const auto area = rig.build(routeJob(file));
    ASSERT_TRUE(area.has_value());
    EXPECT_EQ(rig.warnings,
              (QStringList{QStringLiteral("%1: 2 point(s) with an invalid position (longitude beyond 180°, "
                                          "latitude beyond 90° or not a number) skipped, 1 "
                                          "part(s) with a single point dropped")
                               .arg(file)}));
}

TEST(JobArea, ADroppedSinglePointPartAloneGivesTheWarningWithZeroSkipped) {
    Rig rig;
    QTemporaryDir dir;
    const QString file =
        writeFile(dir, QStringLiteral("r.gpx"),
                  gpx(route("r", {{10, 45}, {10.2, 45}}) +
                      "<trk><name>t</name><trkseg><trkpt lat=\"1\" lon=\"1\"/></trkseg></trk>"));
    ASSERT_TRUE(rig.build(routeJob(file)).has_value());
    EXPECT_EQ(rig.warnings,
              (QStringList{QStringLiteral("%1: 0 point(s) with an invalid position (longitude beyond 180°, "
                                          "latitude beyond 90° or not a number) skipped, 1 "
                                          "part(s) with a single point dropped")
                               .arg(file)}));
}

TEST(JobArea, ACleanRouteGivesNoWarning) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(dir, QStringLiteral("r.gpx"), gpx(route("r", {{10, 45}, {10.2, 45}})));
    ASSERT_TRUE(rig.build(routeJob(file)).has_value());
    EXPECT_TRUE(rig.warnings.isEmpty());
}

TEST(JobArea, RouteFileThatIsMissingOrNotXmlOrWithoutRoutesIsRefused) {
    Rig rig;
    QTemporaryDir dir;
    const QString missing = dir.filePath(QStringLiteral("none.gpx"));
    const auto noFile = rig.build(routeJob(missing));
    ASSERT_FALSE(noFile.has_value());
    EXPECT_EQ(noFile.error().exitCode, 3);
    EXPECT_TRUE(noFile.error().message.startsWith(missing + QStringLiteral(": ")));

    const auto broken = rig.build(routeJob(writeFile(dir, QStringLiteral("b.gpx"), "<gpx><rte>")));
    ASSERT_FALSE(broken.has_value());
    EXPECT_EQ(broken.error().exitCode, 2); // a parse error is a usage error, not an area error

    const QString emptyFile = writeFile(dir, QStringLiteral("e.gpx"), gpx("<wpt lat=\"1\" lon=\"1\"/>"));
    const auto none = rig.build(routeJob(emptyFile));
    ASSERT_FALSE(none.has_value());
    EXPECT_EQ(none.error().exitCode, 3);
    EXPECT_EQ(none.error().message, QStringLiteral("no route or track in %1").arg(emptyFile));
}

TEST(JobArea, RouteWithFewerThanTwoPointsIsRefused) {
    // The reader drops a one-point part and an empty route, so no route is left in the file. The "fewer than
    // two points" refusal of buildArea cannot be reached from a file the reader accepts; it has no test.
    Rig rig;
    QTemporaryDir dir;
    for (const QByteArray& body : {route("r", {{10, 45}}), QByteArray("<rte><name>r</name></rte>")}) {
        const QString file = writeFile(dir, QStringLiteral("r.gpx"), gpx(body));
        const auto area = rig.build(routeJob(file));
        ASSERT_FALSE(area.has_value());
        EXPECT_EQ(area.error().exitCode, 3);
        EXPECT_EQ(area.error().message, QStringLiteral("no route or track in %1").arg(file));
    }
}

TEST(JobArea, RouteWiderThan180DegreesWithoutAStepOver180IsAnAreaOfItsOwn) {
    Rig rig;
    QTemporaryDir dir;
    const QString exact =
        writeFile(dir, QStringLiteral("a.gpx"), gpx(route("r", {{-90, 10}, {0, 10}, {90, 10}})));
    EXPECT_TRUE(rig.build(routeJob(exact)).has_value());
    // 100, 0, -85 spans 185 degrees but does not cross 180: taken as it is, with no marker.
    const QString wide =
        writeFile(dir, QStringLiteral("b.gpx"), gpx(route("r", {{100, 10}, {0, 10}, {-85, 10}})));
    const auto area = rig.build(routeJob(wide));
    ASSERT_TRUE(area.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**area));
    EXPECT_NEAR((*area)->bounds().left, -85, 0.1);
    EXPECT_NEAR((*area)->bounds().right, 100, 0.1);
    EXPECT_TRUE(rig.warnings.isEmpty());
}

// ---- Areas across the 180 degree meridian
// -----------------------------------------------------------------------

namespace {

using Tiles = std::set<std::pair<int, int>>;

// The tiles of an area at one zoom through the factory the downloads use; also checks count = walk.
Tiles tilesOf(Rig& rig, const std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>& area, quint8 zoom,
              qint64* counted = nullptr) {
    const cg::geo::TileIteratorFactory factory(std::make_shared<const cg::geo::GeometryProjectedFactory>());
    auto iterator = factory.makeTileIterator(rig.set->zoom(zoom), area);
    Tiles tiles;
    cg::geo::PointI tile;
    qint64 walked = 0;
    while (iterator->next(tile)) {
        EXPECT_TRUE(tiles.insert({tile.x(), tile.y()}).second) << "a tile twice";
        ++walked;
    }
    if (counted) {
        *counted = iterator->tilesTotal();
        EXPECT_EQ(*counted, walked) << "zoom " << static_cast<int>(zoom);
    }
    return tiles;
}

std::vector<cg::geo::LonLatRect>
partBounds(const std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>& area) {
    std::vector<cg::geo::LonLatRect> out;
    if (const auto multi = std::dynamic_pointer_cast<const IGeometryLonLatMultiPolygon>(area)) {
        for (std::size_t i = 0; i < multi->count(); ++i) {
            out.push_back(multi->item(i)->bounds());
        }
    }
    return out;
}

QString oneRouteFile(const QTemporaryDir& dir, const std::vector<LonLat>& pts) {
    return writeFile(dir, QStringLiteral("r.gpx"), gpx(route("r", pts)));
}

} // namespace

TEST(JobAreaAcross180, BboxWithWestAboveEastIsTwoPartsAndOneLineNamesTheWidth) {
    Rig rig;
    const auto area = rig.build(bboxJob(179, -18, -178, -17));
    ASSERT_TRUE(area.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    const auto parts = partBounds(*area);
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0], (cg::geo::LonLatRect{179, -17, 180, -18}));
    EXPECT_EQ(parts[1], (cg::geo::LonLatRect{-180, -17, -178, -18}));
    EXPECT_EQ(rig.warnings,
              (QStringList{QStringLiteral("bounding box: west is above east; the area goes across the 180° "
                                          "meridian and is 3° wide")}));
}

TEST(JobAreaAcross180, BboxCornersOn180AndMinus180MakeNoPartOfNoWidth) {
    struct Case {
        double w, e;
        cg::geo::LonLatRect box;
    };
    // 179 to -180 is the box 179..180; 180 to -179 is -180..-179: one rectangle each, no marker.
    for (const Case c : {Case{179, -180, {179, -17, 180, -18}}, Case{180, -179, {-180, -17, -179, -18}}}) {
        Rig rig;
        const auto area = rig.build(bboxJob(c.w, -18, c.e, -17));
        ASSERT_TRUE(area.has_value()) << c.w << " " << c.e;
        EXPECT_FALSE(cg::geo::isCrossingArea(**area));
        EXPECT_EQ((*area)->bounds(), c.box);
    }
}

TEST(JobAreaAcross180, BboxOver270DegreesAskIfWestAndEastAreSwapped) {
    Rig rig;
    const auto area = rig.build(bboxJob(24.9, 59.3, 24.5, 59.5));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_EQ(
        area.error().message,
        QStringLiteral("bounding box: west 24.9 is above east 24.5, which makes an area 359.6° wide across "
                       "the 180° meridian; are west and east swapped?"));
    Rig exact; // 270 is still allowed
    EXPECT_TRUE(exact.build(bboxJob(135, 0, -135, 10)).has_value());
}

TEST(JobAreaAcross180, CrossingBoxIsTheUnionOfItsTwoHalvesTileByTileAtEveryZoom) {
    struct Case {
        double w, e;
    };
    // The inner edge of a part on a tile border at z6 (-135, -90, -157.5).
    for (const Case c : {Case{160, -135}, Case{170, -90}, Case{160, -157.5}}) {
        Rig rig;
        const auto across = rig.build(bboxJob(c.w, -18, c.e, -17));
        const auto west = rig.build(bboxJob(c.w, -18, 180, -17));
        const auto east = rig.build(bboxJob(-180, -18, c.e, -17));
        ASSERT_TRUE(across.has_value() && west.has_value() && east.has_value());
        for (quint8 zoom = 0; zoom <= 10; ++zoom) {
            qint64 counted = 0;
            const Tiles got = tilesOf(rig, *across, zoom, &counted);
            Tiles expected = tilesOf(rig, *west, zoom);
            expected.merge(Tiles(tilesOf(rig, *east, zoom)));
            EXPECT_EQ(got, expected) << c.w << " " << c.e << " zoom " << static_cast<int>(zoom);
            EXPECT_EQ(counted, static_cast<qint64>(expected.size()));
        }
    }
}

TEST(JobAreaAcross180, APartBelowOnePixelStillGivesItsTileAtEveryZoom) {
    // 179.999999 to 180 is a thousandth of a pixel wide at zoom 10. A half-run alone drops it (the projected
    // rectangle is empty); in the crossing area it takes the tile it lies in, the last column of the world.
    Rig rig;
    const auto across = rig.build(bboxJob(179.999999, -18, -170, -17));
    const auto east = rig.build(bboxJob(-180, -18, -170, -17));
    ASSERT_TRUE(across.has_value() && east.has_value());
    for (quint8 zoom = 1; zoom <= 10; ++zoom) {
        qint64 counted = 0;
        const Tiles got = tilesOf(rig, *across, zoom, &counted);
        const Tiles eastOnly = tilesOf(rig, *east, zoom);
        const int last = (1 << zoom) - 1;
        Tiles extra;
        std::ranges::set_difference(got, eastOnly, std::inserter(extra, extra.end()));
        ASSERT_FALSE(extra.empty()) << static_cast<int>(zoom);
        for (const auto& tile : extra) {
            EXPECT_EQ(tile.first, last) << static_cast<int>(zoom);
        }
        EXPECT_TRUE(std::ranges::includes(got, eastOnly));
        EXPECT_EQ(counted, static_cast<qint64>(got.size()));
    }
}

TEST(JobAreaAcross180, RouteWithAStepOver180GoesTheShortWayAndTheCorridorIsNotCutAtTheSeam) {
    Rig rig;
    QTemporaryDir dir;
    const auto area = rig.build(routeJob(oneRouteFile(dir, {{179, -18}, {-179, -17}}), {}, 6.0));
    ASSERT_TRUE(area.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    const auto parts = partBounds(*area);
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0].right, 180.0);
    EXPECT_EQ(parts[1].left, -180.0);
    EXPECT_LT(parts[0].left, 179.0);
    EXPECT_GT(parts[1].right, -179.0);
    // A tile of every zoom in both halves; nothing on the long way round.
    for (quint8 zoom : {0, 3, 8}) {
        const Tiles tiles = tilesOf(rig, *area, zoom);
        ASSERT_FALSE(tiles.empty());
        if (zoom == 8) {
            EXPECT_LT(tiles.size(), 40u);
        }
    }
}

TEST(JobAreaAcross180, CorridorNearTheSeamWithoutAStepIsNotCutAt180) {
    Rig rig;
    QTemporaryDir dir;
    // 179.95 along the meridian, 20 nm wide: the corridor reaches over 180.
    const auto area = rig.build(routeJob(oneRouteFile(dir, {{179.95, -18}, {179.95, -17}}), {}, 20.0));
    ASSERT_TRUE(area.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    const auto parts = partBounds(*area);
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0].right, 180.0);
    EXPECT_EQ(parts[1].left, -180.0);
    EXPECT_GT(parts[1].right, -180.0);
    // And the other side, -179.95.
    Rig other;
    const auto west = other.build(routeJob(oneRouteFile(dir, {{-179.95, -18}, {-179.95, -17}}), {}, 20.0));
    ASSERT_TRUE(west.has_value());
    EXPECT_EQ(partBounds(*west).size(), 2u);
}

TEST(JobAreaAcross180, ARouteAwayFromTheSeamKeepsTheLegacyPolygonAsItWas) {
    Rig rig;
    QTemporaryDir dir;
    const auto area = rig.build(routeJob(oneRouteFile(dir, {{10, 45}, {10.3, 45.1}, {10.5, 45.4}}), {}, 2.0));
    ASSERT_TRUE(area.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**area));
    EXPECT_FALSE(cg::geo::isPartsArea(**area)); // one polygon: the legacy walk
    EXPECT_EQ(outerOf(*area).size(), 6u);       // the ported corridor ring, not cut
}

TEST(JobAreaAcross180, AStepOfExactly180KeepsItsMeaningAndTheSameMeridianIsAZeroStep) {
    Rig rig;
    QTemporaryDir dir;
    // 90 to -90 is a step of 180: through 0, as before.
    const auto through = rig.build(routeJob(oneRouteFile(dir, {{90, 10}, {-90, 10}}), {}, 4.0));
    ASSERT_TRUE(through.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**through));
    EXPECT_NEAR((*through)->bounds().left, -90, 0.1);
    EXPECT_NEAR((*through)->bounds().right, 90, 0.1);
    // 0, 180, -180, -170: the step 180 to -180 is zero; the route goes on east of 180 to -170.
    Rig same;
    const auto onward =
        same.build(routeJob(oneRouteFile(dir, {{0, 10}, {180, 10}, {-180, 10}, {-170, 10}}), {}, 4.0));
    ASSERT_TRUE(onward.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**onward));
    const auto parts = partBounds(*onward);
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_NEAR(parts[0].left, 0, 0.1);
    EXPECT_NEAR(parts[1].right, -170, 0.1);
}

TEST(JobAreaAcross180, TrackWithSegmentsOnBothSidesIsOneAreaOfAllItsParts) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = writeFile(
        dir, QStringLiteral("t.gpx"),
        gpx("<trk><name>T</name>"
            "<trkseg><trkpt lat=\"-18\" lon=\"179\"/><trkpt lat=\"-18\" lon=\"180\"/></trkseg>"
            "<trkseg><trkpt lat=\"-18\" lon=\"-180\"/><trkpt lat=\"-18\" lon=\"-179\"/></trkseg></trk>"));
    const auto area = rig.build(routeJob(file, {}, 4.0));
    ASSERT_TRUE(area.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    EXPECT_TRUE(rig.warnings.isEmpty());
    const auto parts = partBounds(*area);
    ASSERT_GE(parts.size(), 2u);
    EXPECT_LT((*area)->bounds().left, -179.9);
    EXPECT_GT((*area)->bounds().right, 179.9);
}

TEST(JobAreaAcross180, ARouteAroundTheWholeWorldIsRefusedWithItsOwnText) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = oneRouteFile(dir, {{0, 10}, {170, 10}, {-100, 10}, {-10.5, 10}});
    const auto area = rig.build(routeJob(file, {}, 600.0));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_TRUE(area.error().message.contains(QStringLiteral("reaches round the whole world")))
        << qPrintable(area.error().message);
}

TEST(JobAreaAcross180, ACrossingCorridorIsTheSameTilesAsTheSameShapeMovedBy90Degrees) {
    // The oracle: Mercator is linear in longitude, so moving the route by -90 degrees moves every tile column
    // by -2^z/4. A zigzag over the seam three times makes the ring cross it more than once.
    const std::vector<LonLat> zigzag{{179.9, -18}, {-179.9, -17.9}, {179.9, -17.8}, {-179.9, -17.7}};
    std::vector<LonLat> moved = zigzag;
    for (LonLat& p : moved) {
        p.lon -= 90;
        if (p.lon < -180) {
            p.lon += 360;
        }
    }
    QTemporaryDir dir;
    for (const double widthNm : {4.0, 12.0}) {
        Rig crossing;
        Rig plain;
        const auto across = crossing.build(routeJob(oneRouteFile(dir, zigzag), {}, widthNm));
        const auto away = plain.build(routeJob(oneRouteFile(dir, moved), {}, widthNm));
        ASSERT_TRUE(across.has_value() && away.has_value());
        EXPECT_TRUE(cg::geo::isCrossingArea(**across));
        EXPECT_FALSE(cg::geo::isCrossingArea(**away));
        for (const quint8 zoom : {2, 4, 7, 10}) {
            const int columns = 1 << zoom;
            Tiles shifted;
            for (const auto& [x, y] : tilesOf(crossing, *across, zoom)) {
                shifted.insert({((x - columns / 4) % columns + columns) % columns, y});
            }
            EXPECT_EQ(shifted, tilesOf(plain, *away, zoom))
                << "width " << widthNm << " zoom " << static_cast<int>(zoom);
        }
    }
}

namespace {

QString hlgOf(const QTemporaryDir& dir, const Pts& outer, const GeometryLonLatFactory& f) {
    return writeHlg(dir, QStringLiteral("HIGHLIGHTING"), outer, f);
}

} // namespace

TEST(JobAreaAcross180, HlgRingBeyond180IsWrappedAndOneWarningNamesIt) {
    Rig rig;
    QTemporaryDir dir;
    // 179..181: cut at 180; 181..183: all beyond, the east side only.
    const QString file = hlgOf(dir, {{179, -18}, {181, -18}, {181, -17}, {179, -17}}, rig.factory);
    const auto area = rig.build(hlgJob(file));
    ASSERT_TRUE(area.has_value());
    EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    const auto parts = partBounds(*area);
    ASSERT_EQ(parts.size(), 2u);
    EXPECT_EQ(parts[0], (cg::geo::LonLatRect{179, -17, 180, -18}));
    EXPECT_NEAR(parts[1].left, -180, 1e-9);
    EXPECT_NEAR(parts[1].right, -179, 1e-9);
    ASSERT_EQ(rig.warnings.size(), 1);
    EXPECT_TRUE(rig.warnings[0].contains(QStringLiteral("beyond 180°")));

    Rig beyond;
    const QString all = hlgOf(dir, {{181, -18}, {183, -18}, {183, -17}, {181, -17}}, beyond.factory);
    const auto east = beyond.build(hlgJob(all));
    ASSERT_TRUE(east.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**east));
    EXPECT_NEAR((*east)->bounds().left, -179, 1e-9);
    EXPECT_NEAR((*east)->bounds().right, -177, 1e-9);
    EXPECT_EQ(beyond.warnings.size(), 1);
}

TEST(JobAreaAcross180, HlgTwoRingsWithinTheRangeAreLeftAlone) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = hlgOf(dir, {{-180, -18}, {-179, -18}, {-179, -17}, {-180, -17}}, rig.factory);
    const auto area = rig.build(hlgJob(file));
    ASSERT_TRUE(area.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**area));
    EXPECT_TRUE(rig.warnings.isEmpty());
}

TEST(JobAreaAcross180, HlgRingWithAHoleOverTheSeamIsTheSameTilesAsTheShapeMovedBy90Degrees) {
    // The hole is given in the frame of the ring (178..182) and in the frame of the world (-182..-178): both
    // read as the same hole. The oracle is the same shape moved by -90 degrees, a ring that crosses nothing.
    const auto write = [](const QTemporaryDir& dir, const Pts& outer, const Pts& hole, const QString& name) {
        GeometryLonLatFactory factory;
        auto builder = factory.makePolygonBuilder();
        builder.addOuter(std::make_shared<const Pts>(outer));
        builder.addHole(std::make_shared<const Pts>(hole));
        auto root = cg::core::ConfigProviderIni::wrap(std::make_shared<cg::core::IniFile>());
        auto writer = root->orCreateSubItem(QStringLiteral("HIGHLIGHTING"));
        cg::geo::writePolygon(*writer, std::dynamic_pointer_cast<const cg::geo::IGeometryLonLatPolygon>(
                                           builder.makeStaticAndClear()));
        const QString path = dir.filePath(name);
        EXPECT_TRUE(root->file().saveAs(path).has_value());
        return path;
    };
    QTemporaryDir dir;
    const Pts moved{{80, -10}, {100, -10}, {100, -30}, {80, -30}};
    const Pts movedHole{{88, -18}, {92, -18}, {92, -22}, {88, -22}};
    Rig plain;
    const auto away = plain.build(hlgJob(write(dir, moved, movedHole, QStringLiteral("away.hlg"))));
    ASSERT_TRUE(away.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**away));

    for (const double holeShift : {0.0, -360.0}) {
        SCOPED_TRACE(holeShift);
        Rig rig;
        Pts hole = movedHole;
        for (LonLat& p : hole) {
            p.lon += 90 + holeShift;
        }
        Pts outer = moved;
        for (LonLat& p : outer) {
            p.lon += 90;
        }
        const auto across = rig.build(hlgJob(write(dir, outer, hole, QStringLiteral("across.hlg"))));
        ASSERT_TRUE(across.has_value());
        EXPECT_TRUE(cg::geo::isCrossingArea(**across));
        for (const quint8 zoom : {3, 5, 7}) {
            const int columns = 1 << zoom;
            Tiles shifted;
            for (const auto& [x, y] : tilesOf(rig, *across, zoom)) {
                shifted.insert({((x - columns / 4) % columns + columns) % columns, y});
            }
            EXPECT_EQ(shifted, tilesOf(plain, *away, zoom)) << static_cast<int>(zoom);
        }
    }
}

TEST(JobAreaAcross180, AGpxPointBeyond180IsDroppedWithAWarningThatNamesTheLongitude) {
    Rig rig;
    QTemporaryDir dir;
    const QString file = oneRouteFile(dir, {{179, -18}, {179.5, -18}, {181, -18}});
    const auto area = rig.build(routeJob(file));
    ASSERT_TRUE(area.has_value());
    ASSERT_EQ(rig.warnings.size(), 1);
    EXPECT_TRUE(rig.warnings[0].contains(QStringLiteral("longitude beyond 180°")));
    EXPECT_TRUE(rig.warnings[0].contains(QStringLiteral("1 point(s)")));
}

namespace {

std::vector<LonLat> movedBy90(std::vector<LonLat> points) {
    for (LonLat& p : points) {
        p.lon -= 90;
        if (p.lon < -180) {
            p.lon += 360;
        }
    }
    return points;
}

// The tiles of a crossing area, moved by 90 degrees of longitude, are those of the same shape away from the
// seam.
void expectSameTilesAsMovedBy90(Rig& crossing, Rig& plain,
                                const std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>& across,
                                const std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>& away,
                                const std::vector<quint8>& zooms, const std::string& what) {
    for (const quint8 zoom : zooms) {
        const int columns = 1 << zoom;
        Tiles shifted;
        for (const auto& [x, y] : tilesOf(crossing, across, zoom)) {
            shifted.insert({((x - columns / 4) % columns + columns) % columns, y});
        }
        const Tiles expected = tilesOf(plain, away, zoom);
        Tiles extra;
        Tiles missing;
        std::ranges::set_difference(shifted, expected, std::inserter(extra, extra.end()));
        std::ranges::set_difference(expected, shifted, std::inserter(missing, missing.end()));
        EXPECT_TRUE(extra.empty() && missing.empty())
            << what << " zoom " << static_cast<int>(zoom) << ": " << extra.size() << " extra, "
            << missing.size() << " missing, of " << expected.size();
    }
}

void expectRouteMatchesMovedBy90(const std::vector<LonLat>& route, double widthNm, quint8 corridorZoom,
                                 const std::vector<quint8>& zooms) {
    QTemporaryDir dir;
    Rig crossing;
    Rig plain;
    crossing.corridorZoom = plain.corridorZoom = corridorZoom;
    const auto across = crossing.build(routeJob(oneRouteFile(dir, route), {}, widthNm));
    const auto away = plain.build(routeJob(oneRouteFile(dir, movedBy90(route)), {}, widthNm));
    ASSERT_TRUE(across.has_value() && away.has_value());
    ASSERT_TRUE(cg::geo::isCrossingArea(**across));
    expectSameTilesAsMovedBy90(crossing, plain, *across, *away, zooms,
                               "route width " + std::to_string(widthNm));
}

QString writeHlgWithHole(const QTemporaryDir& dir, const Pts& outer, const Pts& hole, const QString& name) {
    GeometryLonLatFactory factory;
    auto builder = factory.makePolygonBuilder();
    builder.addOuter(std::make_shared<const Pts>(outer));
    builder.addHole(std::make_shared<const Pts>(hole));
    auto root = cg::core::ConfigProviderIni::wrap(std::make_shared<cg::core::IniFile>());
    auto writer = root->orCreateSubItem(QStringLiteral("HIGHLIGHTING"));
    cg::geo::writePolygon(*writer, std::dynamic_pointer_cast<const cg::geo::IGeometryLonLatPolygon>(
                                       builder.makeStaticAndClear()));
    const QString path = dir.filePath(name);
    EXPECT_TRUE(root->file().saveAs(path).has_value());
    return path;
}

// A contour that is wholly west of -180 after the move gets its turn back.
Pts movedContour(Pts ring) {
    for (LonLat& p : ring) {
        p.lon -= 90;
    }
    const double middle =
        (std::ranges::min(ring, {}, &LonLat::lon).lon + std::ranges::max(ring, {}, &LonLat::lon).lon) / 2;
    if (middle < -180) {
        for (LonLat& p : ring) {
            p.lon += 360;
        }
    }
    return ring;
}

void expectHlgMatchesMovedBy90(const Pts& outer, const Pts& hole, const std::vector<quint8>& zooms,
                               const std::string& what) {
    QTemporaryDir dir;
    Rig crossing;
    Rig plain;
    const auto across = crossing.build(hlgJob(writeHlgWithHole(dir, outer, hole, QStringLiteral("a.hlg"))));
    const auto away = plain.build(
        hlgJob(writeHlgWithHole(dir, movedContour(outer), movedContour(hole), QStringLiteral("b.hlg"))));
    ASSERT_TRUE(across.has_value() && away.has_value());
    expectSameTilesAsMovedBy90(crossing, plain, *across, *away, zooms, what);
}

} // namespace

// A ring that crosses itself: the cut has more crossings than the simple pairing of a path end with a path
// start can join.
TEST(JobAreaAcross180, ASelfCrossingCorridorIsTheSameTilesAsTheShapeMovedBy90Degrees) {
    expectRouteMatchesMovedBy90({{179.980542, -17.708121},
                                 {179.998996, -18.255957},
                                 {179.660789, -17.909624},
                                 {-179.80956, -18.150831}},
                                0.911186, 13, {10, 12, 13});
}

TEST(JobAreaAcross180, AHoleThatStraddlesTheSeamBelongsToThePartThatHoldsIt) {
    const Pts outer{{190, 0}, {170, 0}, {170, 10}, {185, 10}, {185, 20}, {170, 20}, {170, 30}, {190, 30}};
    const Pts hole{{174, 22}, {184, 22}, {184, 28}, {174, 28}};
    expectHlgMatchesMovedBy90(outer, hole, {9}, "hole");
    // the mirror image of the same shape, round the seam
    const auto mirror = [](Pts ring) {
        for (LonLat& p : ring) {
            p.lon = 360 - p.lon;
        }
        return ring;
    };
    expectHlgMatchesMovedBy90(mirror(outer), mirror(hole), {9}, "mirrored hole");
}

TEST(JobAreaAcross180, AHoleBeyond180InAnOuterRingWithinTheRangeIsMovedIntoItsFrame) {
    // The ring lies in -180..-170 and its hole is written as 182..188 (the same place, 360 further east).
    const Pts outer{{-180, -20}, {-170, -20}, {-170, -10}, {-180, -10}};
    const Pts hole{{182, -17}, {188, -17}, {188, -13}, {182, -13}};
    expectHlgMatchesMovedBy90(outer, hole, {9}, "hole beyond");
}

TEST(JobAreaAcross180, ANewAreaThatHoldsPartsOnBothSidesOfTheSeamIsMarkedHoweverItWasBuilt) {
    // (a) two .hlg rings, one of them past 180
    {
        Rig rig;
        QTemporaryDir dir;
        QString text = QStringLiteral("[HIGHLIGHTING]\n");
        const std::vector<std::pair<double, double>> points{{160, 10}, {180, 10},      {180, 0},
                                                            {160, 0},  {-1000, -1000}, {180, 10},
                                                            {225, 10}, {225, 0},       {180, 0}};
        int index = 0;
        for (const auto& [lon, lat] : points) {
            if (lon == -1000) {
                text += QStringLiteral("PointLon_%1=NAN\nPointLat_%1=NAN\n").arg(index++);
            } else {
                text += QStringLiteral("PointLon_%1=%2\nPointLat_%1=%3\n").arg(index++).arg(lon).arg(lat);
            }
        }
        const auto area = rig.build(hlgJob(writeFile(dir, QStringLiteral("two.hlg"), text.toUtf8())));
        ASSERT_TRUE(area.has_value());
        EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    }
    // (b) two track segments, each away from 180, one on each side
    {
        Rig rig;
        QTemporaryDir dir;
        const QString file = writeFile(
            dir, QStringLiteral("t.gpx"),
            gpx("<trk><name>T</name>"
                "<trkseg><trkpt lat=\"-18\" lon=\"178\"/><trkpt lat=\"-18\" lon=\"179.7\"/></trkseg>"
                "<trkseg><trkpt lat=\"-18\" lon=\"-179.7\"/><trkpt lat=\"-18\" "
                "lon=\"-178\"/></trkseg></trk>"));
        const auto area = rig.build(routeJob(file, {}, 1.0));
        ASSERT_TRUE(area.has_value());
        EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    }
    // a .hlg wholly inside +-180 stays what it was
    {
        Rig rig;
        QTemporaryDir dir;
        const QString file = writeFile(
            dir, QStringLiteral("in.hlg"),
            "[HIGHLIGHTING]\nPointLon_0=160\nPointLat_0=10\nPointLon_1=180\nPointLat_1=10\n"
            "PointLon_2=180\nPointLat_2=0\nPointLon_3=160\nPointLat_3=0\nPointLon_4=NAN\nPointLat_4=NAN\n"
            "PointLon_5=-180\nPointLat_5=10\nPointLon_6=-135\nPointLat_6=10\nPointLon_7=-135\n"
            "PointLat_7=0\nPointLon_8=-180\nPointLat_8=0\n");
        const auto area = rig.build(hlgJob(file));
        ASSERT_TRUE(area.has_value());
        EXPECT_FALSE(cg::geo::isCrossingArea(**area));
    }
}

// ---- .hlg edges longer than 180 degrees
// ----------------------------------------------------------------------------

namespace {

std::expected<std::shared_ptr<const cg::geo::IGeometryLonLatPolygon>, cg::app::CliError>
buildHlg(Rig& rig, const QTemporaryDir& dir, const Pts& outer) {
    return rig.build(hlgJob(writeHlg(dir, QStringLiteral("HIGHLIGHTING"), outer, rig.factory)));
}

} // namespace

TEST(JobAreaAcross180, HlgEdgeLongerThan180DegreesIsRefusedWithBothRemedies) {
    QTemporaryDir dir;
    struct Case {
        const char* what;
        Pts ring;
    };
    const Case cases[] = {
        {"179 to -179", {{179, -18}, {-179, -18}, {-179, -17}, {179, -17}}},
        {"-170 to 170, a wide ring with one long edge", {{-170, -18}, {170, -18}, {170, -17}, {-170, -17}}},
        // the closing edge (from the last point back to the first) is long, the others are short
        {"closing edge", {{170, 0}, {175, 10}, {-175, 10}, {-170, 0}}},
        {"the wrapped reading has width: 179,180,-180,-179,-179,-180,180,179",
         {{179, 0}, {180, 0}, {-180, 0}, {-179, 0}, {-179, 1}, {-180, 1}, {180, 1}, {179, 1}}},
        {"-180 to 180 but a width elsewhere", {{-180, 0}, {180, 0}, {170, 10}}},
    };
    for (const Case& c : cases) {
        Rig rig;
        const auto area = buildHlg(rig, dir, c.ring);
        ASSERT_FALSE(area.has_value()) << c.what;
        EXPECT_EQ(area.error().exitCode, 3) << c.what;
        EXPECT_TRUE(area.error().message.contains(QStringLiteral("an edge longer than 180° of longitude")))
            << c.what << ": " << qPrintable(area.error().message);
        EXPECT_TRUE(area.error().message.contains(QStringLiteral("a vertex in the middle")));
        EXPECT_TRUE(area.error().message.contains(QStringLiteral("past 180 (179 and 181)")));
    }
}

TEST(JobAreaAcross180, HlgRefusesALongEdgeOfAHoleToo) {
    QTemporaryDir dir;
    Rig rig;
    const QString file = writeHlgWithHole(dir, {{-100, -20}, {100, -20}, {100, 20}, {-100, 20}},
                                          {{-90, -5}, {90, -5}, {90, 5}, {-90, 5}}, QStringLiteral("h.hlg"));
    // the outer ring has edges of 200 degrees, so it is refused first; give it a middle vertex per side
    const auto outerFirst = rig.build(hlgJob(file));
    ASSERT_FALSE(outerFirst.has_value());
    Rig rig2;
    const QString holeOnly =
        writeHlgWithHole(dir, {{-100, -20}, {0, -20}, {100, -20}, {100, 20}, {0, 20}, {-100, 20}},
                         {{-179, -5}, {179, -5}, {179, 5}, {-179, 5}}, QStringLiteral("h2.hlg"));
    const auto area = rig2.build(hlgJob(holeOnly));
    ASSERT_FALSE(area.has_value());
    EXPECT_EQ(area.error().exitCode, 3);
    EXPECT_TRUE(area.error().message.contains(QStringLiteral("an edge longer than 180°")));
}

TEST(JobAreaAcross180, HlgWholeWidthRingStaysAsItWasAlsoWithinTheTolerance) {
    QTemporaryDir dir;
    for (const double edge : {180.0, 179.9999999}) {
        SCOPED_TRACE(edge);
        Rig rig;
        const auto area = buildHlg(rig, dir, {{-edge, -85}, {edge, -85}, {edge, 85}, {-edge, 85}});
        ASSERT_TRUE(area.has_value()) << qPrintable(area.error().message);
        EXPECT_FALSE(cg::geo::isCrossingArea(**area));
        EXPECT_NEAR((*area)->bounds().left, -edge, 1e-9);
        EXPECT_NEAR((*area)->bounds().right, edge, 1e-9);
        EXPECT_TRUE(rig.warnings.isEmpty());
    }
    // 1e-4 off is not the seam: the edge is just a long one
    Rig off;
    EXPECT_FALSE(
        buildHlg(off, dir, {{-179.9999, -85}, {179.9999, -85}, {179.9999, 85}, {-179.9999, 85}}).has_value());
}

// A ring that goes round the world has an edge longer than 180 degrees, so it gets the text of the long edge;
// there is no separate text for the turn.
TEST(JobAreaAcross180, HlgRingsThatGoRoundTheWorldGetTheTextOfTheLongEdge) {
    QTemporaryDir dir;
    const std::vector<Pts> rings{{{-100, 0}, {0, 1}, {100, 0}},
                                 {{-180, 85}, {0, 85}, {180, 85}, {180, -85}, {-180, -85}},
                                 {{0, 10}, {120, 10}, {-120, 10}},
                                 {{-180, 0}, {180, 0}, {0, 10}}};
    for (const Pts& ring : rings) {
        Rig rig;
        const auto area = buildHlg(rig, dir, ring);
        ASSERT_FALSE(area.has_value());
        EXPECT_EQ(area.error().exitCode, 3);
        EXPECT_TRUE(area.error().message.contains(QStringLiteral("an edge longer than 180° of longitude")))
            << qPrintable(area.error().message);
        EXPECT_FALSE(area.error().message.contains(QStringLiteral("round the world. ")) &&
                     area.error().message.contains(QStringLiteral("turns by")));
    }
    // the world rectangle with a vertex on one long edge only: the text names the edge that still needs one
    Rig rig;
    const auto area = buildHlg(rig, dir, rings[1]);
    EXPECT_TRUE(area.error().message.contains(QStringLiteral("every edge from -180 to 180, this one too")))
        << qPrintable(area.error().message);
}

TEST(JobAreaAcross180, HlgVerticesUpTo360AreWrappedAndEdgesWithMiddleVerticesPass) {
    QTemporaryDir dir;
    Rig a;
    const auto atTheLimit = buildHlg(a, dir, {{359, -18}, {360, -18}, {360, -17}, {359, -17}});
    ASSERT_TRUE(atTheLimit.has_value()) << qPrintable(atTheLimit.error().message);
    EXPECT_NEAR((*atTheLimit)->bounds().left, -1, 1e-9);
    EXPECT_NEAR((*atTheLimit)->bounds().right, 0, 1e-9);
    // the same wide ring as in the refusal, with a vertex in the middle of each long edge
    Rig b;
    const auto wide =
        buildHlg(b, dir, {{-170, -18}, {0, -18}, {170, -18}, {170, -17}, {0, -17}, {-170, -17}});
    ASSERT_TRUE(wide.has_value()) << qPrintable(wide.error().message);
    EXPECT_NEAR((*wide)->bounds().left, -170, 1e-9);
    EXPECT_NEAR((*wide)->bounds().right, 170, 1e-9);
    EXPECT_FALSE(cg::geo::isCrossingArea(**wide));
}

// ---- The mark of an area across 180
// ---------------------------------------------------------------------------------

namespace {

QString hlgText(const std::vector<Pts>& rings) {
    QString text = QStringLiteral("[HIGHLIGHTING]\n");
    int index = 0;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        if (r > 0) {
            text += QStringLiteral("PointLon_%1=NAN\nPointLat_%1=NAN\n").arg(index++);
        }
        for (const LonLat& p : rings[r]) {
            text += QStringLiteral("PointLon_%1=%2\nPointLat_%1=%3\n").arg(index++).arg(p.lon).arg(p.lat);
        }
    }
    return text;
}

QByteArray twoSegments(const std::vector<LonLat>& first, const std::vector<LonLat>& second) {
    const auto segment = [](const std::vector<LonLat>& points) {
        QByteArray out = "<trkseg>";
        for (const LonLat& p : points) {
            out += "<trkpt lat=\"" + QByteArray::number(p.lat, 'f', 6) + "\" lon=\"" +
                   QByteArray::number(p.lon, 'f', 6) + "\"/>";
        }
        return out + "</trkseg>";
    };
    return gpx("<trk><name>T</name>" + segment(first) + segment(second) + "</trk>");
}

} // namespace

// The parts together reach every longitude, so the arc rule cannot say; a ring that was cut at 180 does.
TEST(JobAreaAcross180, AnAreaWithACutRingIsMarkedAlsoWhenItsPartsReachEveryLongitude) {
    QTemporaryDir dir;
    {
        Rig rig;
        const auto area = rig.build(
            hlgJob(writeFile(dir, QStringLiteral("all.hlg"),
                             hlgText({{{160, 30}, {225, 30}, {225, -10}, {160, -10}},
                                      {{-170, -40}, {0, -40}, {170, -40}, {170, -50}, {0, -50}, {-170, -50}}})
                                 .toUtf8())));
        ASSERT_TRUE(area.has_value()) << qPrintable(area.error().message);
        EXPECT_TRUE(cg::geo::isCrossingArea(**area));
        for (const quint8 zoom : {4, 6}) {
            qint64 counted = 0;
            (void)tilesOf(rig, *area, zoom, &counted); // count = walk, checked inside
        }
    }
    {
        Rig rig;
        const auto area = rig.build(
            routeJob(writeFile(dir, QStringLiteral("t.gpx"),
                               twoSegments({{179, -18}, {-179, -17}}, {{-179.5, 20}, {0, 20}, {179.5, 20}})),
                     {}, 4.0));
        ASSERT_TRUE(area.has_value()) << qPrintable(area.error().message);
        EXPECT_TRUE(cg::geo::isCrossingArea(**area));
    }
}

// Routes that only come near 180 from two sides, or lie on opposite sides of the world, are not one area
// across it.
TEST(JobAreaAcross180, SegmentsThatSpanNoMoreThan180DegreesAreNotMarked) {
    QTemporaryDir dir;
    struct Case {
        std::vector<LonLat> first, second;
        double nm;
    };
    const Case cases[] = {{{{-90, 10}, {-90, 11}}, {{90, 10}, {90, 11}}, 1.0},
                          {{{-90, 10}, {-90, 11}}, {{90, 10}, {90, 11}}, 7.7},
                          {{{-90, 60}, {-90, 61}}, {{90, 10}, {90, 11}}, 20.0}};
    for (const Case& c : cases) {
        Rig rig;
        const auto area = rig.build(
            routeJob(writeFile(dir, QStringLiteral("o.gpx"), twoSegments(c.first, c.second)), {}, c.nm));
        ASSERT_TRUE(area.has_value()) << qPrintable(area.error().message);
        EXPECT_FALSE(cg::geo::isCrossingArea(**area)) << c.nm;
    }
}

TEST(JobAreaAcross180, TheWarningForAHoleBeyond180SaysItIsTheHole) {
    QTemporaryDir dir;
    Rig rig;
    const auto area = rig.build(
        hlgJob(writeHlgWithHole(dir, {{-180, -20}, {-170, -20}, {-170, -10}, {-180, -10}},
                                {{182, -17}, {188, -17}, {188, -13}, {182, -13}}, QStringLiteral("h.hlg"))));
    ASSERT_TRUE(area.has_value());
    ASSERT_EQ(rig.warnings.size(), 1);
    EXPECT_TRUE(rig.warnings[0].contains(QStringLiteral("a hole of a ring has longitudes beyond 180°")));
}

// -90.1 and 89.9 are 179.99... apart both ways round, up to rounding: not one area across the seam.
TEST(JobAreaAcross180, SegmentsAtMinus90Point1And89Point9AreNotMarkedByRounding) {
    QTemporaryDir dir;
    Rig rig;
    const auto area =
        rig.build(routeJob(writeFile(dir, QStringLiteral("o.gpx"),
                                     twoSegments({{-90.1, 10}, {-90.1, 11}}, {{89.9, 10}, {89.9, 11}})),
                           {}, 2.0));
    ASSERT_TRUE(area.has_value());
    EXPECT_FALSE(cg::geo::isCrossingArea(**area));
}
