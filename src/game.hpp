#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <memory>
#include <span>
#include <string_view>

namespace wyrm::graphics {
class Device;
}
namespace wyrm::render2d {
class Font;
class SpriteBatch;
}

namespace yonder {

inline constexpr int kCanvasWidth = 1280;
inline constexpr int kCanvasHeight = 720;
// Abstract simulation units; the UI labels distances and speeds as u and u/s.
inline constexpr float kShipLengthUnits = 10.0f;
inline constexpr float kDockingRangeUnits = 30.0f;
inline constexpr float kTargetAcquireRangeUnits = 24.0f;
// Suggested sector extent, not a hard flight boundary.
inline constexpr float kSectorHalfExtentUnits = 1600.0f;
inline constexpr std::string_view kEntityQinghe = "qinghe";
inline constexpr std::string_view kEntityGravel = "gravel";
inline constexpr std::string_view kEntityEmber = "ember";
inline constexpr std::string_view kEntityFarLamp = "far-lamp";
inline constexpr std::string_view kEntitySignal0 = "signal_0";
inline constexpr std::string_view kEntitySignal1 = "signal_1";
inline constexpr std::string_view kEntityAnomalyGate0 = "anomaly_gate_0";
inline constexpr std::string_view kEntityAnomalyGate1 = "anomaly_gate_1";

enum class Mode : std::uint8_t { Menu, Explore, Trade, Living, Anomaly };

enum class Action : std::uint8_t {
    Forward,
    Reverse,
    StrafeLeft,
    StrafeRight,
    Rise,
    Descend,
    PitchUp,
    PitchDown,
    YawLeft,
    YawRight,
    RollLeft,
    RollRight,
    Brake,
    ToggleAssist,
    SelectPrevious,
    SelectNext,
    Interact,
    Scan,
    Option1,
    Option2,
    Option3,
    Option4,
    Confirm,
    Back,
    Restart,
    ToggleHelp,
    Count
};

inline constexpr std::size_t kActionCount = static_cast<std::size_t>(Action::Count);

struct InputFrame {
    std::array<bool, kActionCount> down{};
    std::array<bool, kActionCount> pressed{};
    // Mouse positions are top-left logical canvas pixels; press coords are latched on the edge.
    float mouseX{};
    float mouseY{};
    float mousePressX{};
    float mousePressY{};
    bool mouseDown{};
    bool mousePressed{};

    [[nodiscard]] bool isDown(Action action) const {
        return down[static_cast<std::size_t>(action)];
    }
    [[nodiscard]] bool wasPressed(Action action) const {
        return pressed[static_cast<std::size_t>(action)];
    }
};

struct Vec3 {
    float x{};
    float y{};
    float z{};
};

struct FlightState {
    Vec3 position{};
    Vec3 velocity{};
    float yaw{};
    float pitch{};
    float roll{};
    float hullScale{1.0f};
    float thrustMultiplier{1.0f};
    bool assist{};
    float driveLoad{};
    float brakeLoad{};
};

enum class EntityKind : std::uint8_t { Planet, Moon, Station, Signal, Anomaly, Other };

struct SceneEntity {
    std::string_view id;
    std::string_view label;
    EntityKind kind{EntityKind::Other};
    Vec3 position{};
    Vec3 velocity{};
    float radius{};
    bool visible{true};
    bool selectable{true};
    float activity{}; // 0..1 visual emphasis controlled by the active mode.
};

struct Convoy {
    Vec3 position{};
    Vec3 direction{0.0f, 0.0f, -1.0f};
};

// Camera basis is right-handed: +Y up, +X right, forward points into the view.
// projectToScreen returns logical canvas pixels and signed forward depth
// (positive in front of the camera, negative behind it).
struct CameraFrame {
    Vec3 position{};
    Vec3 forward{0.0f, 0.0f, -1.0f};
    Vec3 right{1.0f, 0.0f, 0.0f};
    Vec3 up{0.0f, 1.0f, 0.0f};
    float verticalFovRadians{1.012291f}; // 58 degrees
    float aspect{16.0f / 9.0f};
};

struct ScreenPoint {
    float x{};
    float y{};
    float depth{};
    bool visible{};
};

[[nodiscard]] ScreenPoint projectToScreen(Vec3 worldPosition, const CameraFrame& camera);
[[nodiscard]] CameraFrame flightCamera(const FlightState& ship);

struct WorldState {
    FlightState ship{};
    std::span<SceneEntity> entities{};
    std::span<const Convoy> convoys{};
    CameraFrame camera{};
    float simulationTime{};
    int selectedTargetIndex{-1};
    float targetDistance{std::numeric_limits<float>::infinity()}; // Current target distance in u.
    bool beyond{};
};

void advanceFlight(WorldState& world, const InputFrame& input, float dt);
void advanceWorld(WorldState& world, float dt);
void refreshTargetDistance(WorldState& world);
[[nodiscard]] bool cycleTarget(WorldState& world, int direction);

class Orbit {
public:
    Orbit(wyrm::graphics::Device& device, const std::filesystem::path& assetDirectory);
    ~Orbit();

    Orbit(const Orbit&) = delete;
    Orbit& operator=(const Orbit&) = delete;

    void populateWorld(WorldState& world);
    void render(const WorldState& world, Mode mode);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct HudRow {
    std::string_view key;
    std::string_view value;
};

struct HudFrame {
    Mode mode{Mode::Menu};
    std::string_view title;
    std::string_view line1;
    std::string_view line2;
    std::span<const HudRow> rows{}; // Optional mode-specific key/value instrument panel.
    std::span<const std::string_view> hints{}; // Optional compact action hints.
    float progress{-1.0f}; // Negative hides the progress bar.
    bool showControls{};
    bool muted{};
    bool audioUnavailable{};
};

enum class Cue { None, Select, Enter, Lock, Dock, Accept, Reject, Cargo, Pulse,
                 Record, Loss, Return, Zero, Cross, Impulse, Release };

// One fixed step. Player actions and independent world events can coincide.
struct Feedback {
    Cue action{};
    Cue event{};
    int docked{-1};
    float field{};
    bool dimPulse{};
    bool autonomous{};
};

struct ModeContext {
    float dt{};
    const InputFrame& input;
    WorldState& world;
    HudFrame& hud;
    Feedback feedback{};
};

// Each mode owns its private rules/state in its source file. resetX() is called
// on entry or restart; updateX() runs once per fixed simulation step. Modes may
// update SceneEntity visibility, selectability, activity, position, and velocity;
// the shell advances entity velocity and cycles only visible/selectable entities.
// hullScale and thrustMultiplier are the only shared refit hooks for the ship.
void resetExplore();
void updateExplore(ModeContext& context);
void resetTrade();
void updateTrade(ModeContext& context);
void resetLiving();
void updateLiving(ModeContext& context);
void resetAnomaly();
void updateAnomaly(ModeContext& context);

[[nodiscard]] int menuHit(float x, float y, float width, float height);
void drawHud(wyrm::render2d::SpriteBatch& batch, wyrm::render2d::Font& font,
             const WorldState& world, const HudFrame& hud, int menuChoice);

} // namespace yonder
