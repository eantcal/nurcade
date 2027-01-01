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
constexpr double kBrakingStart = 0.85; // Fraction of the flight.
constexpr double kMetresPerCell = 3.0;
constexpr double kPathStep = 0.1; // Cells between two points of the finished curve.
constexpr double kDarkSeconds = 1.8; // After the crash.
constexpr double kWakingSeconds = 3.0;
constexpr double kFadeSeconds = 1.4; // At the end of the aftermath.
constexpr double kFireSeconds = 12.0; // Length of its sound.
constexpr double kEyeCells = 0.5; // Height of the player who watches the ship leave.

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

std::vector<std::size_t> readModels(const nlohmann::json& node, const char* name, const WorldMap& map)
{
    std::vector<std::size_t> result;
    if (const auto names = node.find(name); names != node.end() && names->is_array()) {
        const auto& models = map.getModels();
        for (std::size_t index = 0; index < models.size(); ++index) {
            if (std::find(names->begin(), names->end(), models[index].mesh->assetName) != names->end()) {
                result.push_back(index);
            }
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
    if (crash) {
        return fraction;
    }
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
    step = eased(elapsed / walk);
    pitch = dive * step;
    if (!crash && !car) {
        return;
    }
    // It points along the curve, not at the landing place.
    const auto before = at(elapsed - 0.4);
    const auto after = at(elapsed + 0.4);
    heading = std::atan2(after[2] - before[2], after[0] - before[0]);
    if (car) {
        // The hands turn before the car does, and they are never still.
        const auto from = at(elapsed + 0.3);
        const auto to = at(elapsed + 0.9);
        const auto bend = std::remainder(std::atan2(to[2] - from[2], to[0] - from[0]) - heading, 2.0 * std::numbers::pi);
        steering = (elapsed + 0.9 < seconds ? std::clamp(1.8 * bend, -0.42, 0.42) : 0.0)
            + 0.018 * std::sin(elapsed * 1.7) + 0.010 * std::sin(elapsed * 4.3);
    }
    shake = car ? 0.06 * std::min(1.0, (seconds - elapsed) / 4.0) : 0.03;
    if (car || elapsed < crash->hit) {
        return;
    }
    const auto since = elapsed - crash->hit;
    const auto fall = eased(since / 3.0);
    const auto swing = std::min(1.0, since / 0.6) * (1.0 - 0.5 * fall);
    pitch += crash->dive * fall;
    roll = crash->roll * (eased(since / 1.2) + 0.45 * std::sin(since * 2.7) * swing);
    heading += 0.12 * std::sin(since * 2.1) * swing;
    shake = 0.25 + 0.75 * std::exp(-1.5 * since);
}

const std::vector<LandingIntro::Line>* LandingIntro::lines() const noexcept
{
    return flying() ? &m_approach->lines : m_aftermath ? &m_aftermath->lines : m_departure ? &m_departure->lines : nullptr;
}

const LandingIntro::Line* LandingIntro::line() const noexcept
{
    if (const auto* spoken = lines()) {
        const auto now = flying() ? m_approach->elapsed : m_elapsed;
        for (const auto& line : *spoken) {
            if (now >= line.start && now < line.end) {
                return &line;
            }
        }
    }
    return nullptr;
}

double LandingIntro::roll() const noexcept
{
    if (flying()) {
        const auto& flight = *m_approach;
        return flight.roll + 0.035 * flight.shake * std::sin(flight.elapsed * 41.0);
    }
    return m_aftermath ? m_aftermath->roll * (1.0 - eased((m_elapsed - kDarkSeconds) / 6.0)) : 0.0;
}

LandingIntro::Veil LandingIntro::veil() const noexcept
{
    if (flying()) {
        const auto& flight = *m_approach;
        if (flight.car) {
            const auto dark = std::min(flight.elapsed, flight.seconds - flight.elapsed) / kFadeSeconds;
            return { {}, 1.0 - eased(dark) };
        }
        if (flight.crash && flight.elapsed >= flight.crash->hit) {
            return { { 255, 214, 160 }, std::exp(-(flight.elapsed - flight.crash->hit) / 0.3) };
        }
        return {};
    }
    if (drives()) {
        return { {}, 1.0 };
    }
    if (m_departure) {
        return { {}, eased((m_elapsed - takeOff() - m_departure->seconds + kFadeSeconds) / kFadeSeconds) };
    }
    if (!m_aftermath) {
        return {};
    }
    const auto waking = 1.0 - eased((m_elapsed - kDarkSeconds) / kWakingSeconds);
    const auto leaving = eased((m_elapsed - m_aftermath->seconds + kFadeSeconds) / kFadeSeconds);
    return { {}, std::max(waking, leaving) };
}

const LandingIntro::Line* LandingIntro::startedLine() const noexcept
{
    const auto* current = line();
    return current && (flying() ? m_approach->previous : m_previous) < current->start ? current : nullptr;
}

LandingIntro::Vector LandingIntro::Approach::place(double forward, double height, double right) const
{
    const auto up = height * std::cos(roll) - right * std::sin(roll);
    const auto side = right * std::cos(roll) + height * std::sin(roll);
    const auto ahead = forward * std::cos(pitch) + up * std::sin(pitch);
    return { origin[0] + ahead * std::cos(heading) - side * std::sin(heading),
        origin[1] + up * std::cos(pitch) - forward * std::sin(pitch),
        origin[2] + ahead * std::sin(heading) + side * std::cos(heading) };
}

LandingIntro::Vector LandingIntro::inFlight(const Vector& point) const
{
    const auto x = point[0] - m_origin[0];
    const auto z = point[2] - m_origin[2];
    return m_approach->place(x * std::cos(m_heading) + z * std::sin(m_heading), point[1] - m_origin[1],
        z * std::cos(m_heading) - x * std::sin(m_heading));
}

std::vector<LandingIntro::Line> LandingIntro::readLines(const nlohmann::json& config)
{
    std::vector<Line> result;
    if (const auto lines = config.find("lines"); lines != config.end() && lines->is_array()) {
        for (const auto& node : *lines) {
            if (node.is_object()) {
                result.push_back({ readJsonDouble(node, "start", 0.0), readJsonDouble(node, "end", 0.0),
                    readJsonString(node, "speaker", ""), readJsonString(node, "text", ""), voiceFromName(readJsonString(node, "voice", "")) });
            }
        }
    }
    return result;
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
    result.car = readJsonString(*config, "vehicle", {}) == "car";
    result.hidden = readModels(*config, "hidden", map);
    if (const auto wheel = config->find("steeringWheel"); wheel != config->end() && wheel->is_object()) {
        const auto name = readJsonString(*wheel, "asset", {});
        const auto& models = map.getModels();
        const auto model = std::find_if(models.begin(), models.end(), [&](const auto& entry) { return entry.mesh->assetName == name; });
        const auto hub = readVector(*wheel, { "forwardCells", "heightCells", "rightCells" });
        if (model != models.end() && hub) {
            result.wheel = SteeringWheel{ static_cast<std::size_t>(model - models.begin()), scaled(*hub),
                readJsonDouble(*wheel, "tiltDegrees", 0.0) * std::numbers::pi / 180.0 };
        }
    }
    result.path = smoothPath(result.path, kPathStep * cell[0]);
    result.lines = readLines(*config);
    const auto eye = [&](const char* name) {
        const auto field = config->find(name);
        return field == config->end() ? std::nullopt : readVector(*field, { "forwardCells", "heightCells", "rightCells" });
    };
    const auto start = eye("eyeStart");
    const auto end = eye("eyeEnd");
    result.seconds = readJsonDouble(*config, "seconds", 0.0);
    result.dive = readJsonDouble(*config, "pitchDegrees", 0.0) * std::numbers::pi / 180.0;
    result.lookDown = readJsonDouble(*config, "lookDown", 0.0);
    result.walk = readJsonDouble(*config, "walkSeconds", result.walk);
    if (!start || !end || !(result.seconds > 0.0) || !(result.walk > 0.0) || !(std::abs(result.dive) < 0.8)) {
        return std::nullopt;
    }
    result.eyeStart = scaled(*start);
    result.eyeEnd = scaled(*end);
    return result;
}

void LandingIntro::readCrash(const nlohmann::json& world, const WorldMap& map)
{
    const auto config = world.at("landingIntroApproach").find("crash");
    if (config == world.at("landingIntroApproach").end() || !config->is_object()) {
        return;
    }
    constexpr double radians = std::numbers::pi / 180.0;
    Crash crash;
    crash.hit = readJsonDouble(*config, "hitSeconds", -1.0);
    crash.dive = readJsonDouble(*config, "pitchDegrees", 0.0) * radians;
    crash.roll = readJsonDouble(*config, "rollDegrees", 0.0) * radians;
    if (!(crash.hit > 0.0 && crash.hit < m_approach->seconds && std::abs(crash.dive) < 0.8 && std::abs(crash.roll) < 0.8)) {
        return;
    }
    const auto find = [&models = map.getModels()](const std::string& name) -> std::optional<std::size_t> {
        for (std::size_t index = 0; index < models.size(); ++index) {
            if (!name.empty() && models[index].mesh->assetName == name) {
                return index;
            }
        }
        return std::nullopt;
    };
    crash.missile = find(readJsonString(*config, "missile", {}));
    crash.warning = std::clamp(readJsonDouble(*config, "missileSeconds", crash.warning), 0.5, crash.hit);
    if (const auto from = config->find("missileFrom"); from != config->end()) {
        crash.from = readVector(*from, { "forwardCells", "heightCells", "rightCells" }).value_or(crash.from);
    }
    m_approach->crash = crash;
    m_ground = map.groundHeightAt(m_origin[0], m_origin[2]);

    const auto after = world.find("landingIntroAftermath");
    if (after == world.end() || !after->is_object()) {
        return;
    }
    Aftermath result;
    result.seconds = readJsonDouble(*after, "seconds", 0.0);
    const auto camera = after->find("camera");
    if (!(result.seconds > 0.0) || camera == after->end() || !camera->is_object()) {
        return;
    }
    const auto place = readPlayerStart(*camera, {});
    m_camera.setPos({ place.xCell * map.getCellDx(), place.yCell * map.getCellDy() });
    m_camera.faceDegrees(place.facingDegrees);
    result.heightStart = readJsonDouble(*camera, "heightStartCells", 0.15);
    result.heightEnd = readJsonDouble(*camera, "heightEndCells", 0.4);
    result.roll = readJsonDouble(*camera, "rollDegrees", 0.0) * radians;
    result.lookDown = readJsonDouble(*camera, "lookDown", 0.0);
    result.lines = readLines(*after);
    m_approach->hidden = readModels(*after, "wreckage", map);
    if (const auto speaker = after->find("speaker"); speaker != after->end() && speaker->is_object()) {
        result.speaker = std::array{ readJsonDouble(*speaker, "xCell", 0.0) * map.getCellDx(),
            readJsonDouble(*speaker, "yCell", 0.0) * map.getCellDy() };
        result.death = readJsonDouble(*speaker, "deathSeconds", result.seconds);
    }
    m_aftermath = std::move(result);
}

void LandingIntro::readDeparture(const nlohmann::json& world, const WorldMap& map)
{
    const auto config = world.find("landingIntroDeparture");
    if (config == world.end() || !config->is_object() || crashes() || drives()) {
        return;
    }
    Departure result;
    result.hold = readJsonDouble(*config, "holdSeconds", 0.0);
    result.seconds = readJsonDouble(*config, "seconds", 0.0);
    result.sound = readJsonString(*config, "sound", "effects/dropship/engine-descent.wav");
    result.lines = readLines(*config);
    const auto ground = map.groundHeightAt(m_origin[0], m_origin[2]);
    std::vector<Vector> points{ { m_origin[0], ground, m_origin[2] } };
    const auto path = config->find("path");
    if (path == config->end() || !path->is_array() || path->empty() || path->size() > 200
        || !(result.seconds > 0.0) || !(result.hold >= 0.0)) {
        return;
    }
    for (const auto& node : *path) {
        const auto point = readVector(node, { "xCell", "heightCells", "yCell" });
        if (!point) {
            return;
        }
        points.push_back({ (*point)[0] * map.getCellDx(), (*point)[1] * map.getCellDy(), (*point)[2] * map.getCellDy() });
    }
    result.path = smoothPath(points, kPathStep * map.getCellDx());
    if (const auto walker = config->find("walker"); walker != config->end() && walker->is_object()) {
        Walker person;
        person.start = readJsonDouble(*walker, "startSeconds", 0.0);
        person.speed = readJsonDouble(*walker, "cellsPerSecond", 0.0) * map.getCellDx();
        std::vector<Vector> steps;
        if (const auto nodes = walker->find("path"); nodes != walker->end() && nodes->is_array() && nodes->size() <= 200) {
            for (const auto& node : *nodes) {
                if (const auto point = readVector(node, { "xCell", "heightCells", "yCell" })) {
                    steps.push_back({ (*point)[0] * map.getCellDx(), (*point)[1] * map.getCellDy(), (*point)[2] * map.getCellDy() });
                }
            }
        }
        const auto rest = walker->find("sprite");
        if (steps.size() >= 2 && person.speed > 0.0 && rest != walker->end() && rest->is_object()) {
            person.rest = { readJsonDouble(*rest, "xCell", 0.0) * map.getCellDx(), readJsonDouble(*rest, "yCell", 0.0) * map.getCellDy() };
            person.path = smoothPath(steps, kPathStep * map.getCellDx());
            result.walker = std::move(person);
        }
    }
    m_rise = ground - m_origin[1];
    m_ground = ground;
    m_approach->target = points.front();
    m_departure = std::move(result);
}

double LandingIntro::takeOff() const noexcept
{
    return (m_ramp ? kRampStart + 2.0 * kRampSeconds : kDescentSeconds) + m_departure->hold;
}

void LandingIntro::moveAway()
{
    const auto& path = m_departure->path;
    const auto at = [&](double seconds) {
        // It gathers speed all the way.
        const auto fraction = std::clamp(seconds / m_departure->seconds, 0.0, 1.0);
        const auto position = fraction * fraction * static_cast<double>(path.size() - 1);
        const auto index = std::min(static_cast<std::size_t>(position), path.size() - 2);
        Vector result{};
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = std::lerp(path[index][i], path[index + 1][i], position - static_cast<double>(index));
        }
        return result;
    };
    auto& flight = *m_approach;
    const auto now = m_elapsed - takeOff();
    const auto before = at(now - 0.3);
    const auto after = at(now + 0.3);
    flight.origin = at(now);
    const auto level = std::hypot(after[0] - before[0], after[2] - before[2]);
    const auto turn = level > 0.0
        ? std::remainder(std::atan2(after[2] - before[2], after[0] - before[0]) - m_heading, 2.0 * std::numbers::pi) : 0.0;
    // First straight up, then toward where it goes. It leans into the turn.
    const auto progress = std::clamp(now / (0.6 * m_departure->seconds), 0.0, 1.0);
    flight.heading = m_heading + turn * eased(progress);
    flight.roll = std::clamp(turn, -1.0, 1.0) * 0.35 * 4.0 * progress * (1.0 - progress);
    flight.pitch = 0.16 * eased(progress);
}

void LandingIntro::watchShip()
{
    const auto now = m_elapsed - takeOff();
    const auto& ship = m_approach->origin;
    const auto x = ship[0] - m_camera.getX();
    const auto z = ship[2] - m_camera.getY();
    const auto follow = eased(now / 3.0);
    const auto from = m_departure->watching;
    const auto turn = std::remainder(std::atan2(z, x) - from, 2.0 * std::numbers::pi);
    m_camera.faceDegrees((from + turn * follow) * 180.0 / std::numbers::pi);
    const auto cell = m_metre * kMetresPerCell;
    const auto up = (ship[1] - m_ground - kEyeCells * cell) / std::max(std::hypot(x, z), cell);
    m_camera.setSceneSlope(static_cast<int>(std::lround(std::clamp(0.9 * up, 0.0, 1.1) * follow * m_camera.getYProjRes())));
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
    intro.m_ground = intro.m_origin[1] - intro.m_descent;
    intro.m_camera.setCenterProj(1.05);
    if (intro.m_approach) {
        intro.readCrash(world, map);
        intro.readDeparture(world, map);
    }
    intro.m_dropshipAudio = asset == kDropshipAsset || intro.crashes() || intro.m_departure;
    if (intro.drives()) {
        intro.m_ground = intro.m_origin[1];
    }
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
            if (intro.m_departure) {
                intro.m_departure->watching = start.facingDegrees * std::numbers::pi / 180.0;
            }
        }
    }
    return intro;
}

