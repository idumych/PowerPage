/*
 * Copyright 2026, Ian Dumych, idumych@gmail.com.
 * SPDX-License-Identifier: MIT
 */

// The shape recogniser: lines, triangles, rectangles (rotated too),
// circles and ellipses.
//
// Clean-room: behaviour from Xournal++'s user documentation; the algorithm
// is our own (area moments for the ellipse, Douglas-Peucker for corners).

#include "Journal.h"

#include <algorithm>
#include <cmath>


namespace pp {


namespace {


struct Vec {
	double x;
	double y;
};


const double kPi = 3.14159265358979323846;


double
Distance(Vec a, Vec b)
{
	return std::hypot(a.x - b.x, a.y - b.y);
}


double
SegmentDistance(Vec p, Vec a, Vec b)
{
	double dx = b.x - a.x;
	double dy = b.y - a.y;
	double length2 = dx * dx + dy * dy;
	double t = 0;
	if (length2 > 0)
		t = std::min(1.0, std::max(0.0,
			((p.x - a.x) * dx + (p.y - a.y) * dy) / length2));
	return std::hypot(a.x + t * dx - p.x, a.y + t * dy - p.y);
}


// Douglas-Peucker on points[first..last]: appends the kept points after
// first, up to and including last.
void
Simplify(const std::vector<Vec>& points, size_t first, size_t last,
	double tolerance, std::vector<size_t>& kept)
{
	double worst = 0;
	size_t worstIndex = first;
	for (size_t i = first + 1; i < last; i++) {
		double d = SegmentDistance(points[i], points[first], points[last]);
		if (d > worst) {
			worst = d;
			worstIndex = i;
		}
	}
	if (worst > tolerance) {
		Simplify(points, first, worstIndex, tolerance, kept);
		Simplify(points, worstIndex, last, tolerance, kept);
	} else
		kept.push_back(last);
}


// Angles within 5 degrees of the axes snap to them; hand-drawn shapes
// meant to be straight usually are.
double
SnapAngle(double angle, double period)
{
	double snapped = std::round(angle / period) * period;
	return std::fabs(angle - snapped) < 5 * kPi / 180 ? snapped : angle;
}


Stroke
ShapeLike(const Stroke& stroke, const std::vector<Vec>& points)
{
	Stroke shape = stroke;
	shape.points.clear();
	shape.widths.clear();
	for (const Vec& p : points)
		shape.points.push_back({(float)p.x, (float)p.y});
	return shape;
}


// Mean distance from the points to the closed polygon, over its size.
double
PolygonError(const std::vector<Vec>& points, const std::vector<Vec>& corners,
	double size)
{
	double sum = 0;
	for (const Vec& p : points) {
		double best = 1e30;
		for (size_t i = 0; i < corners.size(); i++)
			best = std::min(best, SegmentDistance(p, corners[i],
				corners[(i + 1) % corners.size()]));
		sum += best;
	}
	return sum / points.size() / size;
}


}	// namespace


bool
RecognizeShape(const Stroke& stroke, Stroke* _shape)
{
	if (_shape == nullptr || stroke.points.size() < 3)
		return false;
	std::vector<Vec> points;
	for (const PointF& p : stroke.points)
		points.push_back({p.x, p.y});

	double length = 0;
	for (size_t i = 0; i + 1 < points.size(); i++)
		length += Distance(points[i], points[i + 1]);
	if (length < 8)
		return false;
	Vec first = points.front();
	Vec last = points.back();
	double chord = Distance(first, last);

	// A line: nearly as long as its path and never far from its chord.
	if (chord > 0.9 * length) {
		double worst = 0;
		for (const Vec& p : points)
			worst = std::max(worst, SegmentDistance(p, first, last));
		if (worst > std::max(2.0, 0.05 * chord))
			return false;
		double angle = SnapAngle(std::atan2(last.y - first.y,
			last.x - first.x), kPi / 2);
		Vec middle = {(first.x + last.x) / 2, (first.y + last.y) / 2};
		Vec half = {std::cos(angle) * chord / 2, std::sin(angle) * chord / 2};
		*_shape = ShapeLike(stroke, {{middle.x - half.x, middle.y - half.y},
			{middle.x + half.x, middle.y + half.y}});
		return true;
	}

	// Everything else is a closed outline.
	if (chord > 0.2 * length)
		return false;

	// Area, centroid and second moments of the enclosed polygon (Green's
	// theorem), so the result doesn't depend on how densely it was drawn.
	double area = 0;
	double cx = 0;
	double cy = 0;
	size_t n = points.size();
	for (size_t i = 0; i < n; i++) {
		Vec a = points[i];
		Vec b = points[(i + 1) % n];
		double cross = a.x * b.y - b.x * a.y;
		area += cross;
		cx += (a.x + b.x) * cross;
		cy += (a.y + b.y) * cross;
	}
	area /= 2;
	if (std::fabs(area) < 0.01 * length * length / (4 * kPi))
		return false;
	cx /= 6 * area;
	cy /= 6 * area;
	double xx = 0;
	double yy = 0;
	double xy = 0;
	for (size_t i = 0; i < n; i++) {
		Vec a = {points[i].x - cx, points[i].y - cy};
		Vec b = {points[(i + 1) % n].x - cx, points[(i + 1) % n].y - cy};
		double cross = a.x * b.y - b.x * a.y;
		xx += (a.x * a.x + a.x * b.x + b.x * b.x) * cross;
		yy += (a.y * a.y + a.y * b.y + b.y * b.y) * cross;
		xy += (a.x * b.y + 2 * a.x * a.y + 2 * b.x * b.y + b.x * a.y)
			* cross;
	}
	xx /= 12 * area;
	yy /= 12 * area;
	xy /= 24 * area;
	double size = std::sqrt(std::fabs(area));

	// Corners: Douglas-Peucker from the point farthest from the centroid
	// round the loop and back.
	size_t start = 0;
	for (size_t i = 1; i < n; i++) {
		if (Distance(points[i], {cx, cy}) > Distance(points[start], {cx, cy}))
			start = i;
	}
	std::vector<Vec> loop;
	for (size_t i = 0; i <= n; i++)
		loop.push_back(points[(start + i) % n]);
	size_t opposite = 0;
	for (size_t i = 1; i < loop.size(); i++) {
		if (Distance(loop[i], loop[0]) > Distance(loop[opposite], loop[0]))
			opposite = i;
	}
	std::vector<size_t> kept = {0};
	double tolerance = 0.06 * size;
	if (opposite > 0) {
		Simplify(loop, 0, opposite, tolerance, kept);
		Simplify(loop, opposite, loop.size() - 1, tolerance, kept);
	}
	kept.pop_back();		// the start again
	std::vector<Vec> corners;
	for (size_t index : kept)
		corners.push_back(loop[index]);
	// Drop corners where the outline hardly turns.
	for (size_t i = 0; corners.size() > 3 && i < corners.size();) {
		Vec prev = corners[(i + corners.size() - 1) % corners.size()];
		Vec next = corners[(i + 1) % corners.size()];
		double turn = std::fabs(std::remainder(
			std::atan2(next.y - corners[i].y, next.x - corners[i].x)
				- std::atan2(corners[i].y - prev.y, corners[i].x - prev.x),
			2 * kPi));
		if (turn < 25 * kPi / 180)
			corners.erase(corners.begin() + i);
		else
			i++;
	}

	if (corners.size() == 3 && PolygonError(points, corners, size) < 0.04) {
		corners.push_back(corners[0]);
		*_shape = ShapeLike(stroke, corners);
		return true;
	}
	if (corners.size() == 4 && PolygonError(points, corners, size) < 0.04) {
		bool square = true;
		for (size_t i = 0; i < 4; i++) {
			Vec a = corners[(i + 3) % 4];
			Vec b = corners[i];
			Vec c = corners[(i + 1) % 4];
			double cosine = ((a.x - b.x) * (c.x - b.x)
				+ (a.y - b.y) * (c.y - b.y))
				/ (Distance(a, b) * Distance(c, b));
			if (std::fabs(cosine) > std::sin(20 * kPi / 180))
				square = false;
		}
		if (square) {
			// The rectangle's angle: the edges' directions averaged modulo
			// 90 degrees (on a circle of four turns).
			double sx = 0;
			double sy = 0;
			for (size_t i = 0; i < 4; i++) {
				double angle = std::atan2(corners[(i + 1) % 4].y
					- corners[i].y, corners[(i + 1) % 4].x - corners[i].x);
				sx += std::cos(4 * angle);
				sy += std::sin(4 * angle);
			}
			double angle = SnapAngle(std::atan2(sy, sx) / 4, kPi / 2);
			Vec u = {std::cos(angle), std::sin(angle)};
			Vec v = {-u.y, u.x};
			Vec center = {0, 0};
			for (const Vec& c : corners) {
				center.x += c.x / 4;
				center.y += c.y / 4;
			}
			double halfU = 0;
			double halfV = 0;
			for (const Vec& c : corners) {
				halfU += std::fabs((c.x - center.x) * u.x
					+ (c.y - center.y) * u.y) / 4;
				halfV += std::fabs((c.x - center.x) * v.x
					+ (c.y - center.y) * v.y) / 4;
			}
			std::vector<Vec> rectangle;
			const int signs[5][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1},
				{-1, -1}};
			for (const auto& s : signs) {
				rectangle.push_back({
					center.x + s[0] * halfU * u.x + s[1] * halfV * v.x,
					center.y + s[0] * halfU * u.y + s[1] * halfV * v.y});
			}
			*_shape = ShapeLike(stroke, rectangle);
			return true;
		}
	}

