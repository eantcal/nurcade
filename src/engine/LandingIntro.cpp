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
constexpr double kStepForwardSeconds = 5.0; // The passenger walks to the windscreen.
constexpr double kBrakingStart = 0.85; // Fraction of the flight.
constexpr double kMetresPerCell = 3.0;
constexpr double kPathStep = 0.1; // Cells between two points of the finished curve.

double eased(double fraction)
{
    const auto t = std::clamp(fraction, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

// A Catmull-Rom curve through the points, cut into pieces of equal length so that the speed is constant.
std::vector<std::array<double, 3>> smoothPath(const std::vector<std::array<double, 3>>& points, double pieceLength)
{
    constexpr int kSamples = 64; // Between two points.
    const auto at = [&points](std::size_t segment, double t, std::size_t axis) {
        const auto b = points[segment][axis];
        const auto c = points[segment + 1][axis];
        const auto a = segment > 0 ? points[segment - 1][axis] : 2.0 * b - c;
        const auto d = segment + 2 < points.size() ? points[segment + 2][axis] : 2.0 * c - b;
        return b + 0.5 * t * (c - a + t * (2.0 * a - 5.0 * b + 4.0 * c - d + t * (3.0 * (b - c) + d - a)));
    };
    std::vector<std::array<double, 3>> samples{ points.front() };
    std::vector<double> lengths{ 0.0 };
    for (std::size_t segment = 0; segment + 1 < points.size(); ++segment) {
        for (int i = 1; i <= kSamples; ++i) {
            const auto t = static_cast<double>(i) / kSamples;
            const std::array<double, 3> next{ at(segment, t, 0), at(segment, t, 1), at(segment, t, 2) };
            const auto& last = samples.back();
            lengths.push_back(lengths.back() + std::hypot(next[0] - last[0], next[1] - last[1], next[2] - last[2]));
            samples.push_back(next);
        }
    }
    const auto pieces = static_cast<std::size_t>(std::clamp(std::ceil(lengths.back() / pieceLength), 1.0, 20000.0));
    std::vector<std::array<double, 3>> result;
    result.reserve(pieces + 1);
    std::size_t next = 1;
    for (std::size_t piece = 0; piece <= pieces; ++piece) {
        const auto length = lengths.back() * static_cast<double>(piece) / static_cast<double>(pieces);
        while (next + 1 < lengths.size() && lengths[next] < length) {
            ++next;
        }
        const auto span = lengths[next] - lengths[next - 1];
        const auto t = span > 0.0 ? std::clamp((length - lengths[next - 1]) / span, 0.0, 1.0) : 0.0;
        auto& point = result.emplace_back();
        for (std::size_t axis = 0; axis < 3; ++axis) {
            point[axis] = std::lerp(samples[next - 1][axis], samples[next][axis], t);
        }
    }
    return result;
}

std::optional<std::array<double, 3>> readVector(const nlohmann::json& node, const std::array<const char*, 3>& names)
{
    std::array<double, 3> result{};
    for (std::size_t i = 0; i < names.size(); ++i) {
        const auto value = node.is_object() ? node.find(names[i]) : node.end();
        if (!node.is_object() || value == node.end() || !value->is_number() || !std::isfinite(value->get<double>())) {
            return std::nullopt;
        }
        result[i] = value->get<double>();
    }
    return result;
}

} // namespace

double LandingIntro::Approach::travelled(double moment) const noexcept
{
    // Slows down toward the end.
    const auto fraction = std::clamp(moment / seconds, 0.0, 1.0);
    const auto braking = std::max(0.0, fraction - kBrakingStart) / (1.0 - kBrakingStart);
    return (fraction - 0.5 * (1.0 - kBrakingStart) * braking * braking) / (0.5 + 0.5 * kBrakingStart);
}

LandingIntro::Vector LandingIntro::Approach::at(double moment) const noexcept
{
    const auto position = travelled(moment) * static_cast<double>(path.size() - 1);
    const auto index = std::min(static_cast<std::size_t>(position), path.size() - 2);
    Vector result{};
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i] = std::lerp(path[index][i], path[index + 1][i], position - static_cast<double>(index));
    }
    return result;
}

void LandingIntro::Approach::move()
{
    origin = at(elapsed);
    heading = std::atan2(target[2] - origin[2], target[0] - origin[0]);
    step = eased(elapsed / kStepForwardSeconds);
    pitch = dive * step;
}

const LandingIntro::Line* LandingIntro::line() const noexcept
{
    if (!flying()) {
        return nullptr;
    }
    for (const auto& line : m_approach->lines) {
        if (m_approach->elapsed >= line.start && m_approach->elapsed < line.end) {
            return &line;
        }
    }
    return nullptr;
}

const LandingIntro::Line* LandingIntro::startedLine() const noexcept
{
    const auto* current = line();
    return current && m_approach->previous < current->start ? current : nullptr;
}

