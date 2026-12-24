#include "game.hpp"

#include <wyrm/assets.hpp>
#include <wyrm/graphics/device.hpp>
#include <wyrm/render3d.hpp>

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <random>
#include <vector>

namespace yonder {
namespace {
using namespace wyrm::render3d;
using glm::vec3;
using glm::mat4;
using glm::mat3;
using glm::vec4;
using wyrm::Scene;
using Model = std::vector<SceneObject>;
constexpr vec3 up{0, 1, 0};
constexpr vec3 right{1, 0, 0};
constexpr vec3 back{0, 0, 1};
const vec3 sun = normalize(vec3(-.72f, .58f, -.38f));

vec3 vec(Vec3 v) { return {v.x, v.y, v.z}; }
Vec3 xyz(vec3 v) { return {v.x, v.y, v.z}; }
mat4 at(vec3 v) { return translate(mat4(1), v); }
mat4 turn(float angle, vec3 axis) { return rotate(mat4(1), angle, axis); }
mat4 size(float scale) { return glm::scale(mat4(1), vec3(scale)); }

void put(Scene& scene, const Model& model, const mat4& pose, float emission = 1) {
    for (const auto& part : model) {
        auto& object = scene.objects.emplace_back(part);
        object.transform = pose * part.transform;
        object.emissiveMultiplier *= emission;
    }
}

// Radial UVs preserve fine gaps in the rings even where they pass behind the limb.
MeshData ringMesh(float inner, float outer, unsigned segments) {
    MeshData mesh;
    for (unsigned i = 0; i <= segments; ++i) {
        float t = float(i) / float(segments);
        float a = t * glm::two_pi<float>();
        vec3 spoke{std::sin(a), 0, std::cos(a)};
        mesh.vertices.push_back({inner * spoke, up, {0, t}});
        mesh.vertices.push_back({outer * spoke, up, {1, t}});
        unsigned n = 2 * i;
        if (i) mesh.indices.insert(mesh.indices.end(), {n - 2, n - 1, n, n, n - 1, n + 1});
    }
    return mesh;
}

// The maps use longitude zero on +Z; Wyrm's sphere starts its UV seam on +X.
MeshData globe(unsigned segments) {
    auto mesh = primitives::sphere(1, segments, segments / 2);
    for (auto& v : mesh.vertices) v.texCoord.x = .75f - v.texCoord.x;
    return mesh;
}

MeshData faceted(const MeshData& source) {
    MeshData mesh;
    for (std::size_t i = 0; i < source.indices.size(); i += 3) {
        auto a = source.vertices[source.indices[i]].position;
        auto b = source.vertices[source.indices[i + 1]].position;
        auto c = source.vertices[source.indices[i + 2]].position;
        auto normal = cross(b - a, c - a);
        if (dot(normal, normal) < 1e-9f) continue;
        for (unsigned j = 0; j < 3; ++j) {
            auto v = source.vertices[source.indices[i + j]];
            v.normal = normalize(normal);
            mesh.indices.push_back(static_cast<unsigned>(mesh.vertices.size()));
            mesh.vertices.push_back(v);
        }
    }
    return mesh;
}

MeshData shard(float seed) {
    auto sphere = primitives::sphere(1, 12, 8);
    for (auto& vertex : sphere.vertices) {
        vec3 p = vertex.position;
        float r = .85f + .15f * std::sin(seed + 5 * p.x + 2 * p.z)
                        + .13f * std::cos(seed + 11 * p.y - 4 * p.z)
                        + .07f * std::sin(33 * p.x + 5 * p.y + 12 * p.z);
        vertex.position = p * r * vec3(1, .58f, .82f);
    }
    return faceted(sphere);
}

// One crystalline crown; the mirror body has two, cleaved across its equator.
MeshData crown() {
    constexpr float radii[] = {0, .32f, .59f, .66f, .61f, 0};
    constexpr float heights[] = {.88f, .65f, .37f, .19f, .058f, .058f};
    auto crystal = primitives::sphere(1, 13, 5);
    for (auto& vertex : crystal.vertices) {
        unsigned layer = static_cast<unsigned>(std::round(vertex.texCoord.y * 5));
        float a = glm::two_pi<float>() * vertex.texCoord.x;
        float r = radii[layer] * (1 + .12f * std::sin(5 * a + layer));
        float y = heights[layer] + .22f * r * heights[layer] * std::cos(4 * a);
        a += .13f * layer;
        vertex.position = {r * std::cos(a), y, r * std::sin(a)};
        vertex.texCoord.y = std::min(1.f, 1.23f * vertex.texCoord.y);
    }
    return faceted(crystal);
}

// Local +Y looks at the observer; texture V then increases down the screen.
mat4 facing(vec3 eye) {
    vec3 y = normalize(eye);
    vec3 x = normalize(cross(std::abs(y.y) < .995f ? up : right, y));
    return mat4(mat3(x, y, cross(x, y)));
}

MaterialHandle luminous(Renderer& renderer, vec3 light, TextureHandle texture = {},
                        bool translucent = false) {
    MaterialDesc m;
    m.baseColor = {0, 0, 0, 1};
    m.metallic = 1;
    m.roughness = 1;
    m.emissive = light;
    m.emissiveTexture = texture;
    if (translucent) {
        m.baseColorTexture = texture;
        m.alphaMode = AlphaMode::Blend;
    }
    return renderer.createMaterial(m);
}

// Each sky map was lit from the same sun, including atmosphere and ring shadows.
struct Sky {
    SceneObject stars, planet, rings, moon, eclipse;

