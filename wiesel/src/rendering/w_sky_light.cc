//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_sky_light.h"

#include <bit>
#include <glm/gtc/packing.hpp>

#include "asset/w_bake_cache.h"

namespace wiesel {

namespace {

// The sky at one size. The smaller ones are averages of the larger.
struct Level {
  uint32_t size = 0;
  std::vector<glm::vec3> pixels;  // one side after another

  const glm::vec3& At(uint32_t side, uint32_t x, uint32_t y) const {
    return pixels[(size_t{side} * size + y) * size + x];
  }
};

// The middle of a pixel, from -1 to 1.
float Middle(uint32_t pixel, uint32_t size) {
  return (2.0f * static_cast<float>(pixel) + 1.0f) / static_cast<float>(size) -
         1.0f;
}

Level Shrink(const SkyPicture& picture, uint32_t size) {
  Level level{size, {}};
  level.pixels.reserve(size_t{6} * size * size);
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t y = 0; y < size; y++) {
      const uint32_t top = y * picture.size / size;
      const uint32_t bottom = (y + 1) * picture.size / size;
      for (uint32_t x = 0; x < size; x++) {
        const uint32_t left = x * picture.size / size;
        const uint32_t right = (x + 1) * picture.size / size;
        glm::uvec3 sum(0);
        for (uint32_t row = top; row < bottom; row++) {
          const uint8_t* pixel =
              picture.pixels.data() +
              ((size_t{side} * picture.size + row) * picture.size + left) * 4;
          for (uint32_t column = left; column < right; column++, pixel += 4) {
            sum += glm::uvec3(pixel[0], pixel[1], pixel[2]);
          }
        }
        level.pixels.push_back(
            glm::vec3(sum) /
            (static_cast<float>((bottom - top) * (right - left)) * 255.0f));
      }
    }
  }
  return level;
}

Level Halve(const Level& from) {
  Level level{from.size / 2, {}};
  level.pixels.reserve(from.pixels.size() / 4);
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t y = 0; y < level.size; y++) {
      for (uint32_t x = 0; x < level.size; x++) {
        level.pixels.push_back((from.At(side, x * 2, y * 2) +
                                from.At(side, x * 2 + 1, y * 2) +
                                from.At(side, x * 2, y * 2 + 1) +
                                from.At(side, x * 2 + 1, y * 2 + 1)) /
                               4.0f);
      }
    }
  }
  return level;
}

// The other way round than SkyDirection.
glm::vec3 Sample(const Level& level, const glm::vec3& d) {
  const glm::vec3 size = glm::abs(d);
  uint32_t side = 0;
  glm::vec2 at;
  float depth = 0.0f;
  if (size.x >= size.y && size.x >= size.z) {
    side = d.x > 0.0f ? 0 : 1;
    at = {d.x > 0.0f ? -d.z : d.z, -d.y};
    depth = size.x;
  } else if (size.y >= size.z) {
    side = d.y > 0.0f ? 2 : 3;
    at = {d.x, d.y > 0.0f ? d.z : -d.z};
    depth = size.y;
  } else {
    side = d.z > 0.0f ? 4 : 5;
    at = {d.z > 0.0f ? d.x : -d.x, -d.y};
    depth = size.z;
  }
  const auto last = static_cast<float>(level.size - 1);
  const glm::vec2 pixel = glm::clamp(
      (at / depth + 1.0f) * 0.5f * static_cast<float>(level.size) - 0.5f,
      glm::vec2(0.0f), glm::vec2(last));
  const glm::uvec2 first(pixel);
  const glm::uvec2 second = glm::min(first + 1u, glm::uvec2(level.size - 1));
  const glm::vec2 part = pixel - glm::vec2(first);
  return glm::mix(glm::mix(level.At(side, first.x, first.y),
                           level.At(side, second.x, first.y), part.x),
                  glm::mix(level.At(side, first.x, second.y),
                           level.At(side, second.x, second.y), part.x),
                  part.y);
}

// Calls `color_of` with the direction of every pixel of a cube.
template <typename ColorOf>
void AppendCube(std::vector<SkyLight::Pixel>& out, uint32_t size,
                const ColorOf& color_of) {
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t y = 0; y < size; y++) {
      for (uint32_t x = 0; x < size; x++) {
        const glm::vec3 direction = glm::normalize(
            SkyDirection(side, Middle(x, size), Middle(y, size)));
        out.push_back(
            glm::packHalf4x16(glm::vec4(color_of(direction), 1.0f)));
      }
    }
  }
}

void AddDiffuse(const Level& sky, std::vector<SkyLight::Pixel>& out) {
  struct Patch {
    glm::vec3 direction;
    float share;  // of the sky
    glm::vec3 color;
  };
  std::vector<Patch> patches;
  patches.reserve(sky.pixels.size());
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t y = 0; y < sky.size; y++) {
      for (uint32_t x = 0; x < sky.size; x++) {
        const glm::vec3 to =
            SkyDirection(side, Middle(x, sky.size), Middle(y, sky.size));
        const float distance = glm::length(to);
        patches.push_back({to / distance,
                           1.0f / (distance * distance * distance),
                           sky.At(side, x, y)});
      }
    }
  }
  AppendCube(out, SkyLight::kDiffuseSize, [&](const glm::vec3& normal) {
    glm::vec3 sum(0.0f);
    float total = 0.0f;
    for (const Patch& patch : patches) {
      const float weight =
          std::max(glm::dot(normal, patch.direction), 0.0f) * patch.share;
      sum += patch.color * weight;
      total += weight;
    }
    return sum / total;
  });
}

