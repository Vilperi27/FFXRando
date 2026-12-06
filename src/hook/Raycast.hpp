#pragma once
#include <optional>

// A point in battle space, where the y axis points down.
struct point_t
{
  float x;
  float y;
  float z;
};

// An upright cylinder from its base up (towards negative y) by its height.
struct cylinder_t
{
  point_t base;
  float height;
  float radius;
};

// How far along the segment, from 0 at `from` to 1 at `to`, it first touches the cylinder; none if
// it misses.
std::optional<float> segmentHitsCylinder( const point_t& from, const point_t& to, const cylinder_t& cylinder );