bool LandingIntro::advance(double seconds, const PlaySound& play)
{
    if (flying()) {
        if (m_approach->elapsed == 0.0 && (m_dropshipAudio || drives())) {
            play(drives() ? "effects/car/drive.ogg" : "effects/dropship/engine-cabin.ogg", drives() ? 60 : 45, m_audioStop.get_token());
        }
        m_approach->previous = m_approach->elapsed > 0.0 ? m_approach->elapsed : -1.0;
        m_approach->elapsed += seconds;
        if (const auto& crash = m_approach->crash; crash && m_approach->previous < crash->hit && m_approach->elapsed >= crash->hit) {
            silence();
            play("effects/explosions/cannon1.ogg", 100, m_audioStop.get_token());
            play("effects/dropship/alarm.ogg", 60, m_audioStop.get_token());
        }
        advanceEffects(seconds);
        if (!flying()) {
            silence();
            m_effects.clear();
            if (crashes()) {
                play("effects/dropship/crash.ogg", 100, m_audioStop.get_token());
            }
        }
        return flying() || !drives();
    }
    if (drives()) {
        return false;
    }
    if (crashes()) {
        return advanceCrash(seconds, play);
    }
    const auto previous = m_elapsed;
    m_previous = previous > 0.0 ? previous : -1.0;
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
        if (m_departure && m_ramp && reached(takeOff() - kRampSeconds)) {
            play("effects/dropship/hatch-opening.ogg", 67, stop);
        }
        if (m_departure && reached(takeOff())) {
            play(m_departure->sound.c_str(), 75, stop);
        }
    }
    if (m_departure) {
        return m_elapsed < takeOff() + m_departure->seconds;
    }
    return m_elapsed < (m_ramp ? kDurationWithRamp : kDurationWithoutRamp);
}

