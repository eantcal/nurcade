// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Licensed under the MIT License. See COPYING file in the project root.

#include "LandingIntro.h"

#include "JsonFields.h"
#include "Lifts.h"
#include "SpriteCollection.h"
#include "WorldMap.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <string>

namespace {

constexpr double kDescentSeconds = 5.0;
constexpr double kRampStart = kDescentSeconds + 0.25;
constexpr double kRampSeconds = 1.65;
constexpr double kDurationWithRamp = kRampStart + kRampSeconds + 0.65;
constexpr double kDurationWithoutRamp = 6.5;

double eased(double fraction)
{
    const auto t = std::clamp(fraction, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

} // namespace

ModelPose LandingIntro::Ramp::pose(float angle, float lift) const noexcept
{
    const auto c = std::cos(angle);
    const auto s = std::sin(angle);
    const auto xz = (1 - c) * axisX * axisZ;
    ModelPose result{ modelIndex, {
        c + (1 - c) * axisX * axisX, s * axisZ, xz, 0,
        -s * axisZ, c, s * axisX, 0,
        xz, -s * axisX, c + (1 - c) * axisZ * axisZ, 0,
        0, 0, 0, 1
    } };
    // T(hinge) * R * T(-hinge) keeps the panel attached while it rotates.
    for (std::size_t i = 0; i < hinge.size(); ++i) {
        result.transform[12 + i] = hinge[i] - (result.transform[i] * hinge[0]
            + result.transform[4 + i] * hinge[1] + result.transform[8 + i] * hinge[2]);
    }
    result.transform[13] += lift;
    return result;
}

std::optional<LandingIntro> LandingIntro::create(
    const nlohmann::json& world, const WorldMap& map, const Player& player)
{
    const auto asset = readJsonString(world, "landingIntroModel", {});
    const auto& models = map.getModels();
    const auto find = [&](const std::string& name) {
        return std::find_if(models.begin(), models.end(), [&](const auto& entry) {
            return !name.empty() && entry.mesh->assetName == name;
        });
    };
    const auto model = find(asset);
    if (model == models.end()) {
        return std::nullopt;
    }
    LandingIntro intro(player, static_cast<std::size_t>(model - models.begin()));
    intro.m_descent = 2.0 * map.getCellDy();
    intro.m_dropshipAudio = asset == kDropshipAsset;
    intro.m_camera.setCenterProj(1.05);
    if (const auto fittings = world.find("landingIntroFittings"); fittings != world.end() && fittings->is_array()) {
        for (const auto& name : *fittings) {
            const auto part = name.is_string() ? find(name.get<std::string>()) : models.end();
            if (part != models.end() && part != model) {
                intro.m_fittings.push_back(static_cast<std::size_t>(part - models.begin()));
            }
        }
    }

    const auto config = world.find("landingIntroRamp");
    if (config == world.end() || !config->is_object()) {
        return intro;
    }
    const auto ramp = find(readJsonString(*config, "asset", {}));
    const auto hinge = config->find("hinge");
    if (ramp != models.end() && ramp != model && hinge != config->end() && hinge->is_object()) {
        const auto height = readJsonDouble(*hinge, "heightFraction", -1.0);
        const auto forward = readJsonDouble(*hinge, "forwardFraction", 0.0);
        const auto degrees = readJsonDouble(*hinge, "closedDegrees", 0.0);
        if (height >= 0.0 && height <= 1.0 && std::isfinite(forward) && degrees > 0.0 && degrees <= 180.0) {
            const auto yaw = std::remainder(ramp->yawDegrees, 360.0) * std::numbers::pi / 180.0;
            const auto distance = forward * ramp->height;
            const auto ground = map.modelBaseHeight(*ramp);
            intro.m_ramp = Ramp{ static_cast<std::size_t>(ramp - models.begin()), {
                static_cast<float>(ramp->x - std::sin(yaw) * distance),
                static_cast<float>(ground + height * ramp->height),
                static_cast<float>(ramp->y + std::cos(yaw) * distance) },
                static_cast<float>(std::cos(yaw)), static_cast<float>(std::sin(yaw)),
                static_cast<float>(degrees * std::numbers::pi / 180.0) };
        }
    }
    if (const auto camera = config->find("camera"); camera != config->end() && camera->is_object()) {
        const auto start = readPlayerStart(*camera, {});
        if (start.xCell >= 0.0 && start.xCell < map.getColCount()
            && start.yCell >= 0.0 && start.yCell < map.getRowCount()) {
            intro.m_camera.setPos({ start.xCell * map.getCellDx(), start.yCell * map.getCellDy() });
            intro.m_camera.faceDegrees(start.facingDegrees);
        }
    }
    return intro;
}

bool LandingIntro::advance(double seconds, const PlaySound& play)
{
    const auto previous = m_elapsed;
    m_elapsed += seconds;
    if (m_dropshipAudio) {
        const auto reached = [&](double moment) { return previous < moment && m_elapsed >= moment; };
        const auto stop = m_audioStop.get_token();
        if (previous == 0.0) {
            play("effects/dropship/engine-descent.wav", 68, stop);
        }
        if (reached(kDescentSeconds)) {
            play("effects/dropship/touchdown.ogg", 83, stop);
        }
        if (m_ramp && reached(kRampStart)) {
            play("effects/dropship/hatch-opening.ogg", 67, stop);
        }
    }
    return m_elapsed < (m_ramp ? kDurationWithRamp : kDurationWithoutRamp);
}

void LandingIntro::silence()
{
    m_audioStop.request_stop();
    m_audioStop = std::stop_source{};
}

double LandingIntro::lift() const noexcept
{
    return m_descent * (1.0 - eased(m_elapsed / kDescentSeconds));
}

void LandingIntro::carry(SpriteCollection& sprites, const WorldMap& map)
{
    if (!m_passengers) {
        m_passengers.emplace();
        const auto& model = map.getModels()[m_modelIndex];
        for (std::size_t index = 0; index < sprites.all().size(); ++index) {
            const auto& sprite = *sprites.get(index);
            if (std::hypot(sprite.x - model.x, sprite.y - model.y) < 3.0 * model.height
                && map.groundHeightAt(sprite.x, sprite.y) > map.modelBaseHeight(model)) {
                m_passengers->push_back({ index, sprite.verticalOffset });
            }
        }
    }
    for (const auto& [index, offset] : *m_passengers) {
        if (auto* sprite = sprites.get(index)) {
            sprite->verticalOffset = offset + lift();
        }
    }
}

void LandingIntro::setDown(SpriteCollection& sprites) const
{
    for (const auto& [index, offset] : m_passengers.value_or(std::vector<Passenger>{})) {
        if (auto* sprite = sprites.get(index)) {
            sprite->verticalOffset = offset;
        }
    }
}

std::span<const ModelPose> LandingIntro::pose()
{
    const auto remaining = 1.0 - eased(m_elapsed / kDescentSeconds);
    const auto lift = static_cast<float>(this->lift());
    m_camera.setSlope(static_cast<int>(std::lround(0.52 * remaining * m_camera.getYProjRes())));
    m_poses.clear();
    if (lift > 0.0f) {
        m_poses.push_back({ m_modelIndex });
        for (const auto index : m_fittings) {
            m_poses.push_back({ index });
        }
        for (auto& pose : m_poses) {
            pose.transform[13] = lift;
        }
    }
    if (m_ramp && m_elapsed < kRampStart + kRampSeconds) {
        const auto open = eased((m_elapsed - kRampStart) / kRampSeconds);
        m_poses.push_back(m_ramp->pose(static_cast<float>((1.0 - open) * m_ramp->closedAngle), lift));
    }
    return m_poses;
}
