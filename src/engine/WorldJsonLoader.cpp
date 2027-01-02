// This file is part of nuRCADE (New (nu) Raycasting Classic Arcade Development Engine).
// Copyright (C) 2005 - 2026
// Antonino Calderone (antonino.calderone@gmail.com)
// All rights reserved.
// Licensed under the MIT License.
// See COPYING file in the project root for full license information.

#include "WorldJsonLoader.h"

#include "MapCell.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <limits>
#include <cctype>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {

	using nu::rcade::BlockDefinition;
	using nu::rcade::BlockId;
	using nu::rcade::BlockSurface;
	using nu::rcade::DoorDefinition;
	using nu::rcade::FloorRamp;
	using nu::rcade::FootstepMaterial;
	using nu::rcade::WallFace;
	using nu::rcade::WallSpan;
	using nu::rcade::WallSegment;
	using nu::rcade::WallSpanKind;

	std::string readString(const nlohmann::json& node, const char* name, const std::string& fallback)
	{
		if (!node.contains(name) || !node[name].is_string()) {
			return fallback;
		}

		return node[name].get<std::string>();
	}

	int readInt(const nlohmann::json& node, const char* name, int fallback)
	{
		if (!node.contains(name) || !node[name].is_number()) {
			return fallback;
		}

		return node[name].get<int>();
	}

	int clampInt(int value, int minValue, int maxValue) noexcept
	{
		return (std::min)(maxValue, (std::max)(minValue, value));
	}

	bool readColor(const std::string& text, std::array<float, 3>& color)
	{
		if (text.size() != 7 || text.front() != '#') {
			return false;
		}
		for (std::size_t channel = 0; channel < color.size(); ++channel) {
			const auto start = text.data() + 1 + channel * 2;
			unsigned value = 0;
			const auto [end, error] = std::from_chars(start, start + 2, value, 16);
			if (error != std::errc{} || end != start + 2) {
				return false;
			}
			color[channel] = value / 255.0f;
		}
		return true;
	}

	bool readModelLight(const nlohmann::json& node, int cellDepth, std::optional<WorldModelLight>& light)
	{
		if (!node.is_object() || (node.contains("enabled") && !node["enabled"].is_boolean())) {
			return false;
		}
		const auto readNumber = [&node](const char* key, double fallback) {
			const auto field = node.find(key);
			if (field == node.end()) {
				return fallback;
			}
			return field->is_number() ? field->get<double>() : std::numeric_limits<double>::quiet_NaN();
		};
		const auto range = readNumber("rangeCells", 3.0) * cellDepth;
		const auto intensity = readNumber("intensity", 1.0);
		const auto height = readNumber("heightFraction", 0.86);
		const auto color = readString(node, "color", node.contains("color") ? "" : "#FFCE90");
		std::array<float, 3> rgb{};
		if (!readColor(color, rgb)
			|| !(range > 0.0 && range <= (std::numeric_limits<float>::max)())
			|| !(intensity >= 0.0 && intensity <= (std::numeric_limits<float>::max)())
			|| !(height >= 0.0 && height <= 1.0)) {
			return false;
		}
		if (node.value("enabled", true) && intensity > 0.0) {
			light = WorldModelLight{ rgb, range, intensity, height };
		}
		return true;
	}

	bool readModelSounds(const nlohmann::json& node, SpriteModel& model)
	{
		constexpr std::array events{ "voice", "alert", "attack", "hurt", "death", "open" };
		if (!node.is_object()) {
			return false;
		}
		for (const auto& [event, entries] : node.items()) {
			if (std::find(events.begin(), events.end(), event) == events.end() || !entries.is_array() || entries.empty()) {
				return false;
			}
			auto& variants = model.sounds[event];
			for (const auto& entry : entries) {
				auto file = entry.is_object() ? readString(entry, "file", {}) : std::string{};
				const auto volume = entry.find("volume");
				if (file.empty() || (volume != entry.end()
					&& (!volume->is_number_unsigned() || volume->get<std::uint64_t>() > 100))) {
					return false;
				}
				variants.push_back({ std::move(file), volume == entry.end() ? 100 : volume->get<int>() });
			}
		}
		return true;
	}

	bool readModelWalkSounds(const nlohmann::json& node, SpriteModel& model)
	{
		// A rigged clip ends with the pose that starts the next cycle.
		std::size_t walkFrames = 0;
		if (model.rig) {
			if (const auto walk = model.rig->clips.find("walk"); walk != model.rig->clips.end()) {
				walkFrames = walk->second.frames.size() - 1;
			}
		}
		else if (const auto walk = model.animations.find("walk"); walk != model.animations.end()) {
			walkFrames = walk->second.size();
		}
		if (!node.is_array() || walkFrames == 0) {
			return false;
		}
		for (const auto& entry : node) {
			if (!entry.is_object()) {
				return false;
			}
			const auto frame = entry.find("frame");
			const auto volume = entry.find("volume");
			auto file = readString(entry, "file", {});
			if (file.empty() || frame == entry.end() || !frame->is_number_unsigned()
				|| frame->get<std::uint64_t>() >= walkFrames
				|| (volume != entry.end() && (!volume->is_number_unsigned() || volume->get<std::uint64_t>() > 100))) {
				return false;
			}
			model.walkSounds.push_back({
				frame->get<std::size_t>(), std::move(file), volume == entry.end() ? 100 : volume->get<int>()
			});
		}
		return true;
	}

	// A missing range keeps the whole image.
	bool readImageRange(const nlohmann::json& node, const char* key, std::array<float, 2>& range)
	{
		const auto field = node.find(key);
		if (field == node.end() || field->is_null()) {
			return true;
		}
		if (!field->is_array() || field->size() != 2 || !(*field)[0].is_number() || !(*field)[1].is_number()) {
			return false;
		}
		range = { (*field)[0].get<float>(), (*field)[1].get<float>() };
		return std::isfinite(range[0]) && std::isfinite(range[1]);
	}

	bool readSegmentPoint(const nlohmann::json& node, const char* key, std::array<float, 2>& point)
	{
		const auto field = node.find(key);
		if (field == node.end() || !field->is_array() || field->size() != point.size()) {
			return false;
		}
		for (std::size_t index = 0; index < point.size(); ++index) {
			const auto& component = (*field)[index];
			if (!component.is_number() || component < 0 || component > 1) {
				return false;
			}
			point[index] = component.get<float>();
		}
		return true;
	}

	bool readWorldHeight(const nlohmann::json& node, const char* key, int32_t& height)
	{
		const auto field = node.find(key);
		if (field == node.end() || !field->is_number_integer()) {
			return false;
		}
		const auto value = field->get<double>();
		if (value < (std::numeric_limits<int32_t>::min)()
			|| value > (std::numeric_limits<int32_t>::max)()) {
			return false;
		}
		height = static_cast<int32_t>(value);
		return true;
	}

	bool readModelWalkway(const nlohmann::json& node, WorldModelWalkway& walkway)
	{
		if (!node.is_object() || !node.contains("floors") || !node["floors"].is_array()
			|| node["floors"].empty() || !node.contains("walls") || !node["walls"].is_array()) {
			return false;
		}
		const auto readValues = [](const auto& entry, auto& values) {
			if (!entry.is_array() || entry.size() != values.size()) {
				return false;
			}
			for (std::size_t i = 0; i < values.size(); ++i) {
				if (!entry[i].is_number()) {
					return false;
				}
				values[i] = entry[i].template get<float>();
				if (!std::isfinite(values[i])) {
					return false;
				}
			}
			return true;
		};
		for (const auto& entry : node["floors"]) {
			std::array<float, 6> values{};
			if (!readValues(entry, values)) {
				return false;
			}
			const auto [startZ, endZ, startWidth, endWidth, startHeight, endHeight] = values;
			if (!(startZ < endZ && startWidth > 0 && endWidth > 0 && startHeight >= 0 && endHeight >= 0)) {
				return false;
			}
			walkway.floors.push_back({ startZ, endZ, startWidth, endWidth, startHeight, endHeight });
		}
		for (const auto& entry : node["walls"]) {
			std::array<float, 4> values{};
			if (!readValues(entry, values)) {
				return false;
			}
			const auto [fromX, fromZ, toX, toZ] = values;
			if (fromX == toX && fromZ == toZ) {
				return false;
			}
			walkway.walls.push_back({ fromX, fromZ, toX, toZ });
		}
		return true;
	}

	std::shared_ptr<WorldModelMesh> readModelMesh(const nlohmann::json& node)
	{
		const auto vertices = node.find("vertices");
		const auto indices = node.find("indices");
		if (!node.is_object() || vertices == node.end() || !vertices->is_array() || vertices->size() < 3
			|| indices == node.end() || !indices->is_array() || indices->empty() || indices->size() % 3 != 0) {
			return {};
		}
		auto mesh = std::make_shared<WorldModelMesh>();
		mesh->vertices.reserve(vertices->size());
		mesh->indices.reserve(indices->size());
		for (const auto& entry : *vertices) {
			std::array<float, 8> values{};
			if (!entry.is_array() || entry.size() != values.size()) {
				return {};
			}
			for (std::size_t i = 0; i < values.size(); ++i) {
				if (!entry[i].is_number()) {
					return {};
				}
				values[i] = entry[i].get<float>();
				if (!std::isfinite(values[i])) {
					return {};
				}
			}
			mesh->vertices.push_back({ { values[0], values[1], values[2] },
				{ values[3], values[4], values[5] }, { values[6], values[7] } });
		}
		for (const auto& entry : *indices) {
			if (!entry.is_number_integer() || entry < 0 || entry >= mesh->vertices.size()
				|| entry > (std::numeric_limits<std::uint32_t>::max)()) {
				return {};
			}
			mesh->indices.push_back(entry.get<std::uint32_t>());
		}
		return mesh;
	}

	bool readBool(const nlohmann::json& node, const char* name, bool fallback)
	{
		if (!node.contains(name) || !node[name].is_boolean()) {
			return fallback;
		}

		return node[name].get<bool>();
	}

	double readDouble(const nlohmann::json& node, const char* name, double fallback)
	{
		if (!node.contains(name) || !node[name].is_number()) {
			return fallback;
		}

		return node[name].get<double>();
	}

	bool readPoint(const nlohmann::json& node, const char* key, std::array<float, 3>& point)
	{
		const auto field = node.find(key);
		if (field == node.end() || !field->is_array() || field->size() != point.size()) {
			return false;
		}
		for (std::size_t axis = 0; axis < point.size(); ++axis) {
			if (!(*field)[axis].is_number()) {
				return false;
			}
			point[axis] = (*field)[axis].get<float>();
		}
		return std::all_of(point.begin(), point.end(), [](float value) { return std::isfinite(value); });
	}

	bool readModelFalls(const nlohmann::json& node, std::vector<WorldModelFall>& falls)
	{
		constexpr std::size_t maximum = 16;
		if (!node.is_array() || node.size() > maximum) {
			return false;
		}
		for (const auto& entry : node) {
			WorldModelFall fall{};
			if (!entry.is_object() || !readPoint(entry, "from", fall.from) || !readPoint(entry, "to", fall.to)) {
				return false;
			}
			fall.width = static_cast<float>(readDouble(entry, "width", 0.0));
			// It needs a direction, to know which way it is wide.
			if (!(fall.width > 0.0f) || !std::isfinite(fall.width) || fall.from[1] <= fall.to[1]
				|| (fall.from[0] == fall.to[0] && fall.from[2] == fall.to[2])) {
				return false;
			}
			falls.push_back(fall);
		}
		return true;
	}

	bool readModelFlames(const nlohmann::json& node, std::vector<WorldModelFlame>& flames)
	{
		constexpr std::size_t maximum = 64;
		if (!node.is_array() || node.size() > maximum) {
			return false;
		}
		for (const auto& entry : node) {
			WorldModelFlame flame{};
			if (!entry.is_object() || !readPoint(entry, "base", flame.base) || !readPoint(entry, "tip", flame.tip)
				|| flame.base == flame.tip) {
				return false;
			}
			flame.width = static_cast<float>(readDouble(entry, "width", 0.0));
			flame.steady = readBool(entry, "steady", false);
			if (!(flame.width > 0.0f) || !std::isfinite(flame.width)) {
				return false;
			}
			flames.push_back(flame);
		}
		return true;
	}

	// Smoke and steam. Lengths are in cells.
	bool readVapors(const nlohmann::json& node, double cell, std::vector<WorldVapor>& vapors)
	{
		if (!node.is_array() || node.size() > 128) {
			return false;
		}
		for (const auto& entry : node) {
			const auto kind = readString(entry, "kind", "steam");
			if (!entry.is_object() || (kind != "steam" && kind != "smoke")) {
				return false;
			}
			const bool smoke = kind == "smoke";
			const auto length = [&](const char* key, double fallback) { return static_cast<float>(readDouble(entry, key, fallback) * cell); };
			WorldVapor vapor;
			vapor.at = { length("xCell", -1.0), length("elevationCells", 0.0), length("yCell", -1.0) };
			vapor.drift = { length("driftXCells", 0.0), length("driftYCells", 0.0) };
			vapor.rise = length("riseCells", 1.0);
			vapor.width = length("widthCells", 0.15);
			vapor.spread = length("spreadCells", 0.6);
			vapor.density = static_cast<float>(readDouble(entry, "density", 0.3));
			vapor.seconds = static_cast<float>(readDouble(entry, "seconds", 4.0));
			vapor.every = static_cast<float>(readDouble(entry, "everySeconds", 0.0));
			vapor.color = smoke ? std::array{ 0.20f, 0.19f, 0.18f } : std::array{ 0.90f, 0.92f, 0.94f };
			if (entry.contains("toward")) {
				if (!readPoint(entry, "toward", vapor.toward)) {
					return false;
				}
				const auto size = std::hypot(vapor.toward[0], vapor.toward[1], vapor.toward[2]);
				if (!(size > 0.0f)) {
					return false;
				}
				for (auto& axis : vapor.toward) {
					axis /= size;
				}
			}
			if (!(vapor.at[0] >= 0.0f && vapor.at[2] >= 0.0f) || !(vapor.rise > 0.0f && vapor.width > 0.0f && vapor.spread > 0.0f && vapor.seconds > 0.0f)
				|| !(vapor.density > 0.0f && vapor.density <= 1.0f) || !(vapor.every >= 0.0f)
				|| (entry.contains("color") && !readColor(readString(entry, "color", {}), vapor.color))) {
				return false;
			}
			vapors.push_back(vapor);
		}
		return true;
	}

	// Lamps with a visible beam. Lengths are in cells and angles in degrees.
	bool readBeams(const nlohmann::json& node, double cell, std::vector<WorldBeam>& beams)
	{
		if (!node.is_array() || node.size() > 64) {
			return false;
		}
		for (const auto& entry : node) {
			if (!entry.is_object()) {
				return false;
			}
			const auto length = [&](const char* key, double fallback) { return static_cast<float>(readDouble(entry, key, fallback) * cell); };
			const auto angle = [&](const char* key, double fallback) { return static_cast<float>(readDouble(entry, key, fallback) * 3.14159265358979323846 / 180.0); };
			WorldBeam beam;
			beam.at = { length("xCell", -1.0), length("elevationCells", 0.9), length("yCell", -1.0) };
			beam.yaw = angle("yawDegrees", 0.0);
			beam.pitch = angle("pitchDegrees", -90.0);
			beam.angle = angle("angleDegrees", 40.0);
			beam.reach = length("reachCells", 1.5);
			beam.radius = length("radiusCells", 0.05);
			beam.light = static_cast<float>(readDouble(entry, "light", 1.0));
			beam.glow = static_cast<float>(readDouble(entry, "glow", 1.0));
			beam.sweep = angle("sweepDegrees", 0.0);
			beam.sweepSeconds = static_cast<float>(readDouble(entry, "sweepSeconds", 0.0));
			beam.faulty = readBool(entry, "faulty", false);
			if (!(beam.at[0] >= 0.0f && beam.at[2] >= 0.0f) || !(beam.reach > 0.0f && beam.radius > 0.0f) || !(beam.angle > 0.0f && beam.angle < 2.8f)
				|| !(beam.light >= 0.0f && beam.light <= 20.0f) || !(beam.glow >= 0.0f && beam.glow <= 20.0f) || !(beam.sweepSeconds >= 0.0f)
				|| !std::isfinite(beam.at[1]) || !std::isfinite(beam.yaw) || !std::isfinite(beam.pitch) || !std::isfinite(beam.sweep)
				|| (entry.contains("color") && !readColor(readString(entry, "color", {}), beam.color))) {
				return false;
			}
			beams.push_back(beam);
		}
		return true;
	}

	bool readModelRig(const nlohmann::json& node, std::size_t vertexCount, SpriteModelRig& rig)
	{
		const auto readNumbers = [](const nlohmann::json& source, auto& values) {
			if (!source.is_array() || source.size() != values.size()) {
				return false;
			}
			for (std::size_t i = 0; i < values.size(); ++i) {
				if (!source[i].is_number()) {
					return false;
				}
				values[i] = source[i].template get<float>();
				if (!std::isfinite(values[i])) {
					return false;
				}
			}
			return true;
		};
		if (!node.is_object()) {
			return false;
		}
		const auto skin = node.find("skin");
		const auto clips = node.find("clips");
		if (skin == node.end() || !skin->is_array() || skin->size() != vertexCount
			|| clips == node.end() || !clips->is_object() || !clips->contains("idle")) {
			return false;
		}
		for (const auto& [name, entry] : clips->items()) {
			const auto frames = entry.is_object() ? entry.find("frames") : entry.end();
			SpriteModelRig::Clip clip;
			clip.seconds = readDouble(entry, "seconds", 0.0);
			clip.loop = readBool(entry, "loop", true);
			clip.speed = readDouble(entry, "speed", 0.0);
			if (entry.contains("meleeImpactSeconds")) {
				clip.meleeImpactSeconds = readDouble(entry, "meleeImpactSeconds", -1.0);
				if (name != "attack" || clip.loop || !(clip.meleeImpactSeconds >= 0.0 && clip.meleeImpactSeconds <= clip.seconds)) {
					return false;
				}
			}
			if (!(clip.seconds > 0.0) || !std::isfinite(clip.seconds)
				|| !(clip.speed >= 0.0) || !std::isfinite(clip.speed)
				|| frames == entry.end() || !frames->is_array() || frames->empty()) {
				return false;
			}
			for (const auto& source : *frames) {
				if (!source.is_array() || source.empty() || source.size() > SpriteModelRig::kMaxBones) {
					return false;
				}
				if (rig.boneCount == 0) {
					rig.boneCount = source.size();
				}
				auto& frame = clip.frames.emplace_back(source.size());
				for (std::size_t bone = 0; bone < frame.size(); ++bone) {
					if (!readNumbers(source[bone], frame[bone])) {
						return false;
					}
				}
				if (frame.size() != rig.boneCount) {
					return false;
				}
			}
			rig.clips.emplace(name, std::move(clip));
		}
		for (const auto& [name, joint] : { std::pair{ "torso", &rig.torso }, std::pair{ "head", &rig.head } }) {
			const auto entry = node.find(name);
			if (entry == node.end()) {
				continue;
			}
			const auto bones = entry->is_object() ? entry->find("bones") : entry->end();
			if (!entry->is_object() || bones == entry->end() || !bones->is_array() || bones->empty()
				|| !entry->contains("pivot")) {
				return false;
			}
			SpriteModelRig::Joint result;
			const auto root = readDouble(*entry, "root", 0.0);
			if (!readNumbers((*entry)["pivot"], result.pivot) || root < 0.0 || root >= static_cast<double>(rig.boneCount)) {
				return false;
			}
			result.root = static_cast<std::size_t>(root);
			for (const auto& bone : *bones) {
				if (!bone.is_number_unsigned() || bone.get<std::size_t>() >= rig.boneCount) {
					return false;
				}
				result.bones.push_back(bone.get<std::size_t>());
			}
			*joint = std::move(result);
		}
		if (const auto weapon = node.find("weapon"); weapon != node.end()) {
			if (!weapon->is_array()) {
				return false;
			}
			for (const auto& bone : *weapon) {
				if (!bone.is_number_unsigned() || bone.get<std::size_t>() >= rig.boneCount) {
					return false;
				}
				rig.weapon.push_back(bone.get<std::size_t>());
			}
		}
		if (const auto flash = node.find("flashColor"); flash != node.end() && !readNumbers(*flash, rig.flashColor)) {
			return false;
		}
		rig.machine = readBool(node, "machine", false);
		if (const auto occlusion = node.find("occlusion"); occlusion != node.end()) {
			rig.occlusion.resize(vertexCount);
			if (!readNumbers(*occlusion, rig.occlusion)) {
				return false;
			}
		}
		rig.influences.reserve(vertexCount);
		for (const auto& entry : *skin) {
			std::array<float, 8> values{};
			if (!readNumbers(entry, values)) {
				return false;
			}
			SpriteModelRig::Influence influence;
			float total = 0.0f;
			for (std::size_t i = 0; i < 4; ++i) {
				const auto bone = values[i];
				const auto weight = values[i + 4];
				if (bone < 0.0f || bone >= static_cast<float>(rig.boneCount) || bone != std::floor(bone) || weight < 0.0f) {
					return false;
				}
				influence.bones[i] = bone;
				influence.weights[i] = weight;
				total += weight;
			}
			if (total <= 0.0f) {
				return false;
			}
			for (auto& weight : influence.weights) {
				weight /= total;
			}
			rig.influences.push_back(influence);
		}
		return true;
	}

	std::string normalizeDoorKey(std::string key)
	{
		std::string normalized;
		normalized.reserve(key.size());
		for (char ch : key) {
			if (std::isalnum(static_cast<unsigned char>(ch))) {
				normalized.push_back(static_cast<char>(
					std::tolower(static_cast<unsigned char>(ch))));
			}
		}

		return normalized;
	}

	bool endsWithIgnoreCase(const std::string& value, const std::string& suffix)
	{
		if (suffix.size() > value.size()) {
			return false;
		}

		return std::equal(suffix.rbegin(), suffix.rend(), value.rbegin(),
			[](char lhs, char rhs) {
				return std::tolower(static_cast<unsigned char>(lhs))
					== std::tolower(static_cast<unsigned char>(rhs));
			});
	}

	std::string normalizeTextureResource(std::string resource)
	{
		const auto bmpSuffix = std::string(".bmp");
		if (endsWithIgnoreCase(resource, bmpSuffix)) {
			resource.resize(resource.size() - bmpSuffix.size());
		}

		return resource;
	}

	FootstepMaterial inferFootstepMaterial(const std::string& path)
	{
		const auto slash = path.find_last_of("/\\");
		auto name = slash == std::string::npos ? path : path.substr(slash + 1);
		std::transform(name.begin(), name.end(), name.begin(),
			[](unsigned char value) { return static_cast<char>(std::tolower(value)); });
		const auto has = [&](std::string_view part) { return name.find(part) != std::string::npos; };
		if (has("metal") || has("steel") || has("grate") || has("original_04_wall")) {
			return FootstepMaterial::Metal;
		}
		if (has("wood") || has("plank") || has("parquet")) {
			return FootstepMaterial::Wood;
		}
		if (has("tile") || has("mosaic") || has("original_09_floor") || has("lab_cracked_floor")) {
			return FootstepMaterial::Tile;
		}
		return FootstepMaterial::Stone;
	}

	std::optional<FootstepMaterial> parseFootstepMaterial(std::string_view value)
	{
		if (value == "stone") return FootstepMaterial::Stone;
		if (value == "tile") return FootstepMaterial::Tile;
		if (value == "metal") return FootstepMaterial::Metal;
		if (value == "wood") return FootstepMaterial::Wood;
		if (value == "silent") return FootstepMaterial::Silent;
		return std::nullopt;
	}

	bool tryParseHexByte(const std::string& text, BlockId& out)
	{
		if (text.empty() || text.size() > 2) {
			return false;
		}

		for (char c : text) {
			if (!std::isxdigit(static_cast<unsigned char>(c))) {
				return false;
			}
		}

		try {
			const auto value = std::stoul(text, nullptr, 16);
			if (value > 0xff) {
				return false;
			}

			out = static_cast<BlockId>(value);
			return true;
		}
		catch (...) {
			return false;
		}
	}

	bool tryParsePackedCell(const std::string& text, Cell& out)
	{
		if (text.empty() || text.size() > 16) {
			return false;
		}

		for (char c : text) {
			if (!std::isxdigit(static_cast<unsigned char>(c))) {
				return false;
			}
		}

		try {
			out = static_cast<Cell>(std::stoull(text, nullptr, 16));
			return true;
		}
		catch (...) {
			return false;
		}
	}

	bool tryParseWallFace(const std::string& text, WallFace& out) noexcept
	{
		std::string lower;
		lower.reserve(text.size());
		for (char c : text) {
			lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}

		// JSON uses geometric face labels: "north" means the north side of the
		// block, visible from the cell immediately north of it. Raycast hits use
		// the same geometric face, so keep the mapping direct.
		if (lower == "north") {
			out = WallFace::North;
			return true;
		}

		if (lower == "east") {
			out = WallFace::East;
			return true;
		}

		if (lower == "south") {
			out = WallFace::South;
			return true;
		}

		if (lower == "west") {
			out = WallFace::West;
			return true;
		}

		return false;
	}

	bool tryParseAnimationFace(const std::string& text, int& out) noexcept
	{
		std::string lower;
		lower.reserve(text.size());
		for (char c : text) {
			lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}

		if (lower.empty() || lower == "all") {
			out = -1;
			return true;
		}

		WallFace face = WallFace::North;
		if (!tryParseWallFace(lower, face)) {
			return false;
		}

		out = static_cast<int>(face);
		return true;
	}

	BlockSurface buildSurface(const nlohmann::json& node, const char* key)
	{
		BlockSurface surface;
		if (!node.contains(key) || !node[key].is_object()) {
			return surface;
		}

		BlockId textureKey = 0;
		const auto textureText = readString(node[key], "texture", std::string());
		if (!textureText.empty() && tryParseHexByte(textureText, textureKey)) {
			surface.textureKey = textureKey;
			surface.present = true;
		}

		surface.height = readInt(node[key], "height", 0);
		return surface;
	}

	WallSpan buildSpan(const nlohmann::json& node, int defaultWallHeight)
	{
		WallSpan span;
		BlockId textureKey = 0;
		const auto textureText = readString(node, "texture", std::string());
		if (!textureText.empty() && tryParseHexByte(textureText, textureKey)) {
			span.textureKey = textureKey;
		}

		if (node.contains("faceTextures") && node["faceTextures"].is_object()) {
			for (const auto& faceEntry : node["faceTextures"].items()) {
				WallFace face = WallFace::North;
				BlockId faceTextureKey = 0;
				if (tryParseWallFace(faceEntry.key(), face)
					&& faceEntry.value().is_string()
					&& tryParseHexByte(faceEntry.value().get<std::string>(), faceTextureKey)) {
					span.faceTextureKeys[static_cast<size_t>(face)] = faceTextureKey;
				}
			}
		}

		if (node.contains("facesEnabled") && node["facesEnabled"].is_object()) {
			for (const auto& faceEntry : node["facesEnabled"].items()) {
				WallFace face = WallFace::North;
				if (tryParseWallFace(faceEntry.key(), face)
					&& faceEntry.value().is_boolean()) {
					span.facesEnabled[static_cast<size_t>(face)] = faceEntry.value().get<bool>();
				}
			}
		}

		const auto interiorTextureText = readString(node, "interiorTexture", std::string());
		if (!interiorTextureText.empty()) {
			BlockId interiorKey = 0;
			if (tryParseHexByte(interiorTextureText, interiorKey)) {
				span.interiorTextureKey = interiorKey;
			}
		}

		span.bottom = readInt(node, "bottom", 0);
		span.top = readInt(node, "top", defaultWallHeight);
		if (node.contains("passable") && node["passable"].is_boolean()) {
			span.collision = !readBool(node, "passable", false);
		}
		else {
			span.collision = readBool(node, "collision", true);
		}

		span.glass = readBool(node, "glass", false);

		const auto kindText = readString(node, "kind", std::string("solid"));
		std::string lower;
		lower.reserve(kindText.size());
		for (char c : kindText) {
			lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
		}

		if (lower == "transparent") {
			span.kind = WallSpanKind::Transparent;
		}
		else {
			span.kind = WallSpanKind::Solid;
		}

		return span;
	}

	DoorDefinition buildDoor(
		const nlohmann::json& blockNode,
		const std::string& blockKey,
		WorldJsonLoader::Result& result)
	{
		DoorDefinition door;
		if (!blockNode.contains("door")) {
			return door;
		}

		if (!blockNode["door"].is_object()) {
			result.errors.push_back("Block '" + blockKey + "' has an invalid door object.");
			return door;
		}

		const auto& doorNode = blockNode["door"];
		door.enabled = readBool(doorNode, "enabled", true);
		door.blocksWhenClosed = readBool(doorNode, "blocksWhenClosed", true);
		door.requiredKey = readString(
			doorNode,
			"requiredKey",
			readString(doorNode, "key", door.requiredKey));
		door.triggerDistanceCells = readDouble(
			doorNode,
			"triggerDistanceCells",
			door.triggerDistanceCells);
		door.openTimeSeconds = readDouble(
			doorNode,
			"openTimeSeconds",
			door.openTimeSeconds);
		door.closeDelaySeconds = readDouble(
			doorNode,
			"closeDelaySeconds",
			door.closeDelaySeconds);
		door.openSound = readString(
			doorNode,
			"openSound",
			readString(doorNode, "openingSound", door.openSound));
		door.openSoundVolumePercent = readInt(
			doorNode,
			"openSoundVolumePercent",
			door.openSoundVolumePercent);
		if (door.openSoundVolumePercent < 0) {
			door.openSoundVolumePercent = 0;
		}
		else if (door.openSoundVolumePercent > 100) {
			door.openSoundVolumePercent = 100;
		}

		if (doorNode.contains("frames") && doorNode["frames"].is_array()) {
			for (const auto& frameNode : doorNode["frames"]) {
				if (!frameNode.is_string()) {
					result.errors.push_back(
						"Block '" + blockKey + "' has a door frame that is not a texture id.");
					continue;
				}

				BlockId frameKey = 0;
				const auto frameText = frameNode.get<std::string>();
				if (!tryParseHexByte(frameText, frameKey)) {
					result.errors.push_back(
						"Block '" + blockKey + "' has an invalid door frame texture id '" +
						frameText + "'.");
					continue;
				}

				door.animationTextureKeys.push_back(frameKey);
			}
		}

		const auto readLockedOverlays = [&](const char* propertyName) {
			if (!doorNode.contains(propertyName)) {
				return;
			}

			if (!doorNode[propertyName].is_object()) {
				result.errors.push_back(
					"Block '" + blockKey + "' has an invalid door " +
					std::string(propertyName) + " object.");
				return;
			}

			for (const auto& overlayEntry : doorNode[propertyName].items()) {
				const auto normalizedKey = normalizeDoorKey(overlayEntry.key());
				if (normalizedKey.empty()) {
					result.errors.push_back(
						"Block '" + blockKey + "' has an empty door overlay key.");
					continue;
				}

				if (!overlayEntry.value().is_string()) {
					result.errors.push_back(
						"Block '" + blockKey + "' has a door overlay that is not a texture id.");
					continue;
				}

				BlockId overlayKey = 0;
				const auto overlayText = overlayEntry.value().get<std::string>();
				if (!tryParseHexByte(overlayText, overlayKey)) {
					result.errors.push_back(
						"Block '" + blockKey + "' has an invalid door overlay texture id '" +
						overlayText + "'.");
					continue;
				}

				door.lockedOverlayTextureKeysByKey[normalizedKey] = overlayKey;
			}
		};

		readLockedOverlays("lockedOverlays");
		readLockedOverlays("overlayByKey");

		if (door.openTimeSeconds <= 0.0) {
			result.errors.push_back(
				"Block '" + blockKey + "' has a door openTimeSeconds value that must be positive.");
			door.openTimeSeconds = 0.45;
		}

		if (door.triggerDistanceCells < 0.0) {
			result.errors.push_back(
				"Block '" + blockKey + "' has a negative door triggerDistanceCells value.");
			door.triggerDistanceCells = 0.0;
		}

		if (door.closeDelaySeconds < 0.0) {
			result.errors.push_back(
				"Block '" + blockKey + "' has a negative door closeDelaySeconds value.");
			door.closeDelaySeconds = 0.0;
		}

		return door;
	}

	void buildBlockAnimations(
		const nlohmann::json& blockNode,
		const std::string& blockKey,
		BlockDefinition& block,
		WorldJsonLoader::Result& result)
	{
		if (!blockNode.contains("animations")) {
			return;
		}

		if (!blockNode["animations"].is_array()) {
			result.errors.push_back("Block '" + blockKey + "' has an invalid animations array.");
			return;
		}

		for (const auto& animationNode : blockNode["animations"]) {
			if (!animationNode.is_object()) {
				result.errors.push_back("Block '" + blockKey + "' has an animation that is not an object.");
				continue;
			}

			auto target = readString(animationNode, "target", "wall");
			std::transform(
				target.begin(),
				target.end(),
				target.begin(),
				[](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

			const auto isWallBase = target == "wall";
			const auto isWallOverlay = target == "walloverlay" || target == "overlay";
			if (!isWallBase && !isWallOverlay) {
				continue;
			}

			const auto wallIndex = readInt(animationNode, "wallIndex", -1);
			if (wallIndex < 0 || wallIndex >= static_cast<int>(block.walls.size())) {
				result.errors.push_back(
					"Block '" + blockKey + "' has an animation with an invalid wall index.");
				continue;
			}

			int face = -1;
			if (!tryParseAnimationFace(readString(animationNode, "face", "all"), face)) {
				result.errors.push_back(
					"Block '" + blockKey + "' has an animation with an invalid face.");
				continue;
			}

			nu::rcade::WallTextureAnimation animation;
			animation.face = face;
			animation.frameDurationSeconds =
				std::max(0.001, readDouble(animationNode, "frameDurationMs", 120.0) / 1000.0);
			animation.loop = readBool(animationNode, "loop", true);

			if (!animationNode.contains("frames") || !animationNode["frames"].is_array()) {
				result.errors.push_back(
					"Block '" + blockKey + "' has a wall animation without frames.");
				continue;
			}

			for (const auto& frameNode : animationNode["frames"]) {
				if (!frameNode.is_string()) {
					result.errors.push_back(
						"Block '" + blockKey + "' has an animation frame that is not a texture id.");
					continue;
				}

				BlockId frameKey = 0;
				const auto frameText = frameNode.get<std::string>();
				if (!tryParseHexByte(frameText, frameKey)) {
					result.errors.push_back(
						"Block '" + blockKey + "' has an invalid animation frame texture id '" +
						frameText + "'.");
					continue;
				}

				animation.textureKeys.push_back(frameKey);
			}

			if (animation.textureKeys.empty()) {
				result.errors.push_back(
					"Block '" + blockKey + "' has a wall animation with no valid frames.");
				continue;
			}

			auto& wall = block.walls[static_cast<size_t>(wallIndex)];
			if (isWallOverlay) {
				wall.overlayAnimations.push_back(std::move(animation));
			}
			else {
				wall.baseAnimations.push_back(std::move(animation));
			}
		}
	}

	const nlohmann::json* selectWorldLayer(
		const nlohmann::json& document,
		const std::string& requestedLayerId,
		std::string& activeLayerId,
		WorldJsonLoader::Result& result)
	{
		activeLayerId.clear();
		if (!document.contains("layers")) {
			return &document;
		}

		if (!document["layers"].is_array()) {
			result.errors.push_back("World JSON layers must be an array.");
			return nullptr;
		}

		const auto& layers = document["layers"];
		if (layers.empty()) {
			result.errors.push_back("World JSON layers array must not be empty.");
			return nullptr;
		}

		auto selectedLayerId = requestedLayerId;
		if (selectedLayerId.empty()) {
			selectedLayerId = readString(document, "activeLayer", std::string());
		}

		if (selectedLayerId.empty()) {
			selectedLayerId = readString(document, "startLayer", std::string());
		}

		const nlohmann::json* fallbackLayer = nullptr;
		std::string fallbackLayerId;
		for (const auto& layer : layers) {
			if (!layer.is_object()) {
				result.errors.push_back("Each world layer must be a JSON object.");
				continue;
			}

			const auto id = readString(layer, "id", std::string());
			if (fallbackLayer == nullptr) {
				fallbackLayer = &layer;
				fallbackLayerId = id;
			}

			if (!selectedLayerId.empty() && id == selectedLayerId) {
				activeLayerId = id;
				return &layer;
			}
		}

		if (!selectedLayerId.empty()) {
			result.errors.push_back("World JSON does not contain layer '" + selectedLayerId + "'.");
			return nullptr;
		}

		activeLayerId = fallbackLayerId;
		return fallbackLayer;
	}

	Cell packCellFromBlock(const BlockDefinition& block, int defaultWallHeight)
	{
		Cell packed = 0;

		if (block.floor.present) {
			packed |= static_cast<Cell>(block.floor.textureKey) << 16;
		}

		if (block.ceiling.present) {
			packed |= static_cast<Cell>(block.ceiling.textureKey) << 8;
		}

		for (const auto& wall : block.walls) {
			const auto textureKey = wall.textureForFace(WallFace::North);
			if (wall.kind == WallSpanKind::Transparent) {
				packed |= static_cast<Cell>(textureKey) << 24;
			}
			else if (wall.bottom >= defaultWallHeight) {
				packed |= static_cast<Cell>(textureKey) << 32;
			}
			else if ((packed & 0xff) == 0) {
				packed |= static_cast<Cell>(textureKey);
			}
		}

		return packed;
	}

} // namespace

WorldJsonLoader::Result WorldJsonLoader::loadFromFile(
	const std::string& path,
	WorldMap& target,
	const std::string& layerId) const
{
	Result result;

	std::ifstream input(path);
	if (!input.is_open()) {
		result.errors.push_back("Cannot open world JSON file: " + path);
		return result;
	}

	std::ostringstream buffer;
	buffer << input.rdbuf();
	return loadFromString(buffer.str(), target, layerId);
}

WorldJsonLoader::Result WorldJsonLoader::loadFromString(
	const std::string& jsonText,
	WorldMap& target,
	const std::string& layerId) const
{
	Result result;

	nlohmann::json document;
	try {
		document = nlohmann::json::parse(jsonText);
	}
	catch (const std::exception& error) {
		result.errors.push_back(std::string("Invalid world JSON: ") + error.what());
		return result;
	}

	return loadFromDocument(document, target, layerId);
}

WorldJsonLoader::Result WorldJsonLoader::loadFromDocument(
	const nlohmann::json& document, WorldMap& target, const std::string& layerId) const
{
	Result result;
	if (!document.is_object()) {
		result.errors.push_back("World JSON root must be an object.");
		return result;
	}

	const auto format = readString(document, "format", std::string());
	if (format != "nurcade.world") {
		result.errors.push_back("Unsupported world format: " + format);
		return result;
	}

	const auto version = document.value("version", nlohmann::json{});
	if (!version.is_number_integer() || (version != 2 && version != 3)) {
		result.errors.push_back("Unsupported world version: " + version.dump());
		return result;
	}
	result.version = version.get<int>();

	const auto* layer = selectWorldLayer(document, layerId, result.activeLayerId, result);
	if (layer == nullptr) {
		return result;
	}

	const auto& worldNode = *layer;
	const auto* gridNode = &document;
	if (worldNode.contains("grid") && worldNode["grid"].is_object()) {
		gridNode = &worldNode;
	}

	if (!gridNode->contains("grid") || !(*gridNode)["grid"].is_object()) {
		result.errors.push_back("World JSON missing grid object.");
		return result;
	}

	const auto& grid = (*gridNode)["grid"];
	const auto columns = readInt(grid, "columns", 0);
	const auto rows = readInt(grid, "rows", 0);
	const auto cellWidth = readInt(grid, "cellWidth", 0);
	const auto cellDepth = readInt(grid, "cellDepth", 0);
	const auto defaultWallHeight = readInt(grid, "defaultWallHeight", cellDepth);
	if (columns <= 0 || rows <= 0 || cellWidth <= 0 || cellDepth <= 0) {
		result.errors.push_back("Invalid grid dimensions.");
		return result;
	}

	const auto* playerStartNode = &document;
	if (worldNode.contains("playerStart") && worldNode["playerStart"].is_object()) {
		playerStartNode = &worldNode;
	}

	if (playerStartNode->contains("playerStart") && (*playerStartNode)["playerStart"].is_object()) {
		const auto& playerStart = (*playerStartNode)["playerStart"];
		target.setPlayerStartCell(
			readDouble(playerStart, "xCell", 1.5),
			readDouble(playerStart, "yCell", 1.5),
			readDouble(playerStart, "facingDegrees", 0.0));
	}

	const auto* playerTurnNode = &document;
	if (worldNode.contains("playerTurn") && worldNode["playerTurn"].is_object()) {
		playerTurnNode = &worldNode;
	}

	if (playerTurnNode->contains("playerTurn") && (*playerTurnNode)["playerTurn"].is_object()) {
		const auto& playerTurn = (*playerTurnNode)["playerTurn"];
		// Non-positive (or missing) values leave the WorldMap defaults in place.
		target.setPlayerTurnConfig(
			readDouble(playerTurn, "baseDegreesPerSecond", 0.0),
			readDouble(playerTurn, "maxDegreesPerSecond", 0.0),
			readDouble(playerTurn, "accelerationDegreesPerSecondSquared", 0.0));
	}

	target.setFlashlightBatterySeconds(readDouble(document, "flashlightBatterySeconds", 0.0));

	const auto* messageLogNode = &document;
	if (worldNode.contains("messageLog") && worldNode["messageLog"].is_object()) {
		messageLogNode = &worldNode;
	}

	if (messageLogNode->contains("messageLog") && (*messageLogNode)["messageLog"].is_object()) {
		const auto& messageLog = (*messageLogNode)["messageLog"];
		auto& log = target.messageLog();
		log.enabled = readBool(messageLog, "enabled", log.enabled);
		log.maxLines = clampInt(readInt(messageLog, "maxLines", log.maxLines), 1, 4);
		log.keyPickup = readString(messageLog, "keyPickup", log.keyPickup);
		log.ammoPickup = readString(messageLog, "ammoPickup", log.ammoPickup);
		log.healthPickup = readString(messageLog, "healthPickup", log.healthPickup);
		log.mapUnlocked = readString(messageLog, "mapUnlocked", log.mapUnlocked);
		log.mapActorsUnlocked = readString(messageLog, "mapActorsUnlocked", log.mapActorsUnlocked);
		log.weaponReload = readString(messageLog, "weaponReload", log.weaponReload);
		log.itemPickup = readString(messageLog, "itemPickup", log.itemPickup);
	}

	// Texture mapping (textureKey hex -> file name without .bmp)
	auto& textureList = target.getTextureList();
	textureList.clear();
	std::map<MapCell::TextureResourceKey, SurfaceMaterial> surfaceMaterials;
	std::map<MapCell::TextureResourceKey, WallMaterial> wallMaterials;
	std::array<FootstepMaterial, 256> footstepMaterials;
	footstepMaterials.fill(FootstepMaterial::Stone);
	footstepMaterials[0] = FootstepMaterial::Silent;
	footstepMaterials[MapCell::TRANSPARENT_TEXTURE_KEY] = FootstepMaterial::Silent;
	if (document.contains("textures") && document["textures"].is_object()) {
		for (const auto& entry : document["textures"].items()) {
			const auto& key = entry.key();
			if (!entry.value().is_object()) {
				continue;
			}

			const auto file = readString(entry.value(), "file", std::string());
			const auto name = readString(entry.value(), "name", std::string());
			std::string resolved = file.empty() ? name : file;
			BlockId textureKey = 0;
			if (tryParseHexByte(key, textureKey) && textureKey && !MapCell::isTransparentTexture(textureKey)) {
				footstepMaterials[textureKey] = inferFootstepMaterial(resolved);
				if (const auto it = entry.value().find("wallMaterial"); it != entry.value().end() && !it->is_null()) {
					const auto roughness = readDouble(*it, "roughness", -1);
					const auto relief = readDouble(*it, "relief", -1);
					const auto panels = readDouble(*it, "panels", -1);
					if (result.version != 3 || roughness < 0.07 || roughness > 1 || relief < 0 || relief > 2
						|| panels < 0 || panels > 32 || panels != std::floor(panels)) {
						result.errors.push_back("Invalid v3 wall material for texture " + key + ".");
						return result;
					}
					wallMaterials[textureKey] = { static_cast<float>(roughness), static_cast<float>(relief), static_cast<int>(panels) };
				}
			}
			if (const auto it = entry.value().find("surfaceMaterial"); it != entry.value().end() && !it->is_null()) {
				SurfaceMaterial finish{};
				const auto repeat = it->is_object() && it->contains("repeat") && !(*it)["repeat"].is_number_integer()
					? 0.0 : readDouble(*it, "repeat", 1.0);
				if (repeat < 1.0 || repeat > 8.0 || result.version != 3 || !it->is_object() || wallMaterials.contains(textureKey)
					|| !tryParseHexByte(readString(*it, "normalTexture", {}), finish.normalTexture)
					|| !tryParseHexByte(readString(*it, "armTexture", {}), finish.armTexture)) {
					result.errors.push_back("Invalid v3 surface material for texture " + key + ".");
					return result;
				}
				finish.repeat = static_cast<int>(repeat);
				surfaceMaterials[textureKey] = finish;
			}
			textureList[key] = normalizeTextureResource(std::move(resolved));
		}
	}

	auto defaultHorizonImage =
		readString(document, "defaultHorizonImage", std::string());
	defaultHorizonImage =
		readString(worldNode, "defaultHorizonImage", defaultHorizonImage);
	if (!defaultHorizonImage.empty()) {
		textureList["ff"] = normalizeTextureResource(defaultHorizonImage);
	}

	if (!document.contains("blocks") || !document["blocks"].is_object()) {
		result.errors.push_back("World JSON missing blocks object.");
		return result;
	}

	const auto isMappedOpaqueTexture = [&textureList](MapCell::TextureKey texture) {
		return texture && !MapCell::isTransparentTexture(texture)
			&& std::any_of(textureList.begin(), textureList.end(), [texture](const auto& item) {
				MapCell::TextureKey key{};
				return !item.second.empty() && tryParseHexByte(item.first, key) && key == texture;
			});
	};

	// Resolve references only after all texture entries have been loaded.
	for (const auto& [key, finish] : surfaceMaterials) {
		if (!isMappedOpaqueTexture(key) || !isMappedOpaqueTexture(finish.normalTexture)
			|| !isMappedOpaqueTexture(finish.armTexture) || finish.normalTexture == finish.armTexture
			|| key == finish.normalTexture || key == finish.armTexture) {
			result.errors.push_back("Surface material needs distinct diffuse, normal and ARM textures.");
			return result;
		}
	}

	const bool panorama360 = readBool(worldNode, "panorama360", false);
	MapCell::TextureKey solarSkyMask{};
	if (worldNode.contains("solarSkyMask") && !worldNode["solarSkyMask"].is_null()) {
		if (result.version != 3 || !panorama360 || !textureList.contains("ff")
			|| !tryParseHexByte(readString(worldNode, "solarSkyMask", {}), solarSkyMask)
			|| !isMappedOpaqueTexture(solarSkyMask)) {
			result.errors.push_back("A solar sky mask requires a mapped texture and a 360-degree panorama in a version 3 world.");
			return result;
		}
	}

	BlockDefinition parsedBlocks[256]{};
	bool parsedPresent[256]{};
	Cell packedCellOverrides[256]{};
	bool hasPackedCellOverride[256]{};

	for (const auto& entry : document["blocks"].items()) {
		BlockId blockId = 0;
		if (!tryParseHexByte(entry.key(), blockId)) {
			result.errors.push_back("Invalid block id: " + entry.key());
			continue;
		}

		if (!entry.value().is_object()) {
			result.errors.push_back("Block '" + entry.key() + "' must be an object.");
			continue;
		}

		BlockDefinition block;
		block.name = readString(entry.value(), "name", std::string());
		block.horizonImage = readString(entry.value(), "horizonImage", std::string());

		const auto legacyPackedCell = readString(entry.value(), "legacyPackedCell", std::string());
		if (!legacyPackedCell.empty()) {
			Cell packedCell = 0;
			if (!tryParsePackedCell(legacyPackedCell, packedCell)) {
				result.errors.push_back(
					"Block '" + entry.key() + "' has an invalid legacyPackedCell.");
				continue;
			}

			packedCellOverrides[blockId] = packedCell;
			hasPackedCellOverride[blockId] = true;
		}

		block.floor = buildSurface(entry.value(), "floor");
		block.ceiling = buildSurface(entry.value(), "ceiling");
		const auto floorTexture = block.floor.present ? block.floor.textureKey
			: MapCell::floorTexture(packedCellOverrides[blockId]);
		block.floor.footstepMaterial = footstepMaterials[floorTexture];
		if (const auto floor = entry.value().find("floor"); floor != entry.value().end() && floor->is_object()) {
			if (const auto field = floor->find("footstepMaterial"); field != floor->end() && !field->is_null() && *field != "auto") {
				const auto material = field->is_string()
					? parseFootstepMaterial(field->get_ref<const std::string&>()) : std::nullopt;
				if (!material) {
					result.errors.push_back("Block '" + entry.key() + "' has an unknown floor footstepMaterial.");
					continue;
				}
				block.floor.footstepMaterial = *material;
			}
			if (floor->contains("sideTexture")) {
				BlockId side = 0;
				if (!tryParseHexByte(readString(*floor, "sideTexture", {}), side) || !isMappedOpaqueTexture(side)) {
					result.errors.push_back("Block '" + entry.key() + "' floor sideTexture must name an opaque texture.");
					continue;
				}
				block.floor.sideTextureKey = side;
			}
			if (const auto field = floor->find("liquid"); field != floor->end() && !field->is_null()) {
				nu::rcade::Liquid liquid;
				liquid.flowEast = static_cast<float>(readDouble(*field, "flowEast", 0.0));
				liquid.flowSouth = static_cast<float>(readDouble(*field, "flowSouth", 0.0));
				liquid.damagePerSecond = readDouble(*field, "damagePerSecond", 0.0);
				if (!field->is_object() || !(std::abs(liquid.flowEast) <= 4.0f) || !(std::abs(liquid.flowSouth) <= 4.0f)
					|| !(liquid.damagePerSecond >= 0.0)) {
					result.errors.push_back("Block '" + entry.key() + "' has an invalid liquid.");
					continue;
				}
				block.floor.liquid = liquid;
			}
		}

		if (const auto node = entry.value().find("ramp"); node != entry.value().end()) {
			FloorRamp ramp;
			const auto floor = entry.value().find("floor");
			int32_t baseHeight = 0;
			if (version != 3 || !node->is_object()
				|| !tryParseWallFace(readString(*node, "uphill", {}), ramp.uphill)
				|| !readWorldHeight(*node, "rise", ramp.rise) || ramp.rise <= 0
				|| (node->contains("steps") && !readWorldHeight(*node, "steps", ramp.steps)) || ramp.steps < 0 || ramp.steps > 64
				|| !block.floor.present || !isMappedOpaqueTexture(block.floor.textureKey)
				|| (floor->contains("height") && !readWorldHeight(*floor, "height", baseHeight))
				|| baseHeight > (std::numeric_limits<int32_t>::max)() - ramp.rise) {
				result.errors.push_back("Block '" + entry.key()
					+ "' ramp requires world version 3, a textured floor, a cardinal uphill direction, a valid positive rise and up to 64 steps.");
			}
			else {
				block.ramp = ramp;
			}
		}

		if (const auto segments = entry.value().find("wallSegments"); segments != entry.value().end()) {
			const auto label = "Block '" + entry.key() + "' wallSegments";
			if (version != 3 || !segments->is_array()) {
				result.errors.push_back(label + " must be an array in world version 3.");
			}
			else {
				for (const auto& node : *segments) {
					WallSegment segment{};
					if (!node.is_object()
						|| !readSegmentPoint(node, "from", segment.from)
						|| !readSegmentPoint(node, "to", segment.to)
						|| segment.from == segment.to
						|| !readWorldHeight(node, "bottom", segment.bottom)
						|| !readWorldHeight(node, "top", segment.top)
						|| segment.top <= segment.bottom
						|| !readImageRange(node, "u", segment.u)
						|| !readImageRange(node, "v", segment.v)
						|| (node.contains("collision") && !node["collision"].is_boolean())
						|| !tryParseHexByte(readString(node, "texture", {}), segment.textureKey)
						|| !isMappedOpaqueTexture(segment.textureKey)) {
						result.errors.push_back(label + " has an invalid segment.");
						continue;
					}
					segment.collision = readBool(node, "collision", false);
					block.wallSegments.push_back(segment);
				}
			}
		}

		if (entry.value().contains("walls") && entry.value()["walls"].is_array()) {
			for (const auto& wallNode : entry.value()["walls"]) {
				if (!wallNode.is_object()) {
					continue;
				}

				auto span = buildSpan(wallNode, defaultWallHeight);
				if (const auto bounds = wallNode.find("footprint"); bounds != wallNode.end() && !bounds->is_null()) {
					const auto minX = readDouble(*bounds, "minX", -1.0);
					const auto minZ = readDouble(*bounds, "minZ", -1.0);
					const auto maxX = readDouble(*bounds, "maxX", -1.0);
					const auto maxZ = readDouble(*bounds, "maxZ", -1.0);
					const nu::rcade::WallFootprint footprint{
						static_cast<float>(minX), static_cast<float>(minZ),
						static_cast<float>(maxX), static_cast<float>(maxZ)
					};
					if (result.version != 3 || !(minX >= 0 && minZ >= 0 && footprint.minX < footprint.maxX
						&& footprint.minZ < footprint.maxZ
						&& maxX <= 1 && maxZ <= 1)) {
						result.errors.push_back("Block '" + entry.key() + "' has an invalid wall footprint or requires version 3.");
						continue;
					}
					span.footprint = footprint;
				}
				if (span.top <= span.bottom) {
					result.errors.push_back(
						"Block '" + entry.key() + "' has an invalid wall span.");
					continue;
				}

				if (span.kind == WallSpanKind::Solid) {
					block.hasAnySolidSpan = true;
				}
				else {
					block.hasAnyTransparentSpan = true;
				}

				if (span.collision && span.bottom < cellDepth) {
					block.hasAnyCollidingSpan = true;
				}

				block.walls.push_back(span);
			}
		}

		block.door = buildDoor(entry.value(), entry.key(), result);
		buildBlockAnimations(entry.value(), entry.key(), block, result);

		parsedBlocks[blockId] = std::move(block);
		parsedPresent[blockId] = true;
	}

	if (!worldNode.contains("cells") || !worldNode["cells"].is_array()) {
		result.errors.push_back("World JSON missing cells array.");
		return result;
	}

	const auto& cellRows = worldNode["cells"];
	if (static_cast<int>(cellRows.size()) != rows) {
		result.errors.push_back("Cell row count does not match grid.rows.");
		return result;
	}

	bool hasRampTerrain = readBool(worldNode, "raisedFloors", false);
	std::vector<Cell> packedCells;
	packedCells.reserve(static_cast<size_t>(rows) * static_cast<size_t>(columns));
	std::vector<std::vector<BlockId>> blockIds(rows, std::vector<BlockId>(columns, 0));

	for (int row = 0; row < rows; ++row) {
		if (!cellRows[row].is_array()
			|| static_cast<int>(cellRows[row].size()) != columns) {
			result.errors.push_back("Cell row " + std::to_string(row) +
				" does not match grid.columns.");
			return result;
		}

		for (int column = 0; column < columns; ++column) {
			const auto& cellEntry = cellRows[row][column];
			if (!cellEntry.is_string()) {
				result.errors.push_back("Cell (" + std::to_string(row) + "," +
					std::to_string(column) + ") must be a block id string.");
				return result;
			}

			BlockId blockId = 0;
			if (!tryParseHexByte(cellEntry.get<std::string>(), blockId)) {
				result.errors.push_back("Cell (" + std::to_string(row) + "," +
					std::to_string(column) + ") has an invalid block id '" +
					cellEntry.get<std::string>() + "'.");
				return result;
			}

			if (!parsedPresent[blockId]) {
				result.errors.push_back("Cell (" + std::to_string(row) + "," +
					std::to_string(column) + ") references unknown block id '" +
					cellEntry.get<std::string>() + "'.");
				return result;
			}

			hasRampTerrain |= parsedBlocks[blockId].ramp.has_value();
			blockIds[row][column] = blockId;
			packedCells.push_back(hasPackedCellOverride[blockId]
				? packedCellOverrides[blockId]
				: packCellFromBlock(parsedBlocks[blockId], defaultWallHeight));
		}
	}

	std::vector<WorldColumn> decorativeColumns;
	const auto columnObjects = worldNode.find("columns");
	if (layer != &document && document.contains("columns")) {
		result.errors.push_back("Layered worlds must declare columns inside each layer.");
		return result;
	}
	if (columnObjects != worldNode.end()) {
		if (result.version != 3 || !columnObjects->is_array()) {
			result.errors.push_back("World columns must be an array and require world version 3.");
			return result;
		}
		for (const auto& node : *columnObjects) {
			const auto x = readDouble(node, "xCell", -1.0);
			const auto y = readDouble(node, "yCell", -1.0);
			WorldColumn column{};
			if (!node.is_object() || !(x >= 0.0 && x < columns && y >= 0.0 && y < rows)
				|| !readWorldHeight(node, "radius", column.radius) || column.radius <= 0
				|| !readWorldHeight(node, "height", column.height) || column.height <= 0
				|| (node.contains("collision") && !node["collision"].is_boolean())
				|| !tryParseHexByte(readString(node, "texture", {}), column.textureKey)
				|| !isMappedOpaqueTexture(column.textureKey)) {
				result.errors.push_back("World column " + std::to_string(decorativeColumns.size() + 1)
					+ " requires a center inside the grid, positive radius and height, a mapped opaque texture, and an optional boolean collision.");
				return result;
			}
			column.x = x * cellWidth;
			column.y = y * cellDepth;
			column.collision = readBool(node, "collision", false);
			decorativeColumns.push_back(column);
		}
	}

	std::vector<WorldModel> models;
	const auto modelAssets = document.find("modelAssets");
	const auto modelInstances = worldNode.find("models");
	if ((modelAssets != document.end() && (!modelAssets->is_object() || result.version != 3))
		|| (modelInstances != worldNode.end() && (!modelInstances->is_array() || result.version != 3))
		|| (layer != &document && document.contains("models"))) {
		result.errors.push_back("Model assets and model placements require version 3. Place models inside their layer in a layered world.");
		return result;
	}
	std::map<std::string, std::shared_ptr<const WorldModelMesh>> loadedModels;
	const auto loadModel = [&](const std::string& name) -> std::shared_ptr<const WorldModelMesh> {
		if (const auto loaded = loadedModels.find(name); loaded != loadedModels.end()) {
			return loaded->second;
		}
		const auto* asset = modelAssets != document.end() && modelAssets->contains(name)
			? &(*modelAssets)[name] : nullptr;
		auto parsed = asset ? readModelMesh(*asset) : nullptr;
		if (!parsed || !tryParseHexByte(readString(*asset, "texture", {}), parsed->textureKey)
			|| !isMappedOpaqueTexture(parsed->textureKey)) {
			result.errors.push_back("Model asset '" + name + "' has invalid geometry or texture.");
			return nullptr;
		}
		if (const auto config = asset->find("material"); config != asset->end() && !config->is_null()) {
			WorldModelMaterial material;
			const auto readFactor = [&](const char* key, float& value) {
				const auto field = config->find(key);
				if (field == config->end()) return true;
				if (!field->is_number()) return false;
				value = field->get<float>();
				return value >= 0.0f && value <= 1.0f;
			};
			const auto readMap = [&](const char* key, MapCell::TextureKey& value) {
				const auto field = config->find(key);
				return field == config->end() || field->is_null()
					|| (field->is_string() && tryParseHexByte(field->get<std::string>(), value)
						&& isMappedOpaqueTexture(value));
			};
			if (!config->is_object() || !readFactor("metallic", material.metallic)
				|| !readFactor("roughness", material.roughness)
				|| !readFactor("panoramaReflection", material.panoramaReflection)
				|| !readMap("metallicRoughnessTexture", material.metallicRoughnessTexture)
				|| !readMap("normalTexture", material.normalTexture)
				|| !readMap("emissiveTexture", material.emissiveTexture)) {
				result.errors.push_back("Model asset '" + name + "' has an invalid PBR material.");
				return nullptr;
			}
			if (const auto node = config->find("instruments"); node != config->end() && !node->is_null()) {
				auto panel = InstrumentPanel::read(*node);
				if (!panel || !material.emissiveTexture
					|| !tryParseHexByte(readString(*node, "texture", {}), panel->partsTexture)
					|| !isMappedOpaqueTexture(panel->partsTexture)) {
					result.errors.push_back("Model asset '" + name + "' has invalid instruments.");
					return nullptr;
				}
				material.instruments = std::make_shared<const InstrumentPanel>(std::move(*panel));
			}
			parsed->material = material;
		}
		if (const auto walkway = asset->find("walkway"); walkway != asset->end()) {
			if (!readModelWalkway(*walkway, parsed->walkway.emplace())) {
				result.errors.push_back("Model asset '" + name + "' has an invalid walkway.");
				return nullptr;
			}
		}
		if (const auto flames = asset->find("flames"); flames != asset->end() && !readModelFlames(*flames, parsed->flames)) {
			result.errors.push_back("Model asset '" + name + "' has invalid flames.");
			return nullptr;
		}
		if (const auto falls = asset->find("falls"); falls != asset->end() && !readModelFalls(*falls, parsed->falls)) {
			result.errors.push_back("Model asset '" + name + "' has invalid falls.");
			return nullptr;
		}
		parsed->assetName = name;
		parsed->footstepMaterial = footstepMaterials[parsed->textureKey];
		return loadedModels.emplace(name, std::move(parsed)).first->second;
	};
	if (modelInstances != worldNode.end()) {
		for (const auto& instance : *modelInstances) {
			const auto name = readString(instance, "asset", {});
			const auto x = readDouble(instance, "xCell", -1.0);
			const auto y = readDouble(instance, "yCell", -1.0);
			const auto yaw = readDouble(instance, "yawDegrees", 0.0);
			const auto height = readDouble(instance, "scaleCells", 1.0) * cellDepth;
			const auto elevation = readDouble(instance, "elevationCells", 0.0) * cellDepth;
			// The scenery around the map may have its middle outside it.
			const bool inside = x >= 0.0 && x < columns && y >= 0.0 && y < rows;
			const bool placed = inside || (instance.is_object() && readBool(instance, "backdrop", false)
				&& instance.contains("xCell") && instance.contains("yCell") && std::isfinite(x) && std::isfinite(y));
			if (!instance.is_object() || name.empty() || !placed
				|| (instance.contains("yawDegrees") && !instance["yawDegrees"].is_number())
				|| (instance.contains("scaleCells") && !instance["scaleCells"].is_number())
				|| (instance.contains("elevationCells") && !instance["elevationCells"].is_number())
				|| (instance.contains("collision") && !instance["collision"].is_boolean())
				|| (instance.contains("backdrop") && !instance["backdrop"].is_boolean())
				|| (instance.contains("swingDegrees") && !instance["swingDegrees"].is_number())
				|| !std::isfinite(yaw) || !(height > 0.0 && std::isfinite(elevation)
					&& height + elevation <= (std::numeric_limits<float>::max)())) {
				result.errors.push_back("Invalid model placement or transform.");
				return result;
			}
			const auto mesh = loadModel(name);
			if (!mesh) {
				return result;
			}
			std::optional<WorldModelLight> light;
			if (const auto config = instance.find("light"); config != instance.end() && !config->is_null()
				&& !readModelLight(*config, cellDepth, light)) {
				result.errors.push_back("Model '" + name + "' has an invalid point light.");
				return result;
			}
			models.push_back({ mesh, x * cellWidth, y * cellDepth, yaw, height,
				readBool(instance, "collision", false), light, elevation, readBool(instance, "backdrop", false),
				std::clamp(readDouble(instance, "swingDegrees", 0.0), -180.0, 180.0) });
			models.back().swingsOneWay = readBool(instance, "swingsOneWay", false);
			if (const auto door = instance.find("door"); door != instance.end() && !door->is_null()) {
				const auto row = door->is_object() ? readInt(*door, "row", -1) : -1;
				const auto column = door->is_object() ? readInt(*door, "column", -1) : -1;
				if (row < 0 || row >= rows || column < 0 || column >= columns) {
					result.errors.push_back("Model '" + name + "' belongs to a door outside the map.");
					return result;
				}
				models.back().doorCell = std::pair{ row, column };
			}
			models.back().visibleDistance = std::max(0.0, readDouble(instance, "visibleCells", 0.0)) * cellDepth;
			if (const auto crush = instance.find("crush"); crush != instance.end() && !crush->is_null()) {
				auto& model = models.back();
				const auto remains = crush->is_object() ? readString(*crush, "asset", {}) : std::string();
				if (remains.empty() || model.collision || model.swingDegrees != 0.0) {
					result.errors.push_back("Model '" + name + "' needs the asset of its remains, no collision and no swing to be crushed.");
					return result;
				}
				model.crushed = loadModel(remains);
				if (!model.crushed) {
					return result;
				}
				model.crushSound = readString(*crush, "sound", {});
			}
		}
	}

	WorldMap::SpriteModels spriteModels;
	if (const auto config = document.find("spriteModels"); config != document.end() && !config->is_null()) {
		if (!config->is_object() || result.version != 3) {
			result.errors.push_back("Sprite models must be an object and require version 3.");
			return result;
		}
		for (const auto& [spriteSet, node] : config->items()) {
			SpriteModel model;
			bool valid = node.is_object();
			const auto readFloat = [&valid](const nlohmann::json& source, const char* key, float& value) {
				if (const auto field = source.find(key); field != source.end()) {
					valid = valid && field->is_number();
					value = valid ? field->get<float>() : value;
					valid = valid && std::isfinite(value);
				}
			};
			const auto readPoint = [&valid](const nlohmann::json& source, const char* key, std::array<float, 3>& value) {
				const auto field = source.find(key);
				valid = valid && field != source.end() && field->is_array() && field->size() == value.size();
				for (std::size_t i = 0; valid && i < value.size(); ++i) {
					valid = (*field)[i].is_number();
					value[i] = valid ? (*field)[i].get<float>() : 0.0f;
					valid = valid && std::isfinite(value[i]);
				}
			};
			if (valid) {
				readFloat(node, "scale", model.scale);
				readFloat(node, "yawDegrees", model.yawDegrees);
				readFloat(node, "growSeconds", model.growSeconds);
				model.replacesEffect = readBool(node, "replacesEffect", false);
				model.debris = readString(node, "debris", {});
				valid = valid && model.scale > 0.0f && model.growSeconds >= 0.0f;
				if (const auto asset = readString(node, "asset", {}); valid && !asset.empty()) {
					model.mesh = loadModel(asset);
					valid = model.mesh != nullptr;
				}
			}
			if (const auto rig = valid ? node.find("rig") : node.end(); rig != node.end()) {
				valid = model.mesh && readModelRig(*rig, model.mesh->vertices.size(), model.rig.emplace());
			}
			if (const auto hover = valid ? node.find("hover") : node.end(); hover != node.end()) {
				valid = hover->is_object();
				if (valid) {
					auto& motion = model.hover.emplace();
					readFloat(*hover, "elevation", motion.elevation);
					readFloat(*hover, "amplitude", motion.amplitude);
					readFloat(*hover, "seconds", motion.seconds);
					readFloat(*hover, "turnSeconds", motion.turnSeconds);
					valid = valid && motion.elevation >= 0.0f && motion.amplitude >= 0.0f && motion.seconds > 0.0f
						&& motion.turnSeconds >= 0.0f;
				}
			}
			const auto animations = valid ? node.find("animations") : node.end();
			if (animations != node.end()) {
				valid = model.mesh && animations->is_object();
				if (valid) {
					for (const auto& [name, frames] : animations->items()) {
						if (name.empty() || !frames.is_array() || frames.empty()) {
							valid = false;
							break;
						}
						auto& poses = model.animations[name];
						for (const auto& frame : frames) {
							const auto pose = frame.is_string()
								? loadModel(frame.get_ref<const std::string&>()) : nullptr;
							if (!pose) {
								valid = false;
								break;
							}
							poses.push_back(pose);
						}
						if (!valid) {
							break;
						}
					}
				}
			}
			if (const auto sounds = valid ? node.find("walkSounds") : node.end(); sounds != node.end()) {
				if (!readModelWalkSounds(*sounds, model)) {
					result.errors.push_back("Sprite model '" + spriteSet + "' has invalid walk sounds.");
					return result;
				}
			}
			if (const auto sounds = valid ? node.find("sounds") : node.end(); sounds != node.end()) {
				if (!readModelSounds(*sounds, model)) {
					result.errors.push_back("Sprite model '" + spriteSet + "' has invalid sounds.");
					return result;
				}
			}
			const auto fragments = valid ? node.find("fragments") : node.end();
			if (valid && fragments != node.end()) {
				valid = fragments->is_array();
				for (std::size_t i = 0; valid && i < fragments->size(); ++i) {
					const auto& entry = (*fragments)[i];
					valid = entry.is_object();
					if (!valid) {
						break;
					}
					SpriteModelFragment fragment;
					readPoint(entry, "from", fragment.from);
					readPoint(entry, "to", fragment.to);
					readPoint(entry, "axis", fragment.axis);
					readFloat(entry, "degrees", fragment.degrees);
					readFloat(entry, "arc", fragment.arc);
					readFloat(entry, "seconds", fragment.seconds);
					const auto length = std::hypot(fragment.axis[0], fragment.axis[1], fragment.axis[2]);
					valid = valid && length > 0.0f && fragment.arc >= 0.0f && fragment.seconds > 0.0f;
					if (valid) {
						for (auto& component : fragment.axis) {
							component /= length;
						}
						fragment.mesh = loadModel(readString(entry, "asset", {}));
						valid = fragment.mesh != nullptr;
						model.fragments.push_back(std::move(fragment));
					}
				}
			}
			if (!valid || (!model.mesh && model.fragments.empty())) {
				result.errors.push_back("Sprite model '" + spriteSet + "' is invalid.");
				return result;
			}
			spriteModels.emplace(spriteSet, std::make_shared<const SpriteModel>(std::move(model)));
		}
		for (const auto& [spriteSet, model] : spriteModels) {
			if (!model->debris.empty() && !spriteModels.contains(model->debris)) {
				result.errors.push_back("Sprite model '" + spriteSet + "' has unknown debris.");
				return result;
			}
		}
	}

	if (!target.setCells(packedCells.data(), rows, columns)) {
		result.errors.push_back("Failed to populate world map matrix.");
		return result;
	}

	target.resizeCell(cellWidth, cellDepth);
	target.setRampTerrain(hasRampTerrain);
	target.setPanorama360(panorama360);
	target.setSolarSkyMask(solarSkyMask);
	std::vector<DarkArea> darkAreas;
	if (const auto areas = worldNode.find("darkAreas"); areas != worldNode.end() && !areas->is_null()) {
		if (!areas->is_array() || areas->size() > WorldMap::kMaxDarkAreas) {
			result.errors.push_back("darkAreas must be an array of at most 8 areas.");
			return result;
		}
		for (const auto& area : *areas) {
			const auto x = readDouble(area, "xCell", -1.0), z = readDouble(area, "yCell", -1.0);
			const auto width = readDouble(area, "columns", 0.0), depth = readDouble(area, "rows", 0.0);
			const auto light = readDouble(area, "light", 0.1);
			if (!area.is_object() || !(x >= 0.0) || !(z >= 0.0) || !(width > 0.0) || !(depth > 0.0) || !(light >= 0.0 && light <= 1.0)) {
				result.errors.push_back("Each dark area needs a position, a size and a light from 0 to 1.");
				return result;
			}
			darkAreas.push_back({ static_cast<float>(x * cellWidth), static_cast<float>(z * cellDepth),
				static_cast<float>((x + width) * cellWidth), static_cast<float>((z + depth) * cellDepth), static_cast<float>(light) });
		}
	}
	target.setDarkAreas(std::move(darkAreas));
	WorldHaze haze;
	if (const auto node = worldNode.find("haze"); node != worldNode.end() && !node->is_null()) {
		const auto start = readDouble(*node, "startCells", 0.0), full = readDouble(*node, "fullCells", 0.0);
		const auto strength = readDouble(*node, "strength", 1.0);
		if (!node->is_object() || !(start >= 0.0) || !(full > start) || !(strength >= 0.0 && strength <= 1.0)
			|| (node->contains("color") && !readColor(readString(*node, "color", {}), haze.color))) {
			result.errors.push_back("haze needs fullCells beyond startCells, a strength from 0 to 1 and a color such as #A0B0C0.");
			return result;
		}
		haze.start = static_cast<float>(start * cellWidth);
		haze.full = static_cast<float>(full * cellWidth);
		haze.strength = static_cast<float>(strength);
	}
	target.setHaze(haze);
	std::vector<WorldVapor> vapors;
	if (const auto node = worldNode.find("vapors"); node != worldNode.end() && !node->is_null() && !readVapors(*node, cellWidth, vapors)) {
		result.errors.push_back("vapors must be an array of smoke or steam, each with a position, a size and a density from 0 to 1.");
		return result;
	}
	std::vector<WorldBeam> beams;
	if (const auto node = worldNode.find("beams"); node != worldNode.end() && !node->is_null() && !readBeams(*node, cellWidth, beams)) {
		result.errors.push_back("beams must be an array of lamps, each with a position, a reach and an angle below 160 degrees.");
		return result;
	}
	WorldClouds clouds;
	if (const auto node = worldNode.find("clouds"); node != worldNode.end() && !node->is_null()) {
		clouds.least = static_cast<float>(readDouble(*node, "least", 0.1));
		clouds.most = static_cast<float>(readDouble(*node, "most", 0.9));
		clouds.seconds = static_cast<float>(readDouble(*node, "minutes", 5.0) * 60.0);
		if (!node->is_object() || !solarSkyMask || !(clouds.least >= 0.0f && clouds.least <= clouds.most && clouds.most <= 1.0f) || !(clouds.seconds >= 0.0f)) {
			result.errors.push_back("clouds need a solarSkyMask, and shares of the sky from 0 to 1 with least below most.");
			return result;
		}
	}
	target.setClouds(clouds);
	const auto sunRays = readDouble(worldNode, "sunRays", 0.0);
	if (!(sunRays >= 0.0 && sunRays <= 5.0)) {
		result.errors.push_back("sunRays must be a strength from 0 to 5.");
		return result;
	}
	target.setSunRays(static_cast<float>(sunRays));
	target.setColumns(std::move(decorativeColumns));

	for (int blockId = 0; blockId < 256; ++blockId) {
		if (parsedPresent[blockId]) {
			target.setBlockDefinition(
				static_cast<BlockId>(blockId), std::move(parsedBlocks[blockId]));
		}
	}

	for (int row = 0; row < rows; ++row) {
		for (int column = 0; column < columns; ++column) {
			target.setBlockId(row, column, blockIds[row][column]);
		}
	}
	target.setSurfaceMaterials(std::move(surfaceMaterials));
	target.setWallMaterials(std::move(wallMaterials));
	target.setModels(std::move(models));
	target.setSpriteModels(std::move(spriteModels));
	for (auto& vapor : vapors) {
		vapor.at[1] += static_cast<float>(target.groundHeightAt(vapor.at[0], vapor.at[2]));
	}
	target.setVapors(std::move(vapors));
	for (auto& beam : beams) {
		beam.at[1] += static_cast<float>(target.groundHeightAt(beam.at[0], beam.at[2]));
	}
	target.setBeams(std::move(beams));

	result.success = result.errors.empty();
	return result;
}