LandingIntro::Vector LandingIntro::Approach::place(double forward, double height, double right) const
{
    const auto ahead = forward * std::cos(pitch) + height * std::sin(pitch);
    return { origin[0] + ahead * std::cos(heading) - right * std::sin(heading),
        origin[1] + height * std::cos(pitch) - forward * std::sin(pitch),
        origin[2] + ahead * std::sin(heading) + right * std::cos(heading) };
}

LandingIntro::Vector LandingIntro::inFlight(const Vector& point) const
{
    const auto x = point[0] - m_origin[0];
    const auto z = point[2] - m_origin[2];
    return m_approach->place(x * std::cos(m_heading) + z * std::sin(m_heading), point[1] - m_origin[1],
        z * std::cos(m_heading) - x * std::sin(m_heading));
}

std::optional<LandingIntro::Approach> LandingIntro::readApproach(
    const nlohmann::json& world, const WorldMap& map, const Player& player)
{
    const auto config = world.find("landingIntroApproach");
    if (config == world.end() || !config->is_object()) {
        return std::nullopt;
    }
    Approach result{ .camera = player };
    const Vector cell{ static_cast<double>(map.getCellDx()), static_cast<double>(map.getCellDy()), static_cast<double>(map.getCellDy()) };
    const auto scaled = [&cell](Vector value) {
        for (std::size_t i = 0; i < value.size(); ++i) {
            value[i] *= cell[i];
        }
        return value;
    };
    const auto path = config->find("path");
    if (path == config->end() || !path->is_array() || path->size() < 2 || path->size() > 200) {
        return std::nullopt;
    }
    for (const auto& node : *path) {
        const auto point = readVector(node, { "xCell", "heightCells", "yCell" });
        if (!point) {
            return std::nullopt;
        }
        result.path.push_back(scaled(*point));
    }
    result.path = smoothPath(result.path, kPathStep * cell[0]);
    if (const auto lines = config->find("lines"); lines != config->end() && lines->is_array()) {
        for (const auto& node : *lines) {
            if (node.is_object()) {
                result.lines.push_back({ readJsonDouble(node, "start", 0.0), readJsonDouble(node, "end", 0.0),
                    readJsonString(node, "speaker", ""), readJsonString(node, "text", ""), voiceFromName(readJsonString(node, "voice", "")) });
            }
        }
    }
    const auto eye = [&](const char* name) {
        const auto field = config->find(name);
        return field == config->end() ? std::nullopt : readVector(*field, { "forwardCells", "heightCells", "rightCells" });
    };
    const auto start = eye("eyeStart");
    const auto end = eye("eyeEnd");
    result.seconds = readJsonDouble(*config, "seconds", 0.0);
    result.dive = readJsonDouble(*config, "pitchDegrees", 0.0) * std::numbers::pi / 180.0;
    result.lookDown = readJsonDouble(*config, "lookDown", 0.0);
    if (!start || !end || !(result.seconds > 0.0) || !(std::abs(result.dive) < 0.8)) {
        return std::nullopt;
    }
    result.eyeStart = scaled(*start);
    result.eyeEnd = scaled(*end);
    return result;
}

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
    intro.m_metre = map.getCellDx() / kMetresPerCell;
    intro.m_origin = { model->x, map.modelBaseHeight(*model), model->y };
    intro.m_heading = (std::remainder(model->yawDegrees, 360.0) + 90.0) * std::numbers::pi / 180.0;
    intro.m_approach = readApproach(world, map, player);
    if (intro.m_approach) {
        intro.m_approach->target = intro.m_origin;
    }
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
    if (flying()) {
        if (m_dropshipAudio && m_approach->elapsed == 0.0) {
            play("effects/dropship/engine-cabin.ogg", 45, m_audioStop.get_token());
        }
        m_approach->previous = m_approach->elapsed > 0.0 ? m_approach->elapsed : -1.0;
        m_approach->elapsed += seconds;
        if (!flying()) {
            silence();
        }
        return true;
    }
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

