#include "game.hpp"
#include "sound.hpp"

#include <wyrm/core/input.hpp>
#include <wyrm/platform/desktop.hpp>
#include <wyrm/render2d.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string_view>

#include <glm/vec2.hpp>

#ifndef YONDER_ASSET_DIR
#define YONDER_ASSET_DIR "assets"
#endif

namespace {

using wyrm::core::InputState;
using wyrm::core::Key;
using wyrm::core::MouseButton;
using wyrm::platform::Desktop;
using wyrm::render2d::Font;
using wyrm::render2d::SpriteBatch;
using yonder::Action;
using yonder::InputFrame;
using yonder::Mode;
using yonder::WorldState;

constexpr float kStep = 1.0f / 60.0f;
constexpr int kNoMenuClick = -2;
constexpr std::array<std::string_view, 3> kGeneralHints{
    "Enter 交互", "X 扫描", "1–3 选择行动"
};

[[nodiscard]] Font loadChineseFont(wyrm::graphics::Device& device) {
    constexpr std::array paths{
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Medium.ttc",
        "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc"
    };
    for (const char* path : paths) {
        if (std::filesystem::exists(path)) return Font::load(device, path, 32.0f, 2);
    }
    throw std::runtime_error("需要安装 NotoSansCJK-Medium.ttc 或 NotoSansCJK-Regular.ttc");
}

[[nodiscard]] float logicalScale(wyrm::core::Extent2D framebuffer) {
    if (framebuffer.width == 0 || framebuffer.height == 0) return 1.0f;
    return std::min(static_cast<float>(framebuffer.width) / yonder::kCanvasWidth,
                    static_cast<float>(framebuffer.height) / yonder::kCanvasHeight);
}

[[nodiscard]] glm::vec2 toLogical(glm::vec2 pixel, wyrm::core::Extent2D framebuffer) {
    const float scale = logicalScale(framebuffer);
    const float offsetX = (static_cast<float>(framebuffer.width) - yonder::kCanvasWidth * scale) * 0.5f;
    const float offsetY = (static_cast<float>(framebuffer.height) - yonder::kCanvasHeight * scale) * 0.5f;
    return {(pixel.x - offsetX) / scale, (pixel.y - offsetY) / scale};
}

void setAction(InputFrame& out, Action action, bool down, bool pressed) {
    const auto index = static_cast<std::size_t>(action);
    out.down[index] = down;
    out.pressed[index] = pressed;
}

[[nodiscard]] InputFrame translateInput(const InputState& input, Mode mode,
                                        wyrm::core::Extent2D framebuffer) {
    InputFrame out;
    const bool inMenu = mode == Mode::Menu;
    const bool shift = input.keyDown(Key::LeftShift) || input.keyDown(Key::RightShift);
    const auto bind = [&](Action action, Key key) {
        setAction(out, action, input.keyDown(key), input.keyPressed(key));
    };

    bind(Action::Forward, Key::W);
    bind(Action::Reverse, Key::S);
    bind(Action::StrafeLeft, Key::Z);
    bind(Action::StrafeRight, Key::C);
    bind(Action::Rise, Key::R);
    bind(Action::Descend, Key::F);
    if (!inMenu) {
        bind(Action::PitchUp, Key::Up);
        bind(Action::PitchDown, Key::Down);
    }
    bind(Action::YawLeft, Key::A);
    bind(Action::YawRight, Key::D);
    bind(Action::RollLeft, Key::Q);
    bind(Action::RollRight, Key::E);
    bind(Action::Brake, Key::Space);
    bind(Action::ToggleAssist, Key::G);
    bind(Action::Interact, Key::Enter);
    bind(Action::Confirm, Key::Enter);
    bind(Action::Scan, Key::X);
    bind(Action::Option1, Key::Num1);
    bind(Action::Option2, Key::Num2);
    bind(Action::Option3, Key::Num3);
    bind(Action::Option4, Key::Num4);
    bind(Action::Back, Key::Escape);
    bind(Action::Restart, Key::Backspace);
    bind(Action::ToggleHelp, Key::H);

    const bool tabDown = input.keyDown(Key::Tab);
    const bool tabNextDown = tabDown && !shift;
    const bool tabPreviousDown = tabDown && shift;
    const bool menuPreviousDown = inMenu && input.keyDown(Key::Up);
    const bool menuNextDown = inMenu && input.keyDown(Key::Down);
    setAction(out, Action::SelectPrevious,
              input.keyDown(Key::V) || input.keyDown(Key::PageUp) || tabPreviousDown || menuPreviousDown,
              input.keyPressed(Key::V) || input.keyPressed(Key::PageUp) ||
                  input.keyPressed(Key::Tab, wyrm::core::Modifier::Shift) ||
                  (inMenu && input.keyPressed(Key::Up)));
    setAction(out, Action::SelectNext,
              input.keyDown(Key::B) || input.keyDown(Key::PageDown) || tabNextDown || menuNextDown,
              input.keyPressed(Key::B) || input.keyPressed(Key::PageDown) ||
                  input.keyPressed(Key::Tab, wyrm::core::Modifier::None) ||
                  (inMenu && input.keyPressed(Key::Down)));

    const auto pointer = toLogical(input.mousePosition(), framebuffer);
    const auto press = toLogical(input.mousePressPosition(MouseButton::Left), framebuffer);
    out.mouseX = pointer.x;
    out.mouseY = pointer.y;
    out.mousePressX = press.x;
    out.mousePressY = press.y;
    out.mouseDown = input.mouseDown(MouseButton::Left);
    out.mousePressed = input.mousePressed(MouseButton::Left);
    return out;
}

void resetMode(Mode mode) {
    switch (mode) {
        case Mode::Explore: yonder::resetExplore(); break;
        case Mode::Trade: yonder::resetTrade(); break;
        case Mode::Living: yonder::resetLiving(); break;
        case Mode::Anomaly: yonder::resetAnomaly(); break;
        case Mode::Menu: break;
    }
}

void updateMode(Mode mode, yonder::ModeContext& context) {
    switch (mode) {
        case Mode::Explore: yonder::updateExplore(context); break;
        case Mode::Trade: yonder::updateTrade(context); break;
        case Mode::Living: yonder::updateLiving(context); break;
        case Mode::Anomaly: yonder::updateAnomaly(context); break;
        case Mode::Menu: break;
    }
}

[[nodiscard]] Mode modeForChoice(int choice) {
    switch (choice) {
        case 1: return Mode::Trade;
        case 2: return Mode::Living;
        case 3: return Mode::Anomaly;
        default: return Mode::Explore;
    }
}

void initializeMode(Mode selected, WorldState& world, yonder::Orbit& orbit) {
    orbit.populateWorld(world);
    world.ship = {};
    world.selectedTargetIndex = 0;
    world.camera = yonder::flightCamera(world.ship);
    yonder::refreshTargetDistance(world);
    resetMode(selected);
}

void beginMode(Mode selected, WorldState& world, yonder::Orbit& orbit,
               yonder::HudFrame& hud, bool& controlsVisible) {
    initializeMode(selected, world, orbit);
    controlsVisible = true;
    hud = {};
    hud.mode = selected;
    hud.showControls = true;
    hud.hints = kGeneralHints;
}

[[nodiscard]] bool selectTargetAt(WorldState& world, float x, float y) {
    const auto hitNearest = [&](auto radiusFor, bool preferNear) {
        int bestIndex = -1;
        float bestDistanceSquared = std::numeric_limits<float>::infinity();
        float bestDepth = std::numeric_limits<float>::infinity();
        for (std::size_t i = 0; i < world.entities.size(); ++i) {
            const auto& entity = world.entities[i];
            if (!entity.visible || !entity.selectable) continue;
            const auto projected = yonder::projectToScreen(entity.position, world.camera);
            if (!projected.visible) continue;
            const float radiusPixels = radiusFor(entity, projected.depth);
            const float dx = projected.x - x;
            const float dy = projected.y - y;
            const float distanceSquared = dx * dx + dy * dy;
            const bool nearer = projected.depth < bestDepth ||
                                (projected.depth == bestDepth && distanceSquared < bestDistanceSquared);
            const bool closer = distanceSquared < bestDistanceSquared;
            if (distanceSquared <= radiusPixels * radiusPixels &&
                (preferNear ? nearer : closer)) {
                bestIndex = static_cast<int>(i);
                bestDistanceSquared = distanceSquared;
                bestDepth = projected.depth;
            }
        }
        return bestIndex;
    };
    // Small, nearer contact markers stay clickable inside a large lock ring.
    const int markerIndex = hitNearest([](const auto&, float) { return 20.0f; }, true);
    const int bestIndex = markerIndex >= 0 ? markerIndex : hitNearest([&](const auto& entity, float depth) {
        const float span = entity.id == yonder::kEntityEmber ? 1.55f : 1.16f;
        const float focal = yonder::kCanvasHeight * 0.5f /
                            std::tan(world.camera.verticalFovRadians * 0.5f);
        return std::clamp(span * entity.radius * focal / depth + 8.0f, 18.0f, 272.0f);
    }, false);
    if (bestIndex < 0) return false;
    world.selectedTargetIndex = bestIndex;
    yonder::refreshTargetDistance(world);
    return true;
}

void advanceGameStep(Mode& mode, int& menuChoice, WorldState& world, yonder::Orbit& orbit,
                     yonder::HudFrame& hud, bool& controlsVisible, InputFrame input,
                     int clickMenuChoice, float dt, bool& quit, yonder::Soundscape* sound) {
    yonder::advanceWorld(world, dt);
    if (mode == Mode::Menu) {
        if (input.wasPressed(Action::Back)) {
            quit = true;
            return;
        }
        if (clickMenuChoice != kNoMenuClick) {
            if (clickMenuChoice >= 0) {
                menuChoice = clickMenuChoice;
                mode = modeForChoice(menuChoice);
                beginMode(mode, world, orbit, hud, controlsVisible);
            }
            return;
        }
        if (input.wasPressed(Action::SelectPrevious)) menuChoice = (menuChoice + 3) % 4;
        if (input.wasPressed(Action::SelectNext)) menuChoice = (menuChoice + 1) % 4;
        if (input.wasPressed(Action::Option1)) menuChoice = 0;
        if (input.wasPressed(Action::Option2)) menuChoice = 1;
        if (input.wasPressed(Action::Option3)) menuChoice = 2;
        if (input.wasPressed(Action::Option4)) menuChoice = 3;
        if (input.wasPressed(Action::Confirm)) {
            mode = modeForChoice(menuChoice);
            beginMode(mode, world, orbit, hud, controlsVisible);
        }
        return;
    }

    if (input.wasPressed(Action::Back)) {
        mode = Mode::Menu;
        world.ship = {};
        orbit.populateWorld(world);
        world.selectedTargetIndex = 0;
        world.camera = yonder::flightCamera(world.ship);
        yonder::refreshTargetDistance(world);
        return;
    }
    if (input.wasPressed(Action::Restart)) {
        beginMode(mode, world, orbit, hud, controlsVisible);
        return;
    }
    if (input.wasPressed(Action::ToggleHelp)) controlsVisible = !controlsVisible;
    if (input.wasPressed(Action::SelectPrevious))
        static_cast<void>(yonder::cycleTarget(world, -1));
    if (input.wasPressed(Action::SelectNext))
        static_cast<void>(yonder::cycleTarget(world, 1));
    if (input.mousePressed)
        static_cast<void>(selectTargetAt(world, input.mousePressX, input.mousePressY));

    yonder::advanceFlight(world, input, dt);
    hud = {};
    hud.mode = mode;
    hud.showControls = controlsVisible;
    hud.hints = kGeneralHints;
    yonder::ModeContext context{dt, input, world, hud};
    updateMode(mode, context);
    hud.mode = mode;
    hud.showControls = controlsVisible;
    world.camera = yonder::flightCamera(world.ship);
    yonder::refreshTargetDistance(world);
    if (sound) sound->flight(context);
}

void renderFrame(Desktop& desktop, SpriteBatch& sprites, Font& font, yonder::Orbit& orbit,
                 const WorldState& world, Mode mode, const yonder::HudFrame& hud, int menuChoice) {
    orbit.render(world, mode);
    const auto framebuffer = desktop.window().framebufferExtent();
    const float scale = logicalScale(framebuffer);
    const glm::vec2 offset{
        (static_cast<float>(framebuffer.width) - yonder::kCanvasWidth * scale) * 0.5f,
        (static_cast<float>(framebuffer.height) - yonder::kCanvasHeight * scale) * 0.5f
    };
    sprites.begin();
    sprites.pushTransform(offset, 0.0f, glm::vec2(scale));
    yonder::drawHud(sprites, font, world, hud, menuChoice);
    sprites.popTransform();
    sprites.flush();
}

int screenshot(const std::filesystem::path& output) {
    wyrm::graphics::Device device({.extent = {yonder::kCanvasWidth, yonder::kCanvasHeight}});
    SpriteBatch sprites(device);
    Font font = loadChineseFont(device);
    yonder::Orbit orbit(device, YONDER_ASSET_DIR);
    WorldState world;
    orbit.populateWorld(world);
    world.camera = yonder::flightCamera(world.ship);
    world.simulationTime = 2.0f;
    orbit.render(world, Mode::Menu);
    sprites.begin();
    yonder::HudFrame hud;
    hud.mode = Mode::Menu;
    yonder::drawHud(sprites, font, world, hud, 0);
    sprites.flush();
    device.savePng(output);
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--screenshot")
            return screenshot(argv[2]);

        Desktop desktop({.window = {
            .extent = {1280, 720},
            .title = "YONDER — 视界逃逸"
        }});
        SpriteBatch sprites(desktop.device());
        Font font = loadChineseFont(desktop.device());
        yonder::Orbit orbit(desktop.device(), YONDER_ASSET_DIR);
        WorldState world;
        orbit.populateWorld(world);
        world.selectedTargetIndex = 0;
        world.camera = yonder::flightCamera(world.ship);
        yonder::refreshTargetDistance(world);

        InputState input;
        Mode mode = Mode::Menu;
        int menuChoice = 0;
        yonder::HudFrame hud;
        hud.mode = mode;
        bool controlsVisible = true;
        float accumulator = 0.0f;
        std::array<bool, yonder::kActionCount> queuedPressed{};
        bool queuedMousePress = false;
        float queuedMouseX = 0.0f;
        float queuedMouseY = 0.0f;
        int queuedMenuChoice = kNoMenuClick;
        bool quit = false;
        bool muted = false;
        std::optional<wyrm::audio::AudioDevice> device;
        std::optional<yonder::Soundscape> sound;
        try {
            device.emplace();
            if (device->isUsingDevice())
                sound.emplace(*device, std::filesystem::path(YONDER_ASSET_DIR) / "audio");
        } catch (const std::exception& error) {
            std::cerr << "音效不可用：" << error.what() << '\n';
        }

        while (!quit && desktop.nextFrame(input)) {
            if (sound && input.keyPressed(Key::M)) {
                muted = !muted;
                sound->setMuted(muted);
            }
            const auto framebuffer = desktop.window().framebufferExtent();
            const auto sampledInput = translateInput(input, mode, framebuffer);
            for (std::size_t i = 0; i < yonder::kActionCount; ++i)
                queuedPressed[i] = queuedPressed[i] || sampledInput.pressed[i];
            if (sampledInput.mousePressed) {
                queuedMousePress = true;
                queuedMouseX = sampledInput.mousePressX;
                queuedMouseY = sampledInput.mousePressY;
            }

            if (mode == Mode::Menu) {
                const auto delta = input.mouseDelta();
                if (delta.x != 0.0f || delta.y != 0.0f) {
                    const auto pointer = input.mousePosition();
                    const int hovered = yonder::menuHit(pointer.x, pointer.y,
                        static_cast<float>(framebuffer.width), static_cast<float>(framebuffer.height));
                    if (hovered >= 0) menuChoice = hovered;
                }
                if (input.mousePressed(MouseButton::Left)) {
                    const auto press = input.mousePressPosition(MouseButton::Left);
                    queuedMenuChoice = yonder::menuHit(press.x, press.y,
                        static_cast<float>(framebuffer.width), static_cast<float>(framebuffer.height));
                }
            }

            accumulator += desktop.deltaSeconds();
            while (accumulator >= kStep && !quit) {
                InputFrame stepInput = sampledInput;
                stepInput.pressed = queuedPressed;
                stepInput.mousePressed = queuedMousePress;
                stepInput.mousePressX = queuedMouseX;
                stepInput.mousePressY = queuedMouseY;
                queuedPressed.fill(false);
                queuedMousePress = false;

                const int clickMenuChoice = queuedMenuChoice;
                queuedMenuChoice = kNoMenuClick;

                const Mode modeBeforeStep = mode;
                advanceGameStep(mode, menuChoice, world, orbit, hud, controlsVisible,
                                stepInput, clickMenuChoice, kStep, quit, sound ? &*sound : nullptr);
                if (sound) {
                    if (modeBeforeStep != mode || (mode != Mode::Menu && stepInput.wasPressed(Action::Restart)))
                        sound->transition(mode, menuChoice);
                    else if (mode == Mode::Menu) sound->menu(menuChoice, kStep);
                }
                accumulator -= kStep;
                if (modeBeforeStep != mode) {
                    queuedPressed.fill(false);
                    queuedMousePress = false;
                    break;
                }
                if (mode != Mode::Menu) controlsVisible = hud.showControls;
                else {
                    hud = {};
                    hud.mode = Mode::Menu;
                }
            }

            if (mode != Mode::Menu) hud.showControls = controlsVisible;
            else hud.mode = Mode::Menu;
            hud.muted = muted;
            hud.audioUnavailable = !sound;
            renderFrame(desktop, sprites, font, orbit, world, mode, hud, menuChoice);
            desktop.present();
        }
        if (sound) sound->setMuted(true);
        desktop.drain();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "YONDER: " << error.what() << '\n';
        return 1;
    }
}