bool LandingIntro::advanceCrash(double seconds, const PlaySound& play)
{
    if (!m_aftermath) {
        return false;
    }
    m_previous = m_elapsed > 0.0 ? m_elapsed : -1.0;
    m_elapsed += seconds;
    const auto fires = [](double moment) { return std::floor((moment - kDarkSeconds) / kFireSeconds); };
    if (m_elapsed >= kDarkSeconds && (m_previous < kDarkSeconds || fires(m_previous) < fires(m_elapsed))) {
        play("effects/dropship/fire.ogg", 45, m_audioStop.get_token());
    }
    return m_elapsed < m_aftermath->seconds;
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
        readings[Altitude] = (flight.origin[1] - m_ground) / m_metre;
        readings[Speed] = std::hypot(to[0] - from[0], to[2] - from[2]) / unit * 3.6;
        readings[Climb] = (to[1] - from[1]) / unit;
        readings[Pitch] = -flight.pitch * 180.0 / std::numbers::pi;
        readings[Power] = flight.crash && flight.elapsed >= flight.crash->hit
            ? 0.1 + 0.1 * std::sin(flight.elapsed * 23.0) : std::clamp(0.45 + readings[Speed] / 500.0, 0.0, 1.0);
        readings[Progress] = flight.travelled(flight.elapsed);
        readings[Ramp] = 0.0;
        heading = flight.heading;
    } else {
        readings[Altitude] = (lift() - m_rise) / m_metre;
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
    return m_rise + m_descent * (1.0 - eased(m_elapsed / kDescentSeconds));
}