void LandingIntro::measure(InstrumentReadings& readings) const
{
    using enum InstrumentReadings::Signal;
    constexpr double instant = 0.5; // Seconds.
    auto heading = m_heading;
    if (flying()) {
        const auto& flight = *m_approach;
        const auto from = flight.at(flight.elapsed - 0.5 * instant);
        const auto to = flight.at(flight.elapsed + 0.5 * instant);
        const auto unit = m_metre * instant;
        readings[Altitude] = (flight.origin[1] - m_origin[1] + m_descent) / m_metre;
        readings[Speed] = std::hypot(to[0] - from[0], to[2] - from[2]) / unit * 3.6;
        readings[Climb] = (to[1] - from[1]) / unit;
        readings[Pitch] = -flight.pitch * 180.0 / std::numbers::pi;
        readings[Power] = std::clamp(0.45 + readings[Speed] / 500.0, 0.0, 1.0);
        readings[Progress] = flight.travelled(flight.elapsed);
        readings[Ramp] = 0.0;
        heading = flight.heading;
    } else {
        readings[Altitude] = lift() / m_metre;
        readings[Speed] = 0.0;
        readings[Climb] = (m_descent * (eased(m_elapsed / kDescentSeconds) - eased((m_elapsed + instant) / kDescentSeconds))) / (m_metre * instant);
        readings[Pitch] = 0.0;
        readings[Power] = std::max(0.08, 0.6 * (1.0 - eased((m_elapsed - kDescentSeconds) / 2.0)));
        readings[Progress] = 1.0;
        readings[Ramp] = m_ramp ? eased((m_elapsed - kRampStart) / kRampSeconds) : 0.0;
    }
    readings[Heading] = 90.0 + heading * 180.0 / std::numbers::pi;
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
            const auto ground = map.groundHeightAt(sprite.x, sprite.y);
            if (std::hypot(sprite.x - model.x, sprite.y - model.y) < 3.0 * model.height && ground > map.modelBaseHeight(model)) {
                m_passengers->push_back({ index, sprite.x, sprite.y, sprite.facingRadians, sprite.verticalOffset,
                    sprite.verticalOffset + (sprite.followsGround ? ground : 0.0) });
            }
        }
    }
    if (!flying()) {
        setDown(sprites);
    }
    for (const auto& passenger : *m_passengers) {
        auto* sprite = sprites.get(passenger.spriteIndex);
        if (!sprite) {
            continue;
        }
        if (!flying()) {
            sprite->verticalOffset += lift();
            continue;
        }
        const auto [x, height, z] = inFlight({ passenger.x, passenger.height, passenger.y });
        sprite->x = x;
        sprite->y = z;
        sprite->facingRadians = passenger.facingRadians + m_approach->heading - m_heading;
        sprite->verticalOffset = height - (sprite->followsGround ? map.groundHeightAt(x, z) : 0.0);
    }
}

void LandingIntro::setDown(SpriteCollection& sprites) const
{
    for (const auto& passenger : m_passengers.value_or(std::vector<Passenger>{})) {
        if (auto* sprite = sprites.get(passenger.spriteIndex)) {
            sprite->x = passenger.x;
            sprite->y = passenger.y;
            sprite->facingRadians = passenger.facingRadians;
            sprite->verticalOffset = passenger.verticalOffset;
        }
    }
}

std::span<const ModelPose> LandingIntro::flightPose(const WorldMap& map)
{
    m_approach->move();
    // The matrix that takes every point where inFlight() does.
    ModelPose pose{ m_modelIndex };
    const auto zero = inFlight({});
    for (std::size_t axis = 0; axis < 3; ++axis) {
        Vector unit{};
        unit[axis] = 1.0;
        const auto moved = inFlight(unit);
        for (std::size_t i = 0; i < 3; ++i) {
            pose.transform[axis * 4 + i] = static_cast<float>(moved[i] - zero[i]);
            pose.transform[12 + i] = static_cast<float>(zero[i]);
        }
    }
    m_poses.assign(1, pose);
    for (const auto index : m_fittings) {
        pose.modelIndex = index;
        m_poses.push_back(pose);
    }
    if (m_ramp) {
        // Closed, on top of the movement of the hull.
        auto ramp = m_ramp->pose(m_ramp->closedAngle, 0.0f);
        const auto closed = ramp.transform;
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t row = 0; row < 4; ++row) {
                ramp.transform[column * 4 + row] = 0.0f;
                for (std::size_t i = 0; i < 4; ++i) {
                    ramp.transform[column * 4 + row] += pose.transform[i * 4 + row] * closed[column * 4 + i];
                }
            }
        }
        m_poses.push_back(ramp);
    }

    const auto step = m_approach->step;
    Vector eye{};
    for (std::size_t i = 0; i < eye.size(); ++i) {
        eye[i] = std::lerp(m_approach->eyeStart[i], m_approach->eyeEnd[i], step);
    }
    const auto [x, height, z] = m_approach->place(eye[0], eye[1], eye[2]);
    auto& camera = m_approach->camera;
    camera.setPos({ x, z });
    camera.faceDegrees(m_approach->heading * 180.0 / std::numbers::pi);
    camera.setSceneSlope(-static_cast<int>(std::lround(m_approach->lookDown * step * camera.getYProjRes())));
    camera.setCenterProj((height - map.groundHeightAt(x, z)) / map.getCellDy());
    return m_poses;
}

std::span<const ModelPose> LandingIntro::pose(const WorldMap& map)
{
    if (flying()) {
        return flightPose(map);
    }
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