	// An ellipse: a filled ellipse with semi-axes a, b has second moments
	// a^2/4 and b^2/4 along its axes.
	double mean = (xx + yy) / 2;
	double spread = std::sqrt((xx - yy) * (xx - yy) / 4 + xy * xy);
	double major = 2 * std::sqrt(mean + spread);
	double minor = 2 * std::sqrt(std::max(0.0, mean - spread));
	if (!(minor > 0))
		return false;
	double angle = SnapAngle(0.5 * std::atan2(2 * xy, xx - yy), kPi / 2);
	Vec u = {std::cos(angle), std::sin(angle)};
	double error = 0;
	double radius = 0;
	for (const Vec& p : points) {
		double du = (p.x - cx) * u.x + (p.y - cy) * u.y;
		double dv = -(p.x - cx) * u.y + (p.y - cy) * u.x;
		double r = std::hypot(du / major, dv / minor);
		error += std::fabs(r - 1);
		radius += r;
	}
	error /= n;
	radius /= n;
	if (error > 0.08)
		return false;
	major *= radius;
	minor *= radius;
	if (major / minor < 1.15) {
		major = minor = std::sqrt(major * minor);
		angle = 0;
	}

	std::vector<Vec> outline;
	const int kSteps = 64;
	for (int i = 0; i <= kSteps; i++) {
		double t = 2 * kPi * (i % kSteps) / kSteps;
		double du = major * std::cos(t);
		double dv = minor * std::sin(t);
		outline.push_back({cx + du * std::cos(angle) - dv * std::sin(angle),
			cy + du * std::sin(angle) + dv * std::cos(angle)});
	}
	*_shape = ShapeLike(stroke, outline);
	return true;
}


}	// namespace pp