// While it speaks and dies. Later it rests in its idle pose, which is that of the body.
void LandingIntro::animateSpeaker(SpriteCollection& sprites)
{
    if (!m_aftermath || !m_aftermath->speaker) {
        return;
    }
    const auto [x, y] = *m_aftermath->speaker;
    if (!m_aftermath->spriteIndex) {
        auto nearest = m_metre * kMetresPerCell;
        for (std::size_t index = 0; index < sprites.all().size(); ++index) {
            const auto& sprite = *sprites.get(index);
            const auto distance = std::hypot(sprite.x - x, sprite.y - y);
            if (distance < nearest && sprite.animation("wounded")) {
                nearest = distance;
                m_aftermath->spriteIndex = index;
            }
        }
    }
    auto* sprite = m_aftermath->spriteIndex ? sprites.get(*m_aftermath->spriteIndex) : nullptr;
    if (sprite) {
        const bool dying = m_elapsed >= m_aftermath->death;
        sprite->visible = !flying();
        sprite->setAnimation(dying ? "death" : "wounded");
        sprite->animationTimeSeconds = dying ? m_elapsed - m_aftermath->death : m_elapsed;
    }
}

// Down the ramp and away from the ship. The feet and the path have the same speed.
void LandingIntro::moveWalker(SpriteCollection& sprites, const WorldMap& map)
{
    if (!m_departure || !m_departure->walker) {
        return;
    }
    auto& walker = *m_departure->walker;
    if (!walker.spriteIndex) {
        auto nearest = 0.5 * m_metre * kMetresPerCell;
        for (const auto& passenger : *m_passengers) {
            const auto distance = std::hypot(passenger.x - walker.rest[0], passenger.y - walker.rest[1]);
            if (distance < nearest) {
                nearest = distance;
                walker.spriteIndex = passenger.spriteIndex;
            }
        }
    }
    auto* sprite = walker.spriteIndex ? sprites.get(*walker.spriteIndex) : nullptr;
    if (!sprite) {
        return;
    }
    sprite->visible = !flying(); // During the flight the player looks out of these eyes.
    const auto seconds = m_elapsed - walker.start;
    if (flying() || seconds < 0.0) {
        sprite->setAnimation("idle");
        return;
    }
    const auto& path = walker.path;
    const auto at = [&path](double position) {
        position = std::clamp(position, 0.0, static_cast<double>(path.size() - 1));
        const auto index = std::min(static_cast<std::size_t>(position), path.size() - 2);
        Vector result{};
        for (std::size_t i = 0; i < result.size(); ++i) {
            result[i] = std::lerp(path[index][i], path[index + 1][i], position - static_cast<double>(index));
        }
        return result;
    };
    const auto piece = std::hypot(path[1][0] - path[0][0], path[1][1] - path[0][1], path[1][2] - path[0][2]);
    const auto position = seconds * walker.speed / piece;
    const auto arrival = static_cast<double>(path.size() - 1) * piece / walker.speed;
    const auto [x, height, z] = at(position);
    const auto before = at(std::min(position, static_cast<double>(path.size() - 1)) - 1.5);
    const auto after = at(position + 1.5);
    auto facing = std::atan2(after[2] - before[2], after[0] - before[0]);
    if (seconds >= arrival) {
        const auto& ship = leaving() ? m_approach->origin : m_approach->target;
        facing += std::remainder(std::atan2(ship[2] - z, ship[0] - x) - facing, 2.0 * std::numbers::pi) * eased((seconds - arrival) / 1.2);
    }
    sprite->x = x;
    sprite->y = z;
    sprite->facingRadians = facing;
    sprite->verticalOffset = m_ground + height - (sprite->followsGround ? map.groundHeightAt(x, z) : 0.0);
    sprite->setAnimation(seconds < arrival ? "walk" : "idle");
    sprite->animationTimeSeconds = seconds < arrival ? seconds : seconds - arrival;
}

