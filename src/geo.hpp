#pragma once

// One frame for the planet. +y is north. Longitude 0 faces +z.
// Longitude increases toward +x.
//   lat 0, lon 0     -> (0, 0, +r)
//   lat 0, lon +90°  -> (+r, 0, 0)
//   lat +90°         -> (0, +r, 0)
// Circular equatorial motion uses the same rule: normal +y, phase 0 at
// (0, 0, +r), phase +90° at (+r, 0, 0).
//
// Kepler elements use the usual z-up equatorial frame (z north), then map
// into this frame as world = (eq.y, eq.z, eq.x). Pins, all with Ω = 0, ω = 0:
//   i = 0,   ν = 0    -> (0, 0, +r)
//   i = 0,   ν = +90° -> (+r, 0, 0)
//   i = 90°, ν = +90° -> (0, +r, 0)

#include "raylib.h"
#include "raymath.h"

#include <algorithm>
#include <cmath>
#include <string>

inline Vector3 OnSphere(float lat, float lon, float radius) {
    const float cl = std::cos(lat);
    return {radius * cl * std::sin(lon), radius * std::sin(lat), radius * cl * std::cos(lon)};
}

inline void LatLonOf(Vector3 point, float &lat, float &lon) {
    const float radius = Vector3Length(point);
    if (radius < 1.0e-5f) {
        lat = 0.0f;
        lon = 0.0f;
        return;
    }
    lat = std::asin(std::clamp(point.y / radius, -1.0f, 1.0f));
    lon = std::atan2(point.x, point.z);
}

// atan2(|cross|, dot) stays accurate for meter-scale steps on a planet.
// acos(dot) collapses to 0 once the angle is below about a kilometer.
inline float AngularSeparation(Vector3 a, Vector3 b) {
    const Vector3 ua = Vector3Normalize(a);
    const Vector3 ub = Vector3Normalize(b);
    const float d = std::clamp(Vector3DotProduct(ua, ub), -1.0f, 1.0f);
    const float s = Vector3Length(Vector3CrossProduct(ua, ub));
    return std::atan2(s, d);
}

// East and north on the tangent plane. radial +z -> east +x, north +y.
inline void TangentBasis(Vector3 radial, Vector3 &east, Vector3 &north) {
    const Vector3 ref = std::fabs(radial.y) < 0.9f ? Vector3{0.0f, 1.0f, 0.0f} : Vector3{1.0f, 0.0f, 0.0f};
    east = Vector3Normalize(Vector3CrossProduct(ref, radial));
    north = Vector3CrossProduct(radial, east);
}

struct DVec3 {
    double x{0.0};
    double y{0.0};
    double z{0.0};
};

inline DVec3 DOf(Vector3 v) { return {v.x, v.y, v.z}; }

inline double DLen(DVec3 v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }

inline DVec3 DNorm(DVec3 v) {
    const double n = DLen(v);
    if (n < 1.0e-12) return {0.0, 0.0, 1.0};
    return {v.x / n, v.y / n, v.z / n};
}