    Sky(Renderer& renderer, const std::filesystem::path& assets) {
        auto map = [&](const char* file, float gain, bool blend = false) {
            return luminous(renderer, vec3(gain),
                renderer.createTexture(assets / file, ImageColorSpace::SRGB), blend);
        };
        auto sphere = renderer.createMesh(globe(192));
        stars = {sphere, map("dust.png", 1.25f), size(28000)};
        const auto direction = normalize(vec3(.47f, .215f, -1));
        const auto x = normalize(cross(direction, vec3(-.32f, 1, 0)));
        const auto axis = normalize(cross(-direction, x) - .138f * direction);
        const auto basis = mat4(mat3(x, axis, cross(x, axis)));
        const auto center = at(direction * 14000.f) * basis * size(.29f * 14000);
        planet = {sphere, map("tempest.png", 1.56f), center};
        rings = {renderer.createMesh(ringMesh(1.05f, 2.15f, 512)), map("ice.png", 1, true), center};
        const auto lunar = normalize(vec3(-.068f, .257f, -1));
        const auto east = normalize(cross(up, -lunar));
        moon = {renderer.createMesh(globe(80)), map("luna.png", 1),
                at(lunar * 5100.f) * mat4(mat3(east, cross(-lunar, east), -lunar)) * size(.057f * 5100)};
        vec3 disk{4100, 1350, -10000};
        eclipse = {renderer.createMesh(primitives::plane({2, 2})), map("eclipse.png", 2.35f, true),
                   at(disk) * facing(-disk) * size(6215), {}, {}, false};
    }

    void draw(Scene& scene, bool beyond) const {
        // Only the moon has parallax. Cap the offset beyond the local sector so the
        // observer can never fly inside the astronomical backdrop.
        vec3 camera = scene.camera.position;
        vec3 parallax = camera * (kSectorHalfExtentUnits / std::max(kSectorHalfExtentUnits, length(camera)));
        mat4 sky = beyond ? turn(1.3f, back) * turn(glm::pi<float>(), up) : mat4(1);
        for (const auto* body : {&stars, &planet, &rings, &moon}) {
            auto& object = scene.objects.emplace_back(*body);
            object.castShadow = false;
            object.transform = at(body == &moon ? camera - parallax : camera) * sky * object.transform;
            if (beyond) object.emissiveMultiplier = {.89f, .57f, 1.33f};
        }
        if (beyond) {
            auto& disk = scene.objects.emplace_back(eclipse);
            disk.transform = at(camera) * disk.transform;
        }
    }
};

mat4 orientation(const FlightState& ship) {
    return turn(-ship.yaw, up) * turn(ship.pitch, right) * turn(-ship.roll, back);
}

struct Debris {
    std::array<MeshHandle, 4> rocks;
    MaterialHandle basalt;
    std::array<vec3, 360> seeds;