void LandingIntro::carry(SpriteCollection& sprites, const WorldMap& map)
{
    animateSpeaker(sprites);
    if (!m_passengers) {
        m_passengers.emplace();
        const auto& model = map.getModels()[m_modelIndex];
        for (std::size_t index = 0; index < sprites.all().size(); ++index) {
            const auto& sprite = *sprites.get(index);
            const auto ground = map.groundHeightAt(sprite.x, sprite.y);
            const auto above = sprite.verticalOffset + (sprite.followsGround ? ground : 0.0) - m_origin[1];
            const bool aboard = crashes() || m_departure ? above > 0.0 && above < model.height : ground > m_origin[1];
            if (std::hypot(sprite.x - model.x, sprite.y - model.y) < 3.0 * model.height && aboard) {
                m_passengers->push_back({ index, sprite.x, sprite.y, sprite.facingRadians, sprite.verticalOffset,
                    sprite.verticalOffset + (sprite.followsGround ? ground : 0.0) });
            }
        }
    }
    if (!flying()) {
        setDown(sprites);
        animateSpeaker(sprites);
        if (crashes()) {
            return;
        }
    }
    for (const auto& passenger : *m_passengers) {
        auto* sprite = sprites.get(passenger.spriteIndex);
        if (!sprite) {
            continue;
        }
        if (!flying() && !leaving()) {
            sprite->verticalOffset += lift();
            continue;
        }
        const auto [x, height, z] = inFlight({ passenger.x, passenger.height, passenger.y });
        sprite->x = x;
        sprite->y = z;
        sprite->facingRadians = passenger.facingRadians + m_approach->heading - m_heading;
        sprite->verticalOffset = height - (sprite->followsGround ? map.groundHeightAt(x, z) : 0.0);
    }
    moveWalker(sprites, map);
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
    if (m_aftermath && m_aftermath->spriteIndex) {
        if (auto* sprite = sprites.get(*m_aftermath->spriteIndex)) {
            sprite->visible = true;
            sprite->setAnimation("idle");
        }
    }
    if (m_departure && m_departure->walker && m_departure->walker->spriteIndex) {
        if (auto* sprite = sprites.get(*m_departure->walker->spriteIndex)) {
            sprite->visible = true;
            sprite->setAnimation("idle");
        }
    }
}

