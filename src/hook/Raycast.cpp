#include "Raycast.hpp"
#include <algorithm>
#include <cmath>

namespace
{
  struct span_t
  {
    float first;
    float last;
  };

  // Where the segment, seen from above, is inside the cylinder's circle.
  std::optional<span_t> insideCircle( const point_t& from, const point_t& to, const cylinder_t& cylinder )
  {
    float dx = to.x - from.x;
    float dz = to.z - from.z;
    float ox = from.x - cylinder.base.x;
    float oz = from.z - cylinder.base.z;
    float a = dx * dx + dz * dz;
    float b = 2.0f * ( ox * dx + oz * dz );
    float c = ox * ox + oz * oz - cylinder.radius * cylinder.radius;
    if (a == 0.0f)
      return c <= 0.0f ? std::optional<span_t>{ { 0.0f, 1.0f } } : std::nullopt;
    float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f)
      return std::nullopt;
    float root = std::sqrt( discriminant );
    return span_t{ ( -b - root ) / ( 2.0f * a ), ( -b + root ) / ( 2.0f * a ) };
  }

  // Where the segment's height is between the cylinder's base and top.
  std::optional<span_t> withinHeight( const point_t& from, const point_t& to, const cylinder_t& cylinder )
  {
    float top = cylinder.base.y - cylinder.height;
    float bottom = cylinder.base.y;
    float dy = to.y - from.y;
    if (dy == 0.0f)
      return from.y >= top && from.y <= bottom ? std::optional<span_t>{ { 0.0f, 1.0f } } : std::nullopt;
    float at_top = ( top - from.y ) / dy;
    float at_bottom = ( bottom - from.y ) / dy;
    return span_t{ std::min( at_top, at_bottom ), std::max( at_top, at_bottom ) };
  }
}

std::optional<float> segmentHitsCylinder( const point_t& from, const point_t& to, const cylinder_t& cylinder )
{
  std::optional<span_t> circle = insideCircle( from, to, cylinder );
  std::optional<span_t> height = withinHeight( from, to, cylinder );
  if (!circle || !height)
    return std::nullopt;
  float first = std::max( { circle->first, height->first, 0.0f } );
  float last = std::min( { circle->last, height->last, 1.0f } );
  if (first > last)
    return std::nullopt;
  return first;
}