    Debris(Renderer& renderer, const std::filesystem::path& assets) {
        MaterialDesc rock;
        rock.baseColorTexture = renderer.createTexture(assets / "basalt.png", ImageColorSpace::SRGB);
        rock.roughness = .92f;
        basalt = renderer.createMaterial(rock);
        for (unsigned i = 0; i < rocks.size(); ++i) rocks[i] = renderer.createMesh(shard(2.5f * i));
        std::mt19937 rng(52703);
        std::uniform_real_distribution<float> random(0, 1);
        for (auto& p : seeds) p = {random(rng), random(rng), random(rng)};
    }

    void draw(Scene& scene, float t, bool menu, bool beyond, vec3 velocity) const {
        auto rock = [&](unsigned i, vec3 position, float radius) {
            if (radius < .01f) return; // The fade can otherwise leave a singular scale.
            auto pose = at(position) * turn(i * 2.43f, back) * turn(t * .044f + i, up) * size(radius);
            scene.objects.push_back({rocks[i % rocks.size()], basalt, pose});
        };
        if (menu) {
            // A low receding belt breaks the silhouette along the bottom of the frame.
            for (unsigned i = 0; i < 65; ++i) {
                vec3 p = seeds[i];
                float z = 55 + p.z * 260;
                float x = p.x - .21f;
                float y = -.53f + x * .19f + p.y * .16f;
                rock(i, {x * z, y * z, -z}, .11f + 1.4f * p.y);
            }
            rock(0, {30, -11, -38}, 1.5f);
            rock(2, {39, -17, -44}, 3.8f);
            rock(3, {-6, -26, -56}, 1.15f);
            return;
        }
        if (beyond) {
            // A broken tidal stream crosses the eclipse and recedes into the rift.
            for (unsigned i = 0; i < 92; ++i) {
                vec3 p = seeds[i];
                float x = 1.2f * p.x - .18f;
                float y = -.32f + x * (.23f + .14f * x) + p.z * .084f;
                float z = 84 + 380 * (1 - p.x) + 46 * p.y;
                rock(i, {x * z, y * z, -z}, .4f + 4.2f * p.y * p.y * p.y);
            }
        }
        const vec3 camera = scene.camera.position;
        const vec3 forward = normalize(scene.camera.target - camera);
        // Wrap particles beyond the view, fading before both the camera and cell edges.
        for (unsigned i = 0; i < seeds.size(); ++i) {
            bool dust = i >= 150;
            float width = dust ? 140.f : 540.f;
            vec3 delta = (fract(seeds[i] - camera / width) - .5f) * width;
            float dist = length(delta);
            if (dist < 12 || dist > width * .49f || dot(delta, forward) < dist * .5f) continue;
            float fade = glm::smoothstep(12.f, 50.f, dist)
                       * (1 - glm::smoothstep(.36f, .49f, dist / width));
            if (dust) {
                vec3 p = camera + delta;
                scene.debugLines.addLine(p, p + velocity * .013f, {.45f, .74f, 1, fade * .35f});
            } else {
                rock(i, camera + delta, fade * (.15f + seeds[i].x * seeds[i].x * 2.75f));
            }
        }
    }
};

struct Fleet {
    Model ship;
    MeshHandle plume;
    MaterialHandle plasma;

    Fleet(Renderer& renderer, const std::filesystem::path& assets) {
        ship = wyrm::assets::uploadModel(renderer, wyrm::assets::loadGlb(assets / "ship.glb")).objects;
        plume = renderer.createMesh(primitives::plane({1, 1}));
        plasma = luminous(renderer, {3, 4, 6},
            renderer.createTexture(assets / "exhaust.png", ImageColorSpace::SRGB,
                                   {.addressMode = TextureAddressMode::ClampToEdge}), true);
    }