LandingIntro::Vector LandingIntro::missileAt(double left) const
{
    const auto& crash = *m_approach->crash;
    const auto cell = m_metre * kMetresPerCell;
    const auto away = left / crash.warning;
    return m_approach->place(cell * (1.9 + crash.from[0] * away), cell * (0.75 + crash.from[1] * away * away),
        cell * (0.6 + crash.from[2] * away * away));
}

void LandingIntro::advanceEffects(double seconds)
{
    auto& flight = *m_approach;
    if (!flight.crash || !flight.crash->missile || !(seconds > 0.0)) {
        return;
    }
    flight.move();
    const auto age = [seconds](auto& list) {
        for (auto& entry : list) {
            entry.age += seconds;
        }
    };
    age(m_effects.smoke);
    age(m_effects.bursts);
    std::erase_if(m_effects.smoke, [](const auto& puff) { return puff.age >= puff.seconds; });
    std::erase_if(m_effects.bursts, [](const auto& burst) { return burst.age >= burst.seconds(); });

    auto& crash = *flight.crash;
    const auto left = crash.hit - flight.elapsed;
    if (left > crash.warning) {
        return;
    }
    const auto cell = m_metre * kMetresPerCell;
    if (left > 0.0) {
        // Close together, or the trail would fall apart into balls.
        const auto tail = missileAt(left + 0.05);
        const auto before = missileAt(left + 0.05 + seconds);
        constexpr int puffs = 3;
        const auto size = 2.4 + 3.6 * left / crash.warning; // Wide while it is far, to be seen.
        for (int i = 0; i < puffs; ++i) {
            Plasma::Point at{};
            for (std::size_t axis = 0; axis < at.size(); ++axis) {
                at[axis] = std::lerp(tail[axis], before[axis], static_cast<double>(i) / puffs);
            }
            m_effects.smoke.push_back({ at, seconds * i / puffs, size, 3.4 });
        }
        return;
    }
    if (flight.previous < crash.hit) {
        m_effects.smoke.clear();
        const auto [x, height, z] = flight.place(2.6 * cell, 0.75 * cell, 0.7 * cell);
        m_effects.burst({ x, height, z }, 1.6 * cell);
        m_effects.bursts.back().smokeSeconds = 1.2; // The ship flies out of it.
    }
    // The hull burns on the right of the windscreen, and the smoke stays behind.
    for (crash.smoke -= seconds; crash.smoke <= 0.0; crash.smoke += 0.035) {
        const auto sway = 0.10 * std::sin(flight.elapsed * 31.0);
        const auto [x, height, z] = flight.place((2.75 + sway) * cell, (0.55 + sway) * cell, (0.62 - sway) * cell);
        m_effects.smoke.push_back({ { x, height, z }, 0.0, 1.5, 0.7 });
    }
}

