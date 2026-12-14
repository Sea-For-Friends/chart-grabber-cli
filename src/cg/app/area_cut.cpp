// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Chart Grabber contributors. Derived from SAS.Planet, Copyright (C) 2007-Present,
// SAS.Planet development team; modified.

// New code (no legacy unit). See area_cut.h.
#include "cg/app/area_cut.h"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace cg::app {

namespace {

struct Pt {
    double x = 0;   // pixels, unwrapped
    double y = 0;   // pixels
    double lon = 0; // degrees, unwrapped
    double lat = 0;
    bool cut = false; // made on a cut line: lon and lat come from x and y
};

struct Frame {
    const geo::IProjection& projection;
    double world; // pixels of the whole width

    [[nodiscard]] double xOf(double lon) const { return (lon + 180.0) / 360.0 * world; }
    [[nodiscard]] double yOf(double lat) const {
        return projection.lonLat2PixelPosFloat(geo::LonLat{0.0, lat}).y();
    }
    [[nodiscard]] double latOf(double y) const {
        return projection.pixelPosFloat2LonLat(geo::DoublePoint{0.0, y}).lat;
    }
};

bool onKeptSide(const Pt& p, double line, bool keepLeft) {
    return keepLeft ? p.x <= line : p.x >= line;
}

Pt crossing(const Frame& frame, const Pt& a, const Pt& b, double line) {
    Pt c;
    const double t = (line - a.x) / (b.x - a.x);
    c.x = line;
    c.y = a.y + t * (b.y - a.y);
    c.lat = a.y == b.y ? a.lat : frame.latOf(c.y); // a level edge keeps its latitude as it was written
    c.cut = true;
    return c;
}

double signedArea(const std::vector<Pt>& ring) {
    double sum = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const Pt& a = ring[i];
        const Pt& b = ring[(i + 1) % ring.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}

// The part of the ring on the kept side of the vertical line, as separate closed rings.
std::vector<std::vector<Pt>> keepSide(const Frame& frame, const std::vector<Pt>& ring, double line,
                                      bool keepLeft) {
    const std::size_t n = ring.size();
    const auto outside = [&](const Pt& p) { return !onKeptSide(p, line, keepLeft); };
    const auto first = std::ranges::find_if(ring, outside);
    if (first == ring.end()) {
        return {ring};
    }
    if (std::ranges::all_of(ring, outside)) {
        return {};
    }
    const std::size_t o = static_cast<std::size_t>(first - ring.begin());

    struct Path {
        std::vector<Pt> points;
    };
    std::vector<Path> paths;
    Path current;
    bool open = false;
    for (std::size_t step = 0; step < n; ++step) {
        const Pt& a = ring[(o + step) % n];
        const Pt& b = ring[(o + step + 1) % n];
        const bool aOut = outside(a);
        const bool bOut = outside(b);
        if (aOut && !bOut) {
            current = Path{};
            current.points.push_back(b.x == line ? b : crossing(frame, a, b, line));
            if (b.x != line) {
                current.points.push_back(b);
            }
            open = true;
        } else if (!aOut && !bOut) {
            if (open) {
                current.points.push_back(b);
            }
        } else if (!aOut && bOut) {
            if (open) {
                if (a.x != line) {
                    current.points.push_back(crossing(frame, a, b, line));
                }
                paths.push_back(std::move(current));
                current = Path{};
                open = false;
            }
        }
    }
    std::erase_if(paths,
                  [](const Path& path) { return path.points.size() < 2; }); // touches the line at a point
    if (paths.empty()) {
        return {};
    }

    // Crossing points on the line, ordered along it; the interior of the area lies between the 1st and 2nd,
    // the 3rd and 4th, ... Every path has two ends (node 2p is its start, 2p + 1 its end) and every end is
    // joined by one such interval to another end: a start or, in a ring that crosses itself, an end (that
    // path is then walked backwards). Each node has one path and one interval, so the nodes form closed
    // rings.
    const std::size_t nodes = paths.size() * 2;
    std::vector<std::size_t> order(nodes);
    std::iota(order.begin(), order.end(), std::size_t{0});
    const auto yOfNode = [&](std::size_t node) {
        const Path& path = paths[node / 2];
        return node % 2 == 0 ? path.points.front().y : path.points.back().y;
    };
    std::ranges::stable_sort(order, {}, yOfNode);
    std::vector<std::size_t> partner(nodes);
    for (std::size_t k = 0; k + 1 < nodes; k += 2) {
        partner[order[k]] = order[k + 1];
        partner[order[k + 1]] = order[k];
    }

    std::vector<std::vector<Pt>> result;
    std::vector<bool> used(paths.size(), false);
    for (std::size_t i = 0; i < paths.size(); ++i) {
        if (used[i]) {
            continue;
        }
        std::vector<Pt> out;
        const std::size_t startNode = i * 2;
        std::size_t node = startNode;
        do {
            const std::size_t p = node / 2;
            used[p] = true;
            if (node % 2 == 0) {
                out.insert(out.end(), paths[p].points.begin(), paths[p].points.end());
            } else {
                out.insert(out.end(), paths[p].points.rbegin(), paths[p].points.rend());
            }
            node = partner[node % 2 == 0 ? node + 1 : node - 1];
        } while (node != startNode && !used[node / 2]);
        // no hairline: a ring without area is dropped
        if (out.size() >= 3 && std::abs(signedArea(out)) > 0.0) {
            result.push_back(std::move(out));
        }
    }
    return result;
}

} // namespace

std::vector<double> unwrapLongitudes(std::span<const geo::LonLat> path) {
    std::vector<double> lons;
    lons.reserve(path.size());
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (i == 0) {
            lons.push_back(path[0].lon);
            continue;
        }
        double step = path[i].lon - path[i - 1].lon;
        while (step > 180.0) {
            step -= 360.0;
        }
        while (step < -180.0) {
            step += 360.0;
        }
        lons.push_back(lons.back() + step);
    }
    return lons;
}