// Where the light comes from that a rough surface (GGX) mirrors to somebody
// who looks straight at it. The same for all directions, around +Z.
struct MirroredRay {
  glm::vec3 direction;
  uint32_t level;  // as fine as the rays are close together
};

std::vector<MirroredRay> SpreadRays(float roughness,
                                    const std::vector<Level>& levels) {
  constexpr uint32_t kRays = 512;
  const float a2 = roughness * roughness * roughness * roughness;
  const float pixels =
      6.0f * static_cast<float>(levels[0].size * levels[0].size);
  std::vector<MirroredRay> rays;
  for (uint32_t i = 0; i < kRays; i++) {
    // Hammersley: the bits of i mirrored behind the point.
    uint32_t bits = i;
    float y = 0.0f;
    for (float digit = 0.5f; bits > 0; bits >>= 1, digit *= 0.5f) {
      y += (bits & 1) != 0 ? digit : 0.0f;
    }
    const float angle =
        glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(kRays);
    const float cos2 = (1.0f - y) / (1.0f + (a2 - 1.0f) * y);
    const float cosine = std::sqrt(cos2);
    const float sine = std::sqrt(1.0f - cos2);
    const glm::vec3 direction = {2.0f * cosine * sine * std::cos(angle),
                                 2.0f * cosine * sine * std::sin(angle),
                                 2.0f * cos2 - 1.0f};
    if (direction.z <= 0.0f) {
      continue;
    }
    const float base = cos2 * (a2 - 1.0f) + 1.0f;
    const float density = a2 / (glm::pi<float>() * base * base) / 4.0f;
    // Of the whole sky: what the ray stands for, against a pixel.
    const float share = 1.0f / (static_cast<float>(kRays) * density *
                                4.0f * glm::pi<float>());
    const float level = 0.5f * std::log2(share * pixels);
    rays.push_back({direction, static_cast<uint32_t>(std::clamp(
                                   std::round(level), 0.0f,
                                   static_cast<float>(levels.size() - 1)))});
  }
  return rays;
}

void AddMirrored(const std::vector<Level>& levels, uint32_t size,
                 float roughness, std::vector<SkyLight::Pixel>& out) {
  const std::vector<MirroredRay> rays = SpreadRays(roughness, levels);
  AppendCube(out, size, [&](const glm::vec3& normal) {
    const glm::vec3 up = std::abs(normal.z) < 0.999f
                             ? glm::vec3(0.0f, 0.0f, 1.0f)
                             : glm::vec3(1.0f, 0.0f, 0.0f);
    const glm::vec3 right = glm::normalize(glm::cross(up, normal));
    const glm::mat3 turn(right, glm::cross(normal, right), normal);
    glm::vec3 sum(0.0f);
    float total = 0.0f;
    for (const MirroredRay& ray : rays) {
      sum += Sample(levels[ray.level], turn * ray.direction) * ray.direction.z;
      total += ray.direction.z;
    }
    return sum / total;
  });
}

size_t CountMirroredPixels() {
  size_t count = 0;
  for (uint32_t level = 0; level < SkyLight::kMirroredLevels; level++) {
    const size_t size = SkyLight::kMirroredSize >> level;
    count += 6 * size * size;
  }
  return count;
}

}  // namespace

std::vector<uint8_t> SkyLight::Serialize() const {
  BakeWriter writer;
  writer.Write(diffuse);
  writer.Write(mirrored);
  return writer.Take();
}

std::optional<SkyLight> SkyLight::Parse(const std::vector<uint8_t>& data) {
  BakeReader reader(data);
  SkyLight light;
  reader.Read(light.diffuse);
  reader.Read(light.mirrored);
  if (reader.Failed() ||
      light.diffuse.size() != size_t{6} * kDiffuseSize * kDiffuseSize ||
      light.mirrored.size() != CountMirroredPixels()) {
    return std::nullopt;
  }
  return light;
}

SkyLight BuildSkyLight(const SkyPicture& picture) {
  PROFILE_ZONE_SCOPED();
  SkyLight light;
  if (!picture) {
    return light;
  }
  constexpr uint32_t kFinest = 256;
  constexpr uint32_t kPatches = 16;  // a side, fine enough for diffuse light
  std::vector<Level> levels;
  levels.push_back(
      Shrink(picture, std::bit_floor(std::min(picture.size, kFinest))));
  while (levels.back().size > 1) {
    levels.push_back(Halve(levels.back()));
  }
  const auto level_of = [&](uint32_t size) -> const Level& {
    return *std::ranges::find_if(
        levels, [&](const Level& level) { return level.size <= size; });
  };

  AddDiffuse(level_of(kPatches), light.diffuse);
  const Level& smooth = level_of(SkyLight::kMirroredSize);
  AppendCube(light.mirrored, SkyLight::kMirroredSize,
             [&](const glm::vec3& direction) {
               return Sample(smooth, direction);
             });
  for (uint32_t level = 1; level < SkyLight::kMirroredLevels; level++) {
    AddMirrored(levels, SkyLight::kMirroredSize >> level,
                static_cast<float>(level) /
                    static_cast<float>(SkyLight::kMirroredLevels - 1),
                light.mirrored);
  }
  return light;
}

}  // namespace wiesel