// It comes from ahead and meets the ship at the moment of the hit.
ModelPose LandingIntro::missilePose(const WorldMap& map) const
{
    const auto& flight = *m_approach;
    const auto left = flight.crash->hit - flight.elapsed;
    const auto here = missileAt(left);
    const auto next = missileAt(left - 0.05);
    Vector ahead{ next[0] - here[0], next[1] - here[1], next[2] - here[2] };
    const auto length = std::hypot(ahead[0], ahead[1], ahead[2]);
    for (auto& value : ahead) {
        value /= length;
    }
    const auto level = std::hypot(ahead[0], ahead[2]);
    const Vector side{ ahead[2] / level, 0.0, -ahead[0] / level };
    const Vector up{ ahead[1] * side[2] - ahead[2] * side[1], ahead[2] * side[0] - ahead[0] * side[2],
        ahead[0] * side[1] - ahead[1] * side[0] };
    const auto& model = map.getModels()[*flight.crash->missile];
    const Vector rest{ model.x, map.modelBaseHeight(model), model.y };
    ModelPose result{ *flight.crash->missile };
    for (std::size_t i = 0; i < 3; ++i) {
        result.transform[i] = static_cast<float>(side[i]);
        result.transform[4 + i] = static_cast<float>(up[i]);
        result.transform[8 + i] = static_cast<float>(ahead[i]);
        result.transform[12 + i] = static_cast<float>(
            here[i] - side[i] * rest[0] - up[i] * rest[1] - ahead[i] * rest[2]);
    }
    return result;
}

// The turn around the hub, then the movement of the car.
ModelPose LandingIntro::wheelPose(const ModelPose& car) const
{
    const auto& wheel = *m_approach->wheel;
    const auto ahead = std::array{ std::cos(m_heading), std::sin(m_heading) };
    const Vector hub{ m_origin[0] + wheel.hub[0] * ahead[0] - wheel.hub[2] * ahead[1], m_origin[1] + wheel.hub[1],
        m_origin[2] + wheel.hub[0] * ahead[1] + wheel.hub[2] * ahead[0] };
    // It points at the driver.
    const Vector axis{ -std::cos(wheel.tilt) * ahead[0], std::sin(wheel.tilt), -std::cos(wheel.tilt) * ahead[1] };
    const auto c = std::cos(-m_approach->steering);
    const auto s = std::sin(-m_approach->steering);
    std::array<Vector, 4> turn{}; // Three columns and the shift.
    for (std::size_t column = 0; column < 3; ++column) {
        const auto next = (column + 1) % 3;
        const auto last = (column + 2) % 3;
        for (std::size_t row = 0; row < 3; ++row) {
            turn[column][row] = (1.0 - c) * axis[column] * axis[row];
        }
        turn[column][column] += c;
        turn[column][next] += s * axis[last];
        turn[column][last] -= s * axis[next];
    }
    for (std::size_t row = 0; row < 3; ++row) {
        turn[3][row] = hub[row] - turn[0][row] * hub[0] - turn[1][row] * hub[1] - turn[2][row] * hub[2];
    }
    ModelPose result{ wheel.modelIndex };
    for (std::size_t column = 0; column < 4; ++column) {
        for (std::size_t row = 0; row < 3; ++row) {
            auto value = column == 3 ? static_cast<double>(car.transform[12 + row]) : 0.0;
            for (std::size_t i = 0; i < 3; ++i) {
                value += car.transform[i * 4 + row] * turn[column][i];
            }
            result.transform[column * 4 + row] = static_cast<float>(value);
        }
    }
    return result;
}