inline DVec3 DCross(DVec3 a, DVec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline double DDot(DVec3 a, DVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

inline DVec3 OnSphereD(double lat, double lon, double radius) {
    const double cl = std::cos(lat);
    return {radius * cl * std::sin(lon), radius * std::sin(lat), radius * cl * std::cos(lon)};
}

inline void LatLonOfD(DVec3 point, double &lat, double &lon) {
    const double radius = DLen(point);
    if (radius < 1.0e-8) {
        lat = 0.0;
        lon = 0.0;
        return;
    }
    lat = std::asin(std::clamp(point.y / radius, -1.0, 1.0));
    lon = std::atan2(point.x, point.z);
}

// Same basis as TangentBasis, in double. radial +z -> east +x, north +y.
inline void TangentBasisD(DVec3 radial, DVec3 &east, DVec3 &north) {
    const DVec3 ref = std::fabs(radial.y) < 0.9 ? DVec3{0.0, 1.0, 0.0} : DVec3{1.0, 0.0, 0.0};
    east = DNorm(DCross(ref, radial));
    north = DCross(radial, east);
}

// Move east/north meters on the tangent plane, then drop the point back onto the sphere.
inline void OffsetSurface(double lat, double lon, double radius, double eastM, double northM, double &outLat, double &outLon) {
    const DVec3 radial = DNorm(OnSphereD(lat, lon, 1.0));
    DVec3 east{};
    DVec3 north{};
    TangentBasisD(radial, east, north);
    const DVec3 point{radial.x * radius + east.x * eastM + north.x * northM,
                      radial.y * radius + east.y * eastM + north.y * northM,
                      radial.z * radius + east.z * eastM + north.z * northM};
    LatLonOfD(point, outLat, outLon);
}

// Local meters of a world point. x = east, y = up, z = north.
inline void LocalMeters(double lat, double lon, double radius, DVec3 worldPoint, double &east, double &up, double &north) {
    const DVec3 origin = OnSphereD(lat, lon, radius);
    const DVec3 radial = DNorm(origin);
    DVec3 eastV{};
    DVec3 northV{};
    TangentBasisD(radial, eastV, northV);
    const DVec3 delta{worldPoint.x - origin.x, worldPoint.y - origin.y, worldPoint.z - origin.z};
    east = DDot(delta, eastV);
    up = DDot(delta, radial);
    north = DDot(delta, northV);
}

inline double KeplerPeriod(double semiMajorMeters, double mu) {
    const double a = std::max(semiMajorMeters, 1.0);
    return 6.283185307179586 * std::sqrt((a * a * a) / mu);
}

inline double KeplerMeanMotion(double semiMajorMeters, double mu) {
    const double a = std::max(semiMajorMeters, 1.0);
    return std::sqrt(mu / (a * a * a));
}

// Basis of a circular orbit plane. normal +y -> phase 0 at (0, 0, +r), phase +90° at (+r, 0, 0).
inline void OrbitBasis(Vector3 normal, Vector3 &tangent, Vector3 &bitangent) {
    const Vector3 ref = std::fabs(normal.y) < 0.9f ? Vector3{0.0f, 1.0f, 0.0f} : Vector3{1.0f, 0.0f, 0.0f};
    tangent = Vector3Normalize(Vector3CrossProduct(ref, normal));
    bitangent = Vector3CrossProduct(normal, tangent);
}

inline Vector3 OrbitPosition(Vector3 normal, float phase, float radius) {
    Vector3 tangent{};
    Vector3 bitangent{};
    OrbitBasis(normal, tangent, bitangent);
    return Vector3Add(Vector3Scale(tangent, std::cos(phase) * radius),
                      Vector3Scale(bitangent, std::sin(phase) * radius));
}

inline float WrapPi(float angle) {
    const float turn = PI * 2.0f;
    angle = std::fmod(angle + PI, turn);
    if (angle < 0.0f) angle += turn;
    return angle - PI;
}

// z-up equatorial (z north) <-> this frame (y north, lon 0 at +z).
inline Vector3 EquatorialToWorld(Vector3 equatorial) { return {equatorial.y, equatorial.z, equatorial.x}; }

inline Vector3 WorldToEquatorial(Vector3 world) { return {world.z, world.x, world.y}; }

// World angular-momentum direction. i = 0 -> +y.
inline Vector3 OrbitPlaneNormal(float inclination, float raan) {
    const float si = std::sin(inclination);
    const float ci = std::cos(inclination);
    const Vector3 equatorial{si * std::sin(raan), -si * std::cos(raan), ci};
    return EquatorialToWorld(equatorial);
}

// Writes inclination. Writes RAAN only when the plane is not equatorial.
inline void PlaneFromNormal(Vector3 worldNormal, float &inclination, float &raan) {
    const Vector3 equatorial = WorldToEquatorial(Vector3Normalize(worldNormal));
    inclination = std::acos(std::clamp(equatorial.z, -1.0f, 1.0f));
    if (std::sin(inclination) < 1.0e-4f) return;
    raan = std::atan2(equatorial.x, -equatorial.y);
}

struct KeplerElements {
    float semiMajor{1.0f};
    float eccentricity{0.0f};
    float inclination{0.0f};
    float raan{0.0f};
    float argPerigee{0.0f};
    float meanAnomaly{0.0f};
};

inline Vector3 PerifocalToEquatorial(Vector3 perifocal, float inclination, float raan, float argPerigee) {
    const float cw = std::cos(argPerigee);
    const float sw = std::sin(argPerigee);
    const float ci = std::cos(inclination);
    const float si = std::sin(inclination);
    const float cO = std::cos(raan);
    const float sO = std::sin(raan);
    const float x1 = cw * perifocal.x - sw * perifocal.y;
    const float y1 = sw * perifocal.x + cw * perifocal.y;
    const float z1 = perifocal.z;
    const float x2 = x1;
    const float y2 = ci * y1 - si * z1;
    const float z2 = si * y1 + ci * z1;
    return {cO * x2 - sO * y2, sO * x2 + cO * y2, z2};
}

inline Vector3 EquatorialToPerifocal(Vector3 equatorial, float inclination, float raan, float argPerigee) {
    const float cw = std::cos(argPerigee);
    const float sw = std::sin(argPerigee);
    const float ci = std::cos(inclination);
    const float si = std::sin(inclination);
    const float cO = std::cos(raan);
    const float sO = std::sin(raan);
    const float x1 = cO * equatorial.x + sO * equatorial.y;
    const float y1 = -sO * equatorial.x + cO * equatorial.y;
    const float z1 = equatorial.z;
    const float x2 = x1;
    const float y2 = ci * y1 + si * z1;
    const float z2 = -si * y1 + ci * z1;
    return {cw * x2 + sw * y2, -sw * x2 + cw * y2, z2};
}

inline float EccentricAnomaly(float meanAnomaly, float eccentricity) {
    const float mean = WrapPi(meanAnomaly);
    float eccentric = mean;
    if (eccentricity < 1.0e-6f) return eccentric;
    for (int i = 0; i < 8; ++i) {
        const float residual = eccentric - eccentricity * std::sin(eccentric) - mean;
        const float slope = 1.0f - eccentricity * std::cos(eccentric);
        if (std::fabs(slope) < 1.0e-6f) break;
        eccentric -= residual / slope;
    }
    return eccentric;
}

inline Vector3 KeplerPosition(const KeplerElements &elements) {
    const float eccentric = EccentricAnomaly(elements.meanAnomaly, elements.eccentricity);
    const float e = std::clamp(elements.eccentricity, 0.0f, 0.95f);
    const float half = eccentric * 0.5f;
    const float nu = 2.0f * std::atan2(std::sqrt(1.0f + e) * std::sin(half), std::sqrt(std::max(0.0f, 1.0f - e)) * std::cos(half));
    const float radius = elements.semiMajor * (1.0f - e * std::cos(eccentric));
    const Vector3 perifocal{radius * std::cos(nu), radius * std::sin(nu), 0.0f};
    return EquatorialToWorld(PerifocalToEquatorial(perifocal, elements.inclination, elements.raan, elements.argPerigee));
}

// In-plane angle of a world point, as a mean anomaly. The point is projected
// onto the orbit plane, so a plane change can rephase without a teleport.
inline float MeanAnomalyOf(float eccentricity, float inclination, float raan, float argPerigee, Vector3 worldPoint) {
    const Vector3 perifocal = EquatorialToPerifocal(WorldToEquatorial(worldPoint), inclination, raan, argPerigee);
    const float nu = std::atan2(perifocal.y, perifocal.x);
    if (eccentricity < 1.0e-4f) return nu;
    const float beta = std::sqrt(std::max(0.0f, 1.0f - eccentricity * eccentricity));
    const float eccentric = std::atan2(beta * std::sin(nu), eccentricity + std::cos(nu));
    return WrapPi(eccentric - eccentricity * std::sin(eccentric));
}

// Short-arc step from (lat, lon) toward the target, at most maxAngle radians.
inline void StepToward(float lat, float lon, float targetLat, float targetLon, float maxAngle, float &outLat,
                       float &outLon, bool &arrived) {
    const Vector3 from = OnSphere(lat, lon, 1.0f);
    const Vector3 to = OnSphere(targetLat, targetLon, 1.0f);
    const float ang = AngularSeparation(from, to);
    // About 3 m of arc. Below this the slerp denominator is noise.
    if (ang < 1.0e-6f || maxAngle >= ang) {
        outLat = targetLat;
        outLon = targetLon;
        arrived = true;
        return;
    }
    const float t = maxAngle / ang;
    const float s = std::sin(ang);
    const Vector3 next = Vector3Normalize(Vector3Add(Vector3Scale(from, std::sin((1.0f - t) * ang) / s),
                                                     Vector3Scale(to, std::sin(t * ang) / s)));
    LatLonOf(next, outLat, outLon);
    arrived = false;
}

inline bool GeoSelfTest(std::string &error) {
    const float r = 10.0f;
    const Vector3 origin = OnSphere(0.0f, 0.0f, r);
    if (std::fabs(origin.x) > 1.0e-3f || std::fabs(origin.y) > 1.0e-3f || std::fabs(origin.z - r) > 1.0e-3f) {
        error = "lat 0 lon 0 is not +z";
        return false;
    }
    const Vector3 east = OnSphere(0.0f, PI / 2.0f, r);
    if (std::fabs(east.x - r) > 1.0e-3f || std::fabs(east.y) > 1.0e-3f || std::fabs(east.z) > 1.0e-3f) {
        error = "lon +90 is not +x";
        return false;
    }
    const Vector3 north = OnSphere(PI / 2.0f, 0.0f, r);
    if (std::fabs(north.x) > 1.0e-3f || std::fabs(north.y - r) > 1.0e-3f || std::fabs(north.z) > 1.0e-3f) {
        error = "north pole is not +y";
        return false;
    }
    float lat = 1.0f;
    float lon = 1.0f;
    LatLonOf(origin, lat, lon);
    if (std::fabs(lat) > 1.0e-3f || std::fabs(lon) > 1.0e-3f) {
        error = "inverse of +z failed";
        return false;
    }
    LatLonOf(east, lat, lon);
    if (std::fabs(lat) > 1.0e-3f || std::fabs(lon - PI / 2.0f) > 1.0e-3f) {
        error = "inverse of +x failed";
        return false;
    }

    Vector3 radial = Vector3Normalize(origin);
    Vector3 basisEast{};
    Vector3 basisNorth{};
    TangentBasis(radial, basisEast, basisNorth);
    if (basisEast.x < 0.99f || std::fabs(basisNorth.y - 1.0f) > 1.0e-3f) {
        error = "tangent basis at +z is not east +x, north +y";
        return false;
    }

    const Vector3 orbit0 = OrbitPosition({0.0f, 1.0f, 0.0f}, 0.0f, r);
    const Vector3 orbit90 = OrbitPosition({0.0f, 1.0f, 0.0f}, PI / 2.0f, r);
    if (Vector3Distance(orbit0, origin) > 1.0e-3f || Vector3Distance(orbit90, east) > 1.0e-3f) {
        error = "equatorial orbit does not match lat/lon";
        return false;
    }

    const Vector3 normal = OrbitPlaneNormal(0.0f, 0.0f);
    if (std::fabs(normal.x) > 1.0e-3f || std::fabs(normal.y - 1.0f) > 1.0e-3f || std::fabs(normal.z) > 1.0e-3f) {
        error = "equatorial orbit normal is not +y";
        return false;
    }
    float backI = 0.0f;
    float backO = 0.0f;
    PlaneFromNormal(OrbitPlaneNormal(1.1f, 0.7f), backI, backO);
    if (std::fabs(backI - 1.1f) > 1.0e-3f || std::fabs(WrapPi(backO - 0.7f)) > 1.0e-3f) {
        error = "orbit plane did not round-trip";
        return false;
    }

    KeplerElements circ;
    circ.semiMajor = r;
    circ.meanAnomaly = 0.0f;
    if (Vector3Distance(KeplerPosition(circ), origin) > 1.0e-3f) {
        error = "kepler i=0 nu=0 is not +z";
        return false;
    }
    circ.meanAnomaly = PI / 2.0f;
    if (Vector3Distance(KeplerPosition(circ), east) > 1.0e-3f) {
        error = "kepler i=0 nu=90 is not +x";
        return false;
    }
    circ.inclination = PI / 2.0f;
    const Vector3 polar = KeplerPosition(circ);
    if (polar.y < r * 0.99f || std::fabs(polar.x) > 0.05f || std::fabs(polar.z) > 0.05f) {
        error = "kepler i=90 nu=90 is not +y";
        return false;
    }

    // Molniya: argument of perigee -90° puts apogee (mean anomaly π) in the north.
    KeplerElements mol;
    mol.semiMajor = 13.2f / 0.38f;
    mol.eccentricity = 0.62f;
    mol.inclination = 63.4f * DEG2RAD;
    mol.raan = 0.4f;
    mol.argPerigee = -PI / 2.0f;
    mol.meanAnomaly = PI;
    const Vector3 apo = KeplerPosition(mol);
    mol.meanAnomaly = 0.0f;
    const Vector3 peri = KeplerPosition(mol);
    if (!(apo.y > 0.0f) || !(peri.y < 0.0f)) {
        error = "molniya apogee is not north of perigee";
        return false;
    }
    if (Vector3Length(apo) < Vector3Length(peri) * 1.8f) {
        error = "molniya apogee is not farther than perigee";
        return false;
    }
    const float recovered = MeanAnomalyOf(0.62f, mol.inclination, mol.raan, mol.argPerigee, apo);
    if (std::fabs(WrapPi(recovered - PI)) > 0.02f) {
        error = "mean anomaly roundtrip failed";
        return false;
    }

    const double mars = 3389500.0;
    double movedLat = 1.0;
    double movedLon = 1.0;
    OffsetSurface(0.0, 0.0, mars, 1000.0, 0.0, movedLat, movedLon);
    if (std::fabs(movedLat) > 1.0e-8 || std::fabs(movedLon - 1000.0 / mars) > 1.0e-8) {
        error = "1000 m east did not advance longitude";
        return false;
    }
    OffsetSurface(0.0, 0.0, mars, 0.0, 1000.0, movedLat, movedLon);
    if (std::fabs(movedLat - 1000.0 / mars) > 1.0e-6 || std::fabs(movedLon) > 1.0e-6) {
        error = "1000 m north did not advance latitude";
        return false;
    }
    double eastM = 0.0;
    double upM = 0.0;
    double northM = 0.0;
    LocalMeters(0.0, 0.0, mars, OnSphereD(0.0, 0.0, mars + 40.0), eastM, upM, northM);
    if (std::fabs(eastM) > 0.01 || std::fabs(northM) > 0.01 || std::fabs(upM - 40.0) > 0.01) {
        error = "local up is not radial";
        return false;
    }

    float steppedLat = 0.0f;
    float steppedLon = 0.0f;
    bool arrived = true;
    StepToward(0.0f, 0.0f, 0.0f, 0.5f, 0.1f, steppedLat, steppedLon, arrived);
    if (arrived || steppedLon < 0.05f || steppedLon > 0.15f || std::fabs(steppedLat) > 1.0e-3f) {
        error = "step toward +lon did not move east";
        return false;
    }
    return true;
}
