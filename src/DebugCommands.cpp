#include "DebugCommands.h"
#include "Console.h"
#include "Internal.h"

#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Gyros {

	using Args = std::span<const std::string_view>;

	struct FieldPath {
		DWORD type;
		const ComponentInfo* info;
		const FieldInfo* field;
		int element;
	};

	enum class Operator {
		SET, ADD, SUBTRACT
	};

	static UUID s_selected = UUID(0);
	static const ComponentInfo DEFAULT_INFO{};

	static bool EqualsIgnoreCase(std::string_view a, std::string_view b) {
		return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
			return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
		});
	}

	static std::string Join(Args tokens) {
		std::string result;
		for (std::string_view token : tokens) {
			if (!result.empty()) {
				result += ' ';
			}
			result += token;
		}
		return result;
	}

	static std::string HexId(UUID id) {
		char buffer[17];
		std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(id.GetValue()));
		return buffer;
	}

	static std::string ShortId(UUID id) {
		return "#" + HexId(id).substr(0, 8);
	}

	static bool MatchesIdPrefix(UUID id, std::string_view token) {
		if (!token.empty() && token.front() == '#') {
			token.remove_prefix(1);
		}
		if (token.empty() || token.size() > 16 || !std::all_of(token.begin(), token.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; })) {
			return false;
		}
		std::string hex = HexId(id);
		return EqualsIgnoreCase(std::string_view(hex).substr(0, token.size()), token);
	}

	static std::string ReadName(const char (&name)[64]) {
		return std::string(name, strnlen(name, sizeof(name)));
	}

	static std::string EntityName(ECS& ecs, UUID entity) {
		auto* name = reinterpret_cast<NameComponent*>(ecs.GetComponent(entity, NAME_COMPONENT));
		if (name && name->name[0] != '\0') {
			return ReadName(name->name);
		}
		return ShortId(entity);
	}

	static std::vector<DWORD> SortedTypes(const ECS& ecs) {
		std::vector<DWORD> types;
		for (const auto& [type, pool] : ecs.GetPools()) {
			types.push_back(type);
		}
		std::sort(types.begin(), types.end());
		return types;
	}

	static std::string TypeName(const ECS& ecs, DWORD type) {
		const ComponentInfo& info = ecs.GetPools().at(type).info;
		if (info.name == DEFAULT_INFO.name) {
			return info.name + " (" + std::to_string(type) + ")";
		}
		return info.name;
	}

	static bool EntityExists(const ECS& ecs, UUID entity) {
		if (entity == UUID(0)) {
			return false;
		}
		for (const auto& [type, pool] : ecs.GetPools()) {
			if (pool.components.contains(entity)) {
				return true;
			}
		}
		return false;
	}

	static std::vector<UUID> AllEntities(const ECS& ecs) {
		std::unordered_set<UUID> seen;
		std::vector<UUID> entities;
		for (const auto& [type, pool] : ecs.GetPools()) {
			for (const auto& [entity, component] : pool.components) {
				if (seen.insert(entity).second) {
					entities.push_back(entity);
				}
			}
		}
		return entities;
	}

	static std::optional<UUID> FindEntity(ECS& ecs, std::string_view token) {
		for (const auto& [entity, component] : ecs.GetComponents(NAME_COMPONENT).components) {
			if (EqualsIgnoreCase(ReadName(reinterpret_cast<const NameComponent*>(component.payload)->name), token)) {
				return entity;
			}
		}
		std::vector<UUID> matches;
		for (UUID entity : AllEntities(ecs)) {
			if (MatchesIdPrefix(entity, token)) {
				matches.push_back(entity);
			}
		}
		if (matches.size() == 1) {
			return matches.front();
		}
		if (matches.empty()) {
			Console::Print("No entity named '" + std::string(token) + "'");
		} else {
			Console::Print("'" + std::string(token) + "' matches " + std::to_string(matches.size()) + " entities; use a longer id");
		}
		return std::nullopt;
	}

	static std::optional<DWORD> FindComponentType(const ECS& ecs, std::string_view name) {
		for (const auto& [type, pool] : ecs.GetPools()) {
			if (pool.info.name != DEFAULT_INFO.name && EqualsIgnoreCase(pool.info.name, name)) {
				return type;
			}
		}
		return std::nullopt;
	}

	static bool IsComponentPath(const ECS& ecs, std::string_view token) {
		return FindComponentType(ecs, token.substr(0, token.find('.'))).has_value();
	}

	static std::optional<FieldPath> ParsePath(const ECS& ecs, std::string_view token) {
		size_t dot = token.find('.');
		std::string_view componentName = token.substr(0, dot);
		std::optional<DWORD> type = FindComponentType(ecs, componentName);
		if (!type) {
			Console::Print("Unknown component '" + std::string(componentName) + "', see /types");
			return std::nullopt;
		}
		const ComponentInfo* info = &ecs.GetPools().at(*type).info;
		if (dot == std::string_view::npos) {
			return FieldPath{ *type, info, nullptr, -1 };
		}
		std::string_view rest = token.substr(dot + 1);
		size_t elementDot = rest.find('.');
		std::string_view fieldName = rest.substr(0, elementDot);
		for (const FieldInfo& field : info->fields) {
			if (!EqualsIgnoreCase(field.name, fieldName)) {
				continue;
			}
			if (elementDot == std::string_view::npos) {
				return FieldPath{ *type, info, &field, -1 };
			}
			std::string_view elementName = rest.substr(elementDot + 1);
			int element = -1;
			if (EqualsIgnoreCase(elementName, "x") || EqualsIgnoreCase(elementName, "r")) {
				element = 0;
			} else if (EqualsIgnoreCase(elementName, "y") || EqualsIgnoreCase(elementName, "g")) {
				element = 1;
			} else if (EqualsIgnoreCase(elementName, "z") || EqualsIgnoreCase(elementName, "b")) {
				element = 2;
			}
			if (element < 0 || (field.type != FieldType::VEC3 && field.type != FieldType::DIRECTION)) {
				Console::Print("'" + std::string(elementName) + "' is not an element of " + info->name + "." + field.name + "; vectors take .x/.y/.z (or .r/.g/.b)");
				return std::nullopt;
			}
			return FieldPath{ *type, info, &field, element };
		}
		Console::Print("Component '" + info->name + "' has no field '" + std::string(fieldName) + "', see /types");
		return std::nullopt;
	}

	static std::optional<UUID> TakeTarget(ECS& ecs, Args& args, bool explicitEntity) {
		if (explicitEntity) {
			std::optional<UUID> entity = FindEntity(ecs, args.front());
			args = args.subspan(1);
			return entity;
		}
		if (!EntityExists(ecs, s_selected)) {
			s_selected = UUID(0);
			Console::Print("No entity selected; use /sel <entity> or name one first");
			return std::nullopt;
		}
		return s_selected;
	}

	static const char* FieldTypeName(FieldType type) {
		switch (type) {
			case FieldType::FLOAT: return "float";
			case FieldType::ANGLE: return "angle (degrees)";
			case FieldType::VEC3: return "vec3";
			case FieldType::DIRECTION: return "direction (normalized vec3)";
			case FieldType::ROTATION: return "rotation (axis vec3 + degrees)";
			case FieldType::MAT4: return "mat4 (read-only)";
			case FieldType::BOOL: return "bool";
			case FieldType::MODEL: return "model asset";
			case FieldType::TEXTURE: return "texture asset";
			case FieldType::CUBEMAP: return "cubemap asset";
			case FieldType::NAME: return "name";
		}
		return "?";
	}

	static bool AssetMatchesType(AssetSource source, FieldType type) {
		switch (type) {
			case FieldType::MODEL: return source == AssetSource::MESH_FILE || source == AssetSource::SPHERE;
			case FieldType::TEXTURE: return source == AssetSource::TEXTURE_FILE;
			case FieldType::CUBEMAP: return source == AssetSource::ENVIRONMENT_SKYBOX || source == AssetSource::ENVIRONMENT_IRRADIANCE || source == AssetSource::ENVIRONMENT_PREFILTERED;
			default: return false;
		}
	}

	static std::string AssetName(const LoadParams& params) {
		std::string stem = params.path.stem().string();
		switch (params.source) {
			case AssetSource::SPHERE: return "sphere";
			case AssetSource::ENVIRONMENT_SKYBOX: return stem + "_skybox";
			case AssetSource::ENVIRONMENT_IRRADIANCE: return stem + "_irradiance";
			case AssetSource::ENVIRONMENT_PREFILTERED: return stem + "_prefiltered";
			default: return stem;
		}
	}

	static std::string AssetName(const AssetRegistry& assets, UUID id) {
		if (id == UUID(0)) {
			return "none";
		}
		auto it = assets.GetLoadParams().find(id);
		if (it == assets.GetLoadParams().end()) {
			return ShortId(id) + " (missing)";
		}
		return AssetName(it->second);
	}

	static std::optional<UUID> FindAsset(const AssetRegistry& assets, std::string_view token, FieldType type) {
		if (EqualsIgnoreCase(token, "none")) {
			return UUID(0);
		}
		std::vector<UUID> matches;
		for (const auto& [id, params] : assets.GetLoadParams()) {
			if (AssetMatchesType(params.source, type) && (EqualsIgnoreCase(AssetName(params), token) || MatchesIdPrefix(id, token))) {
				matches.push_back(id);
			}
		}
		if (matches.size() == 1) {
			return matches.front();
		}
		if (matches.empty()) {
			Console::Print(std::string("No ") + FieldTypeName(type) + " named '" + std::string(token) + "'");
		} else {
			Console::Print("'" + std::string(token) + "' matches " + std::to_string(matches.size()) + " assets; use an id");
		}
		return std::nullopt;
	}

	static std::string FormatFloat(float value) {
		if (std::abs(value) < 1e-5f) {
			value = 0.0f;
		}
		std::ostringstream stream;
		stream << value;
		return stream.str();
	}

	static std::string FormatVec3(const glm::vec3& value) {
		return "{" + FormatFloat(value.x) + ", " + FormatFloat(value.y) + ", " + FormatFloat(value.z) + "}";
	}

	template <typename T>
	static T ReadAt(const BYTE* payload, const FieldInfo& field) {
		T value;
		std::memcpy(&value, payload + field.offset, sizeof(T));
		return value;
	}

	template <typename T>
	static void WriteAt(BYTE* payload, const FieldInfo& field, const T& value) {
		std::memcpy(payload + field.offset, &value, sizeof(T));
	}

	static std::string FormatField(const BYTE* payload, const FieldInfo& field, const AssetRegistry& assets) {
		switch (field.type) {
			case FieldType::FLOAT:
				return FormatFloat(ReadAt<float>(payload, field));
			case FieldType::ANGLE:
				return FormatFloat(glm::degrees(ReadAt<float>(payload, field))) + " deg";
			case FieldType::VEC3:
			case FieldType::DIRECTION:
				return FormatVec3(ReadAt<glm::vec3>(payload, field));
			case FieldType::ROTATION: {
				glm::quat rotation = glm::normalize(glm::quat_cast(ReadAt<glm::mat3>(payload, field)));
				if (rotation.w < 0.0f) {
					rotation = -rotation;
				}
				float angle = glm::degrees(glm::angle(rotation));
				glm::vec3 axis = angle < 1e-3f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::axis(rotation);
				return FormatVec3(axis) + " " + FormatFloat(angle) + " deg";
			}
			case FieldType::MAT4: {
				glm::mat4 matrix = ReadAt<glm::mat4>(payload, field);
				std::string text = "[";
				for (int row = 0; row < 4; ++row) {
					for (int column = 0; column < 4; ++column) {
						text += FormatFloat(matrix[column][row]);
						text += column < 3 ? " " : (row < 3 ? "; " : "]");
					}
				}
				return text;
			}
			case FieldType::BOOL:
				return ReadAt<bool>(payload, field) ? "true" : "false";
			case FieldType::MODEL:
			case FieldType::TEXTURE:
			case FieldType::CUBEMAP:
				return AssetName(assets, ReadAt<UUID>(payload, field));
			case FieldType::NAME: {
				char name[64];
				std::memcpy(name, payload + field.offset, sizeof(name));
				return "\"" + ReadName(name) + "\"";
			}
		}
		return "?";
	}

	static std::optional<bool> ParseBool(std::string_view text) {
		if (EqualsIgnoreCase(text, "true") || EqualsIgnoreCase(text, "on") || text == "1") {
			return true;
		}
		if (EqualsIgnoreCase(text, "false") || EqualsIgnoreCase(text, "off") || text == "0") {
			return false;
		}
		return std::nullopt;
	}

	static float Apply(Operator op, float current, float value) {
		switch (op) {
			case Operator::ADD: return current + value;
			case Operator::SUBTRACT: return current - value;
			default: return value;
		}
	}

	static glm::vec3 Apply(Operator op, const glm::vec3& current, const glm::vec3& value) {
		switch (op) {
			case Operator::ADD: return current + value;
			case Operator::SUBTRACT: return current - value;
			default: return value;
		}
	}

	static bool WriteField(BYTE* payload, const FieldInfo& field, int element, Operator op, std::string_view value, const AssetRegistry& assets) {
		if (value.empty()) {
			return false;
		}
		bool arithmetic = element >= 0 || field.type == FieldType::FLOAT || field.type == FieldType::ANGLE || field.type == FieldType::VEC3
			|| field.type == FieldType::DIRECTION || field.type == FieldType::ROTATION;
		if (op != Operator::SET && !arithmetic) {
			Console::Print(std::string(op == Operator::ADD ? "'+='" : "'-='") + " is not supported for " + FieldTypeName(field.type) + " fields");
			return true;
		}

		switch (field.type) {
			case FieldType::FLOAT:
			case FieldType::ANGLE: {
				std::optional<float> parsed = Console::ParseFloat(value);
				if (!parsed) {
					return false;
				}
				float amount = field.type == FieldType::ANGLE ? glm::radians(*parsed) : *parsed;
				WriteAt(payload, field, Apply(op, ReadAt<float>(payload, field), amount));
				return true;
			}
			case FieldType::VEC3:
			case FieldType::DIRECTION: {
				glm::vec3 result = ReadAt<glm::vec3>(payload, field);
				if (element >= 0) {
					std::optional<float> parsed = Console::ParseFloat(value);
					if (!parsed) {
						return false;
					}
					result[element] = Apply(op, result[element], *parsed);
				} else {
					std::optional<glm::vec3> parsed = Console::ParseVec3(value);
					if (!parsed) {
						return false;
					}
					result = Apply(op, result, *parsed);
				}
				if (field.type == FieldType::DIRECTION) {
					if (glm::dot(result, result) <= 0.0f) {
						Console::Print("A direction must be non-zero");
						return true;
					}
					result = glm::normalize(result);
				}
				WriteAt(payload, field, result);
				return true;
			}
			case FieldType::ROTATION: {
				size_t split = value.find_last_of(" \t");
				if (split == std::string_view::npos) {
					return false;
				}
				std::optional<float> angle = Console::ParseFloat(value.substr(split + 1));
				std::optional<glm::vec3> axis = Console::ParseVec3(value.substr(0, split));
				if (!angle || !axis) {
					return false;
				}
				if (glm::dot(*axis, *axis) <= 0.0f) {
					Console::Print("The rotation axis must be non-zero");
					return true;
				}
				float radians = glm::radians(op == Operator::SUBTRACT ? -*angle : *angle);
				glm::mat3 rotation = glm::mat3_cast(glm::angleAxis(radians, glm::normalize(*axis)));
				if (op != Operator::SET) {
					rotation = rotation * ReadAt<glm::mat3>(payload, field);
				}
				WriteAt(payload, field, rotation);
				return true;
			}
			case FieldType::MAT4:
				Console::Print("This field is read-only");
				return true;
			case FieldType::BOOL: {
				std::optional<bool> parsed = ParseBool(value);
				if (!parsed) {
					return false;
				}
				WriteAt(payload, field, *parsed);
				return true;
			}
			case FieldType::MODEL:
			case FieldType::TEXTURE:
			case FieldType::CUBEMAP: {
				if (value.find_first_of(" \t") != std::string_view::npos) {
					return false;
				}
				std::optional<UUID> id = FindAsset(assets, value, field.type);
				if (id) {
					WriteAt(payload, field, *id);
				}
				return true;
			}
			case FieldType::NAME:
				return false;
		}
		return false;
	}

	static std::optional<std::string> ValidateComponent(DWORD type, const BYTE* payload) {
		if (type == SPOT_LIGHT_COMPONENT) {
			SpotLightComponent light;
			std::memcpy(&light, payload, sizeof(light));
			if (light.theta <= 0.0f || light.theta >= glm::radians(89.0f) || light.innerTheta < 0.0f || light.innerTheta >= light.theta) {
				return "spotlight angles must satisfy 0 <= innerTheta < theta < 89 degrees";
			}
			if (light.maxDist <= 0.1f) {
				return "spotlight maxDist must be greater than 0.1";
			}
		}
		if (type == POINT_LIGHT_COMPONENT) {
			PointLightComponent light;
			std::memcpy(&light, payload, sizeof(light));
			if (light.maxDist <= 0.05f) {
				return "pointlight maxDist must be greater than 0.05";
			}
		}
		return std::nullopt;
	}

	static bool ValidateName(ECS& ecs, UUID self, std::string_view name) {
		if (name.empty() || name.size() > MAX_ENTITY_NAME_LENGTH) {
			Console::Print("Names must be 1-" + std::to_string(MAX_ENTITY_NAME_LENGTH) + " characters");
			return false;
		}
		if (name.front() == '#' || std::any_of(name.begin(), name.end(), [](char c) { return c == '.' || std::isspace(static_cast<unsigned char>(c)) != 0; })) {
			Console::Print("Names must not start with '#' or contain spaces or '.'");
			return false;
		}
		if (FindComponentType(ecs, name)) {
			Console::Print("'" + std::string(name) + "' is a component type name");
			return false;
		}
		for (const auto& [entity, component] : ecs.GetComponents(NAME_COMPONENT).components) {
			if (entity != self && EqualsIgnoreCase(ReadName(reinterpret_cast<const NameComponent*>(component.payload)->name), name)) {
				Console::Print("'" + std::string(name) + "' is already used");
				return false;
			}
		}
		return true;
	}

	static void PrintComponent(ECS& ecs, const AssetRegistry& assets, UUID entity, DWORD type, const FieldInfo* only, int element = -1) {
		const ComponentInfo& info = ecs.GetPools().at(type).info;
		const BYTE* payload = ecs.GetComponent(entity, type);
		if (only && element >= 0) {
			static constexpr const char* ELEMENTS[3] = { "x", "y", "z" };
			Console::Print(EntityName(ecs, entity) + " " + info.name + "." + only->name + "." + ELEMENTS[element] + " = "
				+ FormatFloat(ReadAt<glm::vec3>(payload, *only)[element]));
			return;
		}
		if (only) {
			Console::Print(EntityName(ecs, entity) + " " + info.name + "." + only->name + " = " + FormatField(payload, *only, assets));
			return;
		}
		std::string text = "  " + TypeName(ecs, type);
		for (const FieldInfo& field : info.fields) {
			text += "\n    " + field.name + " = " + FormatField(payload, field, assets);
		}
		Console::Print(text);
	}

	void RegisterDebugCommands(ECS& ecs, AssetRegistry& assets, std::function<bool(UUID)> isProtected) {
		s_selected = UUID(0);

		Console::RegisterCommand("ents", "list entities and their components", "[component]", [&ecs](Args args) {
			if (args.size() > 1) {
				return false;
			}
			std::vector<UUID> entities;
			if (args.empty()) {
				entities = AllEntities(ecs);
			} else {
				std::optional<DWORD> type = FindComponentType(ecs, args.front());
				if (!type) {
					Console::Print("Unknown component '" + std::string(args.front()) + "', see /types");
					return true;
				}
				for (const auto& [entity, component] : ecs.GetComponents(*type).components) {
					entities.push_back(entity);
				}
			}
			std::vector<std::pair<std::string, UUID>> rows;
			for (UUID entity : entities) {
				rows.emplace_back(EntityName(ecs, entity), entity);
			}
			std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
			std::vector<DWORD> types = SortedTypes(ecs);
			std::string text;
			for (const auto& [name, entity] : rows) {
				std::string components;
				for (DWORD type : types) {
					if (type != NAME_COMPONENT && ecs.HasComponent(entity, type)) {
						components += (components.empty() ? "" : ", ") + TypeName(ecs, type);
					}
				}
				text += (entity == s_selected ? "* " : "  ") + name + "  [" + components + "]\n";
			}
			text += std::to_string(rows.size()) + (rows.size() == 1 ? " entity" : " entities");
			Console::Print(text);
			return true;
		});

		Console::RegisterCommand("sel", "select an entity by name or #id (no argument: show the selection)", "[entity]", [&ecs](Args args) {
			if (args.size() > 1) {
				return false;
			}
			if (args.empty()) {
				Console::Print(EntityExists(ecs, s_selected) ? "selected " + EntityName(ecs, s_selected) : "no entity selected");
				return true;
			}
			std::optional<UUID> entity = FindEntity(ecs, args.front());
			if (entity) {
				s_selected = *entity;
				Console::Print("selected " + EntityName(ecs, *entity));
			}
			return true;
		});

		Console::RegisterCommand("inspect", "print every component and field of an entity", "[entity]", [&ecs, &assets](Args args) {
			if (args.size() > 1) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, args.size() == 1);
			if (!entity) {
				return true;
			}
			Console::Print(EntityName(ecs, *entity) + " (#" + HexId(*entity) + ")");
			for (DWORD type : SortedTypes(ecs)) {
				if (ecs.HasComponent(*entity, type)) {
					PrintComponent(ecs, assets, *entity, type, nullptr);
				}
			}
			return true;
		});

		Console::RegisterCommand("get", "print a component or one field", "[entity] <component>[.field[.x|y|z]]", [&ecs, &assets](Args args) {
			if (args.empty() || args.size() > 2) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, args.size() == 2);
			if (!entity) {
				return true;
			}
			std::optional<FieldPath> path = ParsePath(ecs, args.front());
			if (!path) {
				return true;
			}
			if (!ecs.HasComponent(*entity, path->type)) {
				Console::Print(EntityName(ecs, *entity) + " has no " + path->info->name + " component");
				return true;
			}
			if (!path->field) {
				Console::Print(EntityName(ecs, *entity));
			}
			PrintComponent(ecs, assets, *entity, path->type, path->field, path->element);
			return true;
		});

		Console::RegisterCommand("set", "set a field; numbers, vectors (and their .x/.y/.z) and rotations accept '+=' / '-='", "[entity] <component>.<field>[.x|y|z] [= | += | -=] <value>", [&ecs, &assets](Args args) {
			if (args.empty()) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, !IsComponentPath(ecs, args.front()));
			if (!entity) {
				return true;
			}
			std::string command = Join(args);
			size_t pathEnd = std::min(command.find_first_of(" \t+-="), command.size());
			std::string_view rest = command;
			std::string_view pathText = rest.substr(0, pathEnd);
			rest.remove_prefix(pathEnd);
			while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front()))) {
				rest.remove_prefix(1);
			}
			Operator op = Operator::SET;
			if (rest.starts_with("+=")) {
				op = Operator::ADD;
				rest.remove_prefix(2);
			} else if (rest.starts_with("-=")) {
				op = Operator::SUBTRACT;
				rest.remove_prefix(2);
			} else if (rest.starts_with("=")) {
				rest.remove_prefix(1);
			}
			while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front()))) {
				rest.remove_prefix(1);
			}
			if (pathText.empty() || rest.empty()) {
				return false;
			}
			std::optional<FieldPath> path = ParsePath(ecs, pathText);
			if (!path) {
				return true;
			}
			if (!path->field) {
				return false;
			}
			BYTE* payload = ecs.GetComponent(*entity, path->type);
			if (!payload) {
				Console::Print(EntityName(ecs, *entity) + " has no " + path->info->name + " component");
				return true;
			}
			if (path->field->type == FieldType::NAME) {
				if (op != Operator::SET || !ValidateName(ecs, *entity, rest)) {
					return op == Operator::SET;
				}
				NameComponent name = MakeNameComponent(rest);
				std::memcpy(payload + path->field->offset, name.name, sizeof(name.name));
				PrintComponent(ecs, assets, *entity, path->type, path->field);
				return true;
			}
			Component edited;
			std::memcpy(edited.payload, payload, COMPONENT_PAYLOAD_SIZE);
			Component original = edited;
			if (!WriteField(edited.payload, *path->field, path->element, op, rest, assets)) {
				return false;
			}
			if (std::memcmp(edited.payload, original.payload, COMPONENT_PAYLOAD_SIZE) == 0) {
				return true;
			}
			if (std::optional<std::string> error = ValidateComponent(path->type, edited.payload)) {
				Console::Print("Rejected: " + *error);
				return true;
			}
			std::memcpy(payload, edited.payload, COMPONENT_PAYLOAD_SIZE);
			PrintComponent(ecs, assets, *entity, path->type, path->field, path->element);
			return true;
		});

		Console::RegisterCommand("rename", "set an entity's name (adds a name component if missing)", "[entity] <name>", [&ecs](Args args) {
			if (args.empty() || args.size() > 2) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, args.size() == 2);
			if (!entity || !ValidateName(ecs, *entity, args.front())) {
				return true;
			}
			std::string previous = EntityName(ecs, *entity);
			NameComponent name = MakeNameComponent(args.front());
			ecs.AddComponent(*entity, NAME_COMPONENT, &name, sizeof(name));
			Console::Print(previous + " renamed to " + EntityName(ecs, *entity));
			return true;
		});

		Console::RegisterCommand("destroy", "remove an entity and all its components", "[entity]", [&ecs, isProtected](Args args) {
			if (args.size() > 1) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, args.size() == 1);
			if (!entity) {
				return true;
			}
			std::string name = EntityName(ecs, *entity);
			if (isProtected && isProtected(*entity)) {
				Console::Print("Cannot destroy " + name + ": it is protected");
				return true;
			}
			ecs.DestroyEntity(*entity);
			if (s_selected == *entity) {
				s_selected = UUID(0);
			}
			Console::Print("destroyed " + name);
			return true;
		});

		Console::RegisterCommand("dup", "duplicate an entity with all its components and select the copy", "[entity]", [&ecs](Args args) {
			if (args.size() > 1) {
				return false;
			}
			std::optional<UUID> entity = TakeTarget(ecs, args, args.size() == 1);
			if (!entity) {
				return true;
			}
			UUID copy;
			for (DWORD type : SortedTypes(ecs)) {
				const BYTE* payload = ecs.GetComponent(*entity, type);
				if (!payload || type == NAME_COMPONENT) {
					continue;
				}
				Component component;
				std::memcpy(component.payload, payload, COMPONENT_PAYLOAD_SIZE);
				ecs.AddComponent(copy, type, component.payload);
			}
			if (auto* name = reinterpret_cast<NameComponent*>(ecs.GetComponent(*entity, NAME_COMPONENT))) {
				std::string base = ReadName(name->name).substr(0, MAX_ENTITY_NAME_LENGTH - 8) + "_copy";
				std::string candidate = base;
				for (int index = 2; FindComponentType(ecs, candidate) || std::any_of(
					ecs.GetComponents(NAME_COMPONENT).components.begin(), ecs.GetComponents(NAME_COMPONENT).components.end(),
					[&](const auto& entry) { return EqualsIgnoreCase(ReadName(reinterpret_cast<const NameComponent*>(entry.second.payload)->name), candidate); }); ++index) {
					candidate = base + std::to_string(index);
				}
				NameComponent copyName = MakeNameComponent(candidate);
				ecs.AddComponent(copy, NAME_COMPONENT, &copyName, sizeof(copyName));
			}
			s_selected = copy;
			Console::Print("duplicated " + EntityName(ecs, *entity) + " as " + EntityName(ecs, copy) + " (selected)");
			return true;
		});

		Console::RegisterCommand("types", "list component types and their fields", "", [&ecs](Args args) {
			if (!args.empty()) {
				return false;
			}
			std::string text = "Component types:";
			for (DWORD type : SortedTypes(ecs)) {
				const ComponentInfo& info = ecs.GetPools().at(type).info;
				text += "\n  " + TypeName(ecs, type);
				for (const FieldInfo& field : info.fields) {
					text += "\n    " + field.name + ": " + FieldTypeName(field.type);
				}
			}
			Console::Print(text);
			return true;
		});
	}
}