    void draw(Scene& scene, const mat4& pose, float t, float thrust, bool traffic = false) const {
        float flutter = 1.f + .055f * std::sin(t * 23) + .034f * std::sin(t * 37);
        float tail = (traffic ? 18.f : 1.4f + 6.f * thrust) * flutter;
        put(scene, ship, pose, flutter);
        for (float side : {-1.f, 1.f}) {
            mat4 nozzle = pose * at({side * 2.3f, 0, 4.8f});
            vec3 pos = nozzle[3];
            vec3 eye = vec3(inverse(nozzle) * vec4(scene.camera.position, 1));
            float roll = std::atan2(-eye.x, eye.y);
            auto jet = nozzle * turn(roll, back) * at(back * (.5f * tail))
                     * turn(-glm::half_pi<float>(), up);
            jet = scale(jet, vec3(tail, 1, traffic ? 3.f : 1.8f));
            scene.objects.push_back({plume, plasma, jet, {}, {}, false, vec3(flutter)});
            if (!traffic) {
                scene.lighting.pointLights.push_back({pos + vec3(pose[2]) * .6f,
                    {.07f, .47f, 1.f}, (3.5f + thrust * 6) * flutter, 4.5f, 2.5f});
            }
        }
    }

    void traffic(Scene& scene, Convoy convoy, float time) const {
        auto d = vec(convoy.direction);
        if (dot(d, d) < .0001f) return;
        vec3 z = -normalize(d);
        auto x = normalize(cross(std::abs(z.y) < .995f ? up : right, z));
        mat4 pose = at(vec(convoy.position)) * mat4(mat3(x, cross(z, x), z));
        draw(scene, pose * size(.72f), time, 1, true);
    }
};

struct Landmarks {
    Model station;
    MeshHandle belt, orb, box, crystal, portal;
    MaterialHandle amber, cyan, alloy, solar, vortex, ice, reflection;
    SceneObject iceRings;

    Landmarks(Renderer& renderer, const std::filesystem::path& assets, const Sky& sky)
        : iceRings{renderer.createMesh(ringMesh(.81f, 1.12f, 192)), sky.rings.material} {
        station = wyrm::assets::uploadModel(renderer, wyrm::assets::loadGlb(assets / "station.glb")).objects;
        belt = renderer.createMesh(ringMesh(.977f, 1.f, 96));
        orb = renderer.createMesh(primitives::sphere(1, 48, 32));
        box = renderer.createMesh(primitives::box(vec3(1)));
        amber = luminous(renderer, {5, 1.8f, .26f});
        cyan = luminous(renderer, {.25f, 2, 4.5f});
        alloy = renderer.createMaterial({.baseColor = {.63f, .56f, .49f, 1}, .metallic = .48f});
        solar = renderer.createMaterial({.baseColor = {.02f, .072f, .18f, 1}, .roughness = .36f});
        vortex = luminous(renderer, vec3(2), renderer.createTexture(
            assets / "horizon.png", ImageColorSpace::SRGB));
        crystal = renderer.createMesh(crown());
        auto surface = renderer.createTexture(assets / "prism.png", ImageColorSpace::SRGB);
        ice = renderer.createMaterial({.metallic = .33f, .roughness = .18f,
            .emissive = vec3(.39f), .baseColorTexture = surface, .emissiveTexture = surface});
        portal = renderer.createMesh(primitives::plane({2, 2}));
        reflection = luminous(renderer, vec3(2), renderer.createTexture(
            assets / "reflection.png", ImageColorSpace::SRGB), true);
    }