std::vector<WorldRings> cutIntoWorlds(std::span<const geo::LonLat> ringPoints,
                                      const geo::IProjection& projection) {
    const Frame frame{projection, projection.pixelsFloat()};
    std::vector<Pt> ring;
    ring.reserve(ringPoints.size());
    double minX = 1e300;
    double maxX = -1e300;
    for (const geo::LonLat& p : ringPoints) {
        Pt pt;
        pt.lon = p.lon;
        pt.lat = p.lat;
        pt.x = frame.xOf(p.lon);
        pt.y = frame.yOf(p.lat);
        minX = std::min(minX, pt.x);
        maxX = std::max(maxX, pt.x);
        ring.push_back(pt);
    }
    const int first = static_cast<int>(std::floor(minX / frame.world));
    const int last = static_cast<int>(std::ceil(maxX / frame.world)) - 1;
    std::vector<WorldRings> worlds;
    if (ring.size() < 3 || (first == 0 && last == 0)) {
        worlds.push_back({0, {std::vector<geo::LonLat>(ringPoints.begin(), ringPoints.end())}});
        return worlds;
    }
    for (int k = first; k <= std::max(first, last); ++k) {
        const double left = k * frame.world;
        const double right = (k + 1) * frame.world;
        WorldRings w;
        w.world = k;
        for (const auto& piece : keepSide(frame, ring, left, false)) {
            for (const auto& part : keepSide(frame, piece, right, true)) {
                std::vector<geo::LonLat> out;
                for (const Pt& p : part) {
                    if (p.cut) { // exactly on an edge of the world, or interpolated along it
                        out.push_back({(p.x - left) / frame.world * 360.0 - 180.0, p.lat});
                    } else {
                        out.push_back({p.lon - 360.0 * k, p.lat});
                    }
                }
                w.rings.push_back(std::move(out));
            }
        }
        if (!w.rings.empty()) {
            worlds.push_back(std::move(w));
        }
    }
    return worlds;
}

} // namespace cg::app