void LandingIntro::addShipPoses()
{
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
    if (m_approach->wheel) {
        m_poses.push_back(wheelPose(pose));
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
}

std::span<const ModelPose> LandingIntro::flightPose(const WorldMap& map)
{
    m_approach->move();
    addShipPoses();

    if (const auto& crash = m_approach->crash; crash && crash->missile
        && m_approach->elapsed >= crash->hit - crash->warning && m_approach->elapsed < crash->hit) {
        m_poses.push_back(missilePose(map));
    }

    for (const auto index : m_approach->hidden) {
        m_poses.emplace_back(ModelPose{ index }).transform[13] = -static_cast<float>(4.0 * map.getCellDy());
    }

    const auto step = m_approach->step;
    Vector eye{};
    for (std::size_t i = 0; i < eye.size(); ++i) {
        eye[i] = std::lerp(m_approach->eyeStart[i], m_approach->eyeEnd[i], step);
    }
    const auto [x, height, z] = m_approach->place(eye[0], eye[1], eye[2]);
    auto& camera = m_approach->camera;
    camera.setPos({ x, z });
    const auto shake = 0.02 * m_approach->shake;
    const auto time = m_approach->elapsed;
    camera.faceDegrees((m_approach->heading + shake * std::sin(time * 47.0)) * 180.0 / std::numbers::pi);
    // The eyes turn down with the nose.
    const auto falling = m_approach->crash ? 1.4 * (std::tan(m_approach->pitch) - std::tan(m_approach->dive * step)) : 0.0;
    camera.setSceneSlope(-static_cast<int>(std::lround(
        (m_approach->lookDown * step + falling + (m_approach->crash || m_approach->car ? shake * std::sin(time * 59.0) : 0.0)) * camera.getYProjRes())));
    camera.setCenterProj((height - map.groundHeightAt(x, z)) / map.getCellDy());
    return m_poses;
}

std::span<const ModelPose> LandingIntro::pose(const WorldMap& map)
{
    if (flying()) {
        return flightPose(map);
    }
    if (drives()) {
        m_poses.clear();
        return m_poses;
    }
    if (crashes()) {
        if (m_aftermath) {
            const auto rising = eased((m_elapsed - kDarkSeconds) / 7.0);
            m_camera.setCenterProj(std::lerp(m_aftermath->heightStart, m_aftermath->heightEnd, rising)
                + 0.004 * std::sin(m_elapsed * 1.9));
            m_camera.setSceneSlope(-static_cast<int>(std::lround(m_aftermath->lookDown * m_camera.getYProjRes())));
        }
        m_poses.clear();
        return m_poses;
    }
    if (leaving()) {
        moveAway();
        watchShip();
        addShipPoses();
        return m_poses;
    }
    const auto remaining = 1.0 - eased(m_elapsed / kDescentSeconds);
    const auto lift = static_cast<float>(this->lift());
    m_camera.setSlope(static_cast<int>(std::lround(0.52 * remaining * m_camera.getYProjRes())));
    m_poses.clear();
    if (lift != 0.0f) {
        m_poses.push_back({ m_modelIndex });
        for (const auto index : m_fittings) {
            m_poses.push_back({ index });
        }
        for (auto& pose : m_poses) {
            pose.transform[13] = lift;
        }
    }
    if (m_ramp && (m_departure || m_elapsed < kRampStart + kRampSeconds)) {
        auto open = eased((m_elapsed - kRampStart) / kRampSeconds);
        if (m_departure) {
            open -= eased((m_elapsed - takeOff() + kRampSeconds) / kRampSeconds);
        }
        m_poses.push_back(m_ramp->pose(static_cast<float>((1.0 - open) * m_ramp->closedAngle), lift));
    }
    return m_poses;
}