    void mirrorBody(Scene& scene, const SceneEntity& e, float t) const {
        auto axis = at(vec(e.position)) * turn(-.42f, back) * turn(.17f, right) * size(e.radius);
        // Emission follows the signal itself. Its timing is evidence, not an ambient effect.
        float light = .15f + 1.43f * e.activity;
        for (float side : {-1.f, 1.f}) {
            auto half = axis * turn(side * t * .093f, up) * at(up * (.023f * side * e.activity));
            scene.objects.push_back({crystal, ice, scale(half, {1, side, 1}), {}, {}, false, vec3(light)});
            auto& ring = scene.objects.emplace_back(iceRings);
            ring.transform = axis * at(side * .117f * up) * size(.99f + side * .047f);
            ring.emissiveMultiplier = vec3(.19f, 1.08f, 2.28f) * light;
            ring.castShadow = false;
        }
        for (int i = 0; i < 19; ++i) {
            float a = 2.4f * i + t * .12f;
            auto p = axis * turn(a, up) * at({1.f + .14f * std::sin(i * 5.f), .28f * std::cos(3 * a), 0});
            p = p * turn(a * 3, back) * size(.08f + .055f * std::cos(i * 2.f));
            scene.objects.push_back({crystal, ice, p, {}, {}, false, vec3(1.4f * light)});
        }
        scene.objects.push_back({orb, cyan, scale(axis, {.56f, .07f, .56f}), {}, {}, false, vec3(light)});
        scene.lighting.pointLights.push_back({vec(e.position), {.06f, .63f, 1}, 30 * e.activity,
                                              e.radius, .52f * e.radius});
    }

    void passage(Scene& scene, const SceneEntity& e, float t) const {
        auto frame = at(vec(e.position)) * facing(scene.camera.position - vec(e.position))
                   * turn(-.16f, up) * size(e.radius);
        frame = scale(frame, {.82f, 1, 1.12f});
        float light = .68f + .24f * e.activity;
        scene.objects.push_back({portal, reflection, frame, {}, {}, false, vec3(light)});
        scene.objects.push_back({belt, cyan, frame * size(.89f), {}, {}, false, vec3(light)});
        for (int i = 0; i < 16; ++i) {
            float a = i * glm::pi<float>() / 8 + .13f * t;
            auto p = frame * turn(a, up) * at({.99f, .06f * std::cos(3 * a), 0})
                   * turn(1.24f, right) * turn(.21f, back);
            p = scale(p, {.091f, i % 4 == 0 ? .36f : .23f, .12f});
            scene.objects.push_back({crystal, ice, p});
        }
    }

    void draw(Scene& scene, const SceneEntity& e, float t, unsigned index, const Debris& debris) const {
        // A manual fly-through can put the chase camera inside a solid landmark.
        if (e.radius <= 0 || distance(vec(e.position), scene.camera.position) < e.radius) return;
        mat4 center = at(vec(e.position));
        float pulse = .72f + e.activity + .25f * std::sin(t * 3 + index);
        if (e.kind == EntityKind::Station) {
            // Different orbital planes, presenting the docking rings toward the inner routes.
            constexpr float heading[] = {.35f, .73f, -.35f, .22f};
            constexpr float tilt[] = {.74f, .79f, .64f, .6f};
            auto frame = center * turn(heading[index % 4], up) * turn(tilt[index % 4], right)
                       * turn(t * .071f + index, up) * size(.1f * e.radius);
            put(scene, station, frame, 1 + 2 * e.activity);
            auto beacon = index % 2 ? cyan : amber;
            // Running lights along the approach axis identify each terminal by rhythm.
            for (unsigned j = 0; j <= index % 3; ++j) {
                auto p = frame * at(up * (6.25f + .81f * j)) * size(.23f);
                scene.objects.push_back({orb, beacon, p, {}, {}, false, vec3(pulse)});
            }
            if (e.id == kEntityGravel) {
                // Ore caught in the mining station's outer handling orbit.
                for (unsigned i = 0; i < 8; ++i) {
                    auto chunk = frame * turn(.78f * i, up) * at({13, -2, 0})
                               * turn(.13f * t + i, back) * size(.68f + .37f * (i % 4));
                    scene.objects.push_back({debris.rocks[i % debris.rocks.size()], debris.basalt, chunk});
                }
            } else if (e.id == kEntityEmber) {
                for (int i = 0; i < 6; ++i) {
                    auto panel = frame * turn(glm::radians(60.f) * i, up) * at({12, 0, 0});
                    scene.objects.push_back({box, alloy, scale(panel, {6, .18f, .26f})});
                    for (float side : {-1.f, 1.f}) {
                        auto cell = panel * at(back * (side * .94f));
                        scene.objects.push_back({box, solar, scale(cell, {5, .09f, 1.5f})});
                    }
                }
            } else if (e.id == kEntityFarLamp) {
                scene.objects.push_back({box, alloy, scale(frame * at(8.f * up), {.16f, 6.f, .16f})});
                scene.objects.push_back({orb, cyan, frame * at(11.f * up) * size(.53f)});
                for (float d : {3.f, 5.f})
                    scene.objects.push_back({belt, cyan, frame * at((d + 5) * up) * size(d)});
            }
        } else if (e.kind == EntityKind::Anomaly) {
            // The optical axis follows the observer; the physical orbits keep moving.
            vec3 eye = scene.camera.position - vec(e.position);
            vec3 y = normalize(eye);
            vec3 x = normalize(cross(y, std::abs(y.y) < .995f ? up : right));
            auto frame = center * mat4(mat3(x, y, cross(x, y))) * size(e.radius);
            auto disk = frame * turn(.28f * t, up) * size(.78f);
            scene.objects.push_back({orb, vortex, disk, {}, {}, false, vec3(1 + e.activity)});
            for (int i = 0; i < 2; ++i) {
                auto plane = frame * turn(.24f * t + i, up) * turn(.41f + .45f * i, back)
                           * size(1 - i * .13f);
                scene.objects.push_back({belt, i ? amber : cyan, plane, {}, {}, false, vec3(pulse)});
            }
        } else if (e.id == kEntitySignal0) mirrorBody(scene, e, t);
        else if (e.id == kEntitySignal1) passage(scene, e, t);
    }
};

} // namespace

CameraFrame flightCamera(const FlightState& ship) {
    mat3 basis = mat3(orientation(ship));
    mat3 view = basis;
    vec3 offset = (ship.assist ? vec3(10, 11.2f, 20.5f) : vec3(0, 5, 22)) * ship.hullScale;
    if (ship.assist) {
        // Look past the starboard wing at the docking point, not through the hull.
        vec3 z = normalize(offset + back * kTargetAcquireRangeUnits);
        vec3 x = normalize(cross(up, z));
        view = basis * mat3(x, cross(z, x), z);
    }
    vec3 position = vec(ship.position) + basis * offset;
    return {xyz(position), xyz(-view[2]), xyz(view[0]), xyz(view[1])};
}

ScreenPoint projectToScreen(Vec3 worldPosition, const CameraFrame& camera) {
    vec3 delta = vec(worldPosition) - vec(camera.position);
    float depth = dot(delta, vec(camera.forward));
    float scale = 1.f / (std::max(.001f, std::abs(depth)) * std::tan(.5f * camera.verticalFovRadians));
    float x = dot(delta, vec(camera.right)) * scale / camera.aspect;
    float y = dot(delta, vec(camera.up)) * scale;
    return {(1 + x) * (.5f * kCanvasWidth), (1 - y) * (.5f * kCanvasHeight), depth,
            depth > 0 && std::abs(x) <= 1 && std::abs(y) <= 1};
}

struct Orbit::Impl {
    wyrm::graphics::Device& device;
    Renderer renderer;
    Sky sky;
    Debris debris;
    Fleet fleet;
    Landmarks landmarks;
    std::array<SceneEntity, 8> sector;
    Scene scene;

    Impl(wyrm::graphics::Device& gpu, const std::filesystem::path& assets)
        : device(gpu), renderer(gpu), sky(renderer, assets), debris(renderer, assets),
          fleet(renderer, assets), landmarks(renderer, assets, sky) {
        scene.sky.enabled = false;
        scene.camera.nearPlane = .5f;
        scene.camera.farPlane = 32000;
        renderer.setSettings({.ibl = false, .volume = false, .fog = false, .bloomThreshold = 1.12f,
                              .bloomIntensity = .27f, .aoRadius = .45f});
    }

    void render(const WorldState& world, bool menu) {
        scene.objects.clear();
        scene.debugLines.clear();
        scene.lighting.pointLights.clear();
        bool beyond = !menu && world.beyond;
        scene.lighting.ambientColor = beyond ? vec3(.12f, .087f, .23f) : vec3(.094f, .135f, .208f);
        scene.lighting.directional = beyond
            ? DirectionalLight{{-.28f, -.22f, 1}, {1, .6f, .77f}, 7, 16, .1f, 64, 1024}
            : DirectionalLight{-sun, {1, .83f, .64f}, 5.2f, 16, .1f, 64, 1024};
        float t = world.simulationTime;
        const auto& ship = world.ship;
        auto& camera = scene.camera;
        mat4 pose;
        float thrust;
        if (menu) {
            camera.position = {};
            camera.up = up;
            camera.target = {.14f * std::sin(.18f * t), .09f * std::sin(.23f * t), -16};
            camera.verticalFovRadians = glm::radians(54.f);
            pose = at({5.86f, -3.f + .14f * std::sin(.54f * t), -16.2f})
                 * turn(-.95f + .07f * std::sin(t * .24f), up)
                 * turn(.235f, right) * turn(.025f + .065f * std::sin(t * .41f), back);
            scene.lighting.pointLights.push_back({vec3(pose[3]) + vec3(8, 2, -4),
                {.27f, .56f, 1}, 70, 16});
            thrust = .49f;
        } else {
            const auto& view = world.camera;
            camera.position = vec(view.position);
            camera.target = camera.position + vec(view.forward) * (22.f * ship.hullScale);
            camera.up = vec(view.up);
            camera.verticalFovRadians = view.verticalFovRadians;
            mat4 heading = orientation(ship);
            float bank = std::clamp(-dot(vec(ship.velocity), vec3(heading[0])) * .006f, -.32f, .32f);
            pose = at(vec(ship.position)) * heading * turn(bank, back) * size(ship.hullScale);
            thrust = std::clamp(length(vec(ship.velocity)) / 90.f, 0.f, 1.f);
            for (unsigned i = 0; i < world.entities.size(); ++i) {
                const auto& entity = world.entities[i];
                if (entity.visible) landmarks.draw(scene, entity, t, i, debris);
            }
            for (const auto& convoy : world.convoys) fleet.traffic(scene, convoy, t);
        }
        // Glass centers a uniformly scaled 16:9 canvas. Keep its full field of
        // view, including when a narrower window provides extra space vertically.
        auto extent = device.extent();
        float aspect = float(extent.width) / float(extent.height);
        constexpr float canvasAspect = float(kCanvasWidth) / kCanvasHeight;
        if (aspect < canvasAspect)
            camera.verticalFovRadians = 2 * std::atan(std::tan(.5f * camera.verticalFovRadians)
                                                     * canvasAspect / aspect);
        sky.draw(scene, beyond);
        debris.draw(scene, t, menu, beyond, vec(ship.velocity));
        fleet.draw(scene, pose, t, thrust);
        renderer.renderFrame(scene);
    }
};

Orbit::Orbit(wyrm::graphics::Device& device, const std::filesystem::path& assetDirectory)
    : impl_(std::make_unique<Impl>(device, assetDirectory)) {}

Orbit::~Orbit() = default;

void Orbit::populateWorld(WorldState& world) {
    using enum EntityKind;
    impl_->sector = {{
        {kEntityQinghe, "青穗", Station, {-16, 6, -9}, {}, 10},
        {kEntityGravel, "砾港", Station, {-60, 48, -342}, {}, 10},
        {kEntityEmber, "烬环", Station, {290, -60, -380}, {}, 10},
        {kEntityFarLamp, "远灯", Station, {95, 114, 424}, {}, 10},
        {kEntitySignal0, "冰镜星", Signal, {}, {}, 10, false, false},
        {kEntitySignal1, "镜脊航口", Signal, {}, {}, 8, false, false},
        {kEntityAnomalyGate0, "异常入口", Anomaly, {}, {}, 8, false, false},
        {kEntityAnomalyGate1, "异常出口", Anomaly, {}, {}, 8, false, false}
    }};
    world.entities = impl_->sector;
    world.convoys = {};
    world.beyond = false;
}

void Orbit::render(const WorldState& world, Mode mode) {
    impl_->render(world, mode == Mode::Menu);
}

} // namespace yonder
