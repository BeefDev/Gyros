#include "Console.h"
#include "Event.h"
#include "Gyros.h"
#include "Internal.h"
#include "Mesh.h"
#include "Shader.h"
#include "Texture.h"

#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include <stb_truetype.h>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <deque>
#include <exception>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Gyros::Console {

	struct Command {
		std::string usage;
		std::string description;
		std::function<bool(std::string_view)> handler;
	};

	struct LogLine {
		std::string text;
		double time;
		bool echo;
	};

	struct Vertex {
		glm::vec2 position;
		glm::vec2 uv;
		glm::vec4 color;
	};

	enum class Mode {
		CLOSED, SMALL, LARGE
	};

	constexpr int ATLAS_SIZE = 512;
	constexpr int ATLAS_HEIGHT = ATLAS_SIZE + 2;
	constexpr int FIRST_GLYPH = 32;
	constexpr int GLYPH_COUNT = 95;
	constexpr size_t MAX_LOG_LINES = 1000;
	constexpr size_t MAX_HISTORY = 100;
	constexpr int SCROLL_STEP = 3;
	constexpr int MAX_RECENT_LINES = 4;
	constexpr double RECENT_SECONDS = 6.0;
	constexpr double RECENT_FADE_SECONDS = 1.0;
	constexpr float LARGE_PANEL_FRACTION = 0.45f;
	const glm::vec4 SMALL_BACKGROUND(0.0f, 0.0f, 0.0f, 0.75f);
	const glm::vec4 LARGE_BACKGROUND(0.0f, 0.0f, 0.0f, 0.85f);
	const glm::vec4 TEXT_COLOR(0.92f, 0.92f, 0.92f, 1.0f);
	const glm::vec4 ECHO_COLOR(0.55f, 0.75f, 1.0f, 1.0f);
	const glm::vec4 DIM_COLOR(1.0f, 1.0f, 1.0f, 0.3f);

	static std::map<std::string, Command> s_registry;
	static bool s_quitRequested = false;

	static Mode s_mode = Mode::CLOSED;
	static std::string s_input;
	static size_t s_cursor = 0;
	static size_t s_inputScroll = 0;
	static double s_caretTime = 0.0;
	static std::vector<std::string> s_history;
	static int s_historyIndex = -1;
	static std::string s_draft;
	static std::deque<LogLine> s_log;
	static int s_scroll = 0;

	static std::unique_ptr<Texture> s_atlas;
	static std::unique_ptr<Shader> s_shader;
	static std::unique_ptr<VertexContainer> s_quads;
	static stbtt_packedchar s_glyphs[GLYPH_COUNT];
	static float s_ascent = 0.0f;
	static float s_lineHeight = 0.0f;
	static float s_advance = 0.0f;
	static std::vector<Vertex> s_vertices;
	static std::vector<DWORD> s_indices;

	static bool IsSpace(char c) {
		return std::isspace(static_cast<unsigned char>(c)) != 0;
	}

	static bool IsContinuationByte(char c) {
		return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
	}

	static std::string_view Trim(std::string_view text) {
		while (!text.empty() && IsSpace(text.front())) {
			text.remove_prefix(1);
		}
		while (!text.empty() && IsSpace(text.back())) {
			text.remove_suffix(1);
		}
		return text;
	}

	std::optional<float> ParseFloat(std::string_view text) {
		text = Trim(text);
		if (!text.empty() && text.front() == '+') {
			text.remove_prefix(1);
		}
		if (text.empty()) {
			return std::nullopt;
		}
		float value = 0.0f;
		auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
		if (error != std::errc() || end != text.data() + text.size() || !std::isfinite(value)) {
			return std::nullopt;
		}
		return value;
	}

	std::optional<glm::vec3> ParseVec3(std::string_view text) {
		text = Trim(text);
		if (!text.empty() && text.front() == '{') {
			if (text.size() < 2 || text.back() != '}') {
				return std::nullopt;
			}
			text = text.substr(1, text.size() - 2);
		}

		bool commaSeparated = text.find(',') != std::string_view::npos;
		glm::vec3 result(0.0f);
		int count = 0;
		size_t position = 0;
		while (position <= text.size()) {
			size_t end = position;
			while (end < text.size() && (commaSeparated ? text[end] != ',' : !IsSpace(text[end]))) {
				++end;
			}
			std::string_view token = text.substr(position, end - position);
			if (commaSeparated || !token.empty()) {
				std::optional<float> value = ParseFloat(token);
				if (!value || count == 3) {
					return std::nullopt;
				}
				result[count++] = *value;
			}
			position = end + 1;
		}
		if (count != 3) {
			return std::nullopt;
		}
		return result;
	}

	static std::string ToLower(std::string_view text) {
		std::string result(text);
		std::transform(result.begin(), result.end(), result.begin(), [](char c) {
			return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
		});
		return result;
	}

	static bool IsBuiltIn(const std::string& name) {
		return name == "help" || name == "clear" || name == "quit";
	}

	static void AddLogLine(std::string text, bool echo) {
		s_log.push_back(LogLine{ std::move(text), glfwGetTime(), echo });
		if (s_scroll > 0) {
			++s_scroll;
		}
		while (s_log.size() > MAX_LOG_LINES) {
			s_log.pop_front();
		}
		s_scroll = std::min(s_scroll, std::max(0, static_cast<int>(s_log.size()) - 1));
	}

	void Print(std::string_view text) {
		std::cout << text;
		if (text.empty() || text.back() != '\n') {
			std::cout << '\n';
		} else {
			text.remove_suffix(1);
		}
		size_t start = 0;
		while (true) {
			size_t end = text.find('\n', start);
			std::string_view line = text.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start);
			if (!line.empty() && line.back() == '\r') {
				line.remove_suffix(1);
			}
			AddLogLine(std::string(line), false);
			if (end == std::string_view::npos) {
				break;
			}
			start = end + 1;
		}
	}

	bool IsOpen() {
		return s_mode != Mode::CLOSED;
	}

	static void AddCommand(const std::string& name, std::string usage, const std::string& description, std::function<bool(std::string_view)> handler) {
		std::string key = ToLower(name);
		if (key.empty() || IsBuiltIn(key)) {
			throw std::invalid_argument("Console command name '" + name + "' is empty or reserved");
		}
		if (std::any_of(key.begin(), key.end(), IsSpace) || key.front() == '/') {
			throw std::invalid_argument("Console command name '" + name + "' must not contain whitespace or start with '/'");
		}
		s_registry[key] = Command{ std::move(usage), description, std::move(handler) };
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool()> handler) {
		AddCommand(name, "", description, [handler = std::move(handler)](std::string_view args) {
			return Trim(args).empty() && handler();
		});
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(float)> handler) {
		AddCommand(name, "<float>", description, [handler = std::move(handler)](std::string_view args) {
			std::optional<float> value = ParseFloat(args);
			return value.has_value() && handler(*value);
		});
	}

	void RegisterCommand(const std::string& name, const std::string& description, std::function<bool(const glm::vec3&)> handler) {
		AddCommand(name, "{x,y,z}", description, [handler = std::move(handler)](std::string_view args) {
			std::optional<glm::vec3> value = ParseVec3(args);
			return value.has_value() && handler(*value);
		});
	}

	static std::optional<std::vector<std::string_view>> Tokenize(std::string_view text) {
		std::vector<std::string_view> tokens;
		size_t position = 0;
		while (true) {
			while (position < text.size() && IsSpace(text[position])) {
				++position;
			}
			if (position >= text.size()) {
				return tokens;
			}
			char first = text[position];
			if (first == '"') {
				size_t end = text.find('"', position + 1);
				if (end == std::string_view::npos) {
					return std::nullopt;
				}
				tokens.push_back(text.substr(position + 1, end - position - 1));
				position = end + 1;
			} else if (first == '{') {
				size_t end = text.find('}', position + 1);
				if (end == std::string_view::npos) {
					return std::nullopt;
				}
				tokens.push_back(text.substr(position, end - position + 1));
				position = end + 1;
			} else {
				size_t end = position;
				while (end < text.size() && !IsSpace(text[end])) {
					++end;
				}
				tokens.push_back(text.substr(position, end - position));
				position = end;
			}
		}
	}

	void RegisterCommand(const std::string& name, const std::string& description, const std::string& usage, std::function<bool(std::span<const std::string_view>)> handler) {
		AddCommand(name, usage, description, [handler = std::move(handler)](std::string_view args) {
			std::optional<std::vector<std::string_view>> tokens = Tokenize(args);
			return tokens.has_value() && handler(std::span<const std::string_view>(*tokens));
		});
	}

	void UnregisterCommand(const std::string& name) {
		s_registry.erase(ToLower(name));
	}

	static void PrintHelp() {
		std::string text = "Commands:\n  /help - list commands\n  /clear - clear the console log\n  /quit - close the application";
		for (const auto& [name, command] : s_registry) {
			text += "\n  /" + name;
			if (!command.usage.empty()) {
				text += ' ' + command.usage;
			}
			if (!command.description.empty()) {
				text += " - " + command.description;
			}
		}
		Print(text);
	}

	static void Execute(std::string_view line) {
		line = Trim(line);
		if (line.empty()) {
			return;
		}
		if (line.front() != '/') {
			Print("Commands start with '/', type /help");
			return;
		}
		line.remove_prefix(1);

		size_t split = 0;
		while (split < line.size() && !IsSpace(line[split])) {
			++split;
		}
		std::string name = ToLower(line.substr(0, split));
		std::string_view args = line.substr(split);

		if (name == "help") {
			PrintHelp();
			return;
		}
		if (name == "clear") {
			s_log.clear();
			s_scroll = 0;
			return;
		}
		if (name == "quit") {
			s_quitRequested = true;
			return;
		}

		auto it = s_registry.find(name);
		if (it == s_registry.end()) {
			Print("Unknown command '/" + name + "', type /help");
			return;
		}

		std::function<bool(std::string_view)> handler = it->second.handler;
		std::string usage = it->second.usage;
		try {
			if (!handler(args)) {
				Print("Usage: /" + name + (usage.empty() ? "" : " ") + usage);
			}
		} catch (const std::exception& e) {
			Print("/" + name + " failed: " + e.what());
		}
	}

	static void ResetCaret() {
		s_caretTime = glfwGetTime();
	}

	static void SetInput(std::string text) {
		s_input = std::move(text);
		s_cursor = s_input.size();
		ResetCaret();
	}

	static void InsertText(std::string_view text) {
		std::string filtered;
		for (char c : text) {
			if (c == '\n' || c == '\r' || c == '\t') {
				filtered.push_back(' ');
			} else if (c >= 32 && c <= 126) {
				filtered.push_back(c);
			}
		}
		s_input.insert(s_cursor, filtered);
		s_cursor += filtered.size();
		ResetCaret();
	}

	static size_t PreviousWord(size_t position) {
		while (position > 0 && IsSpace(s_input[position - 1])) {
			--position;
		}
		while (position > 0 && !IsSpace(s_input[position - 1])) {
			--position;
		}
		return position;
	}

	static size_t NextWord(size_t position) {
		while (position < s_input.size() && !IsSpace(s_input[position])) {
			++position;
		}
		while (position < s_input.size() && IsSpace(s_input[position])) {
			++position;
		}
		return position;
	}

	static void Submit() {
		std::string line = s_input;
		SetInput("");
		s_historyIndex = -1;
		s_draft.clear();
		s_scroll = 0;
		if (Trim(line).empty()) {
			return;
		}
		if (s_history.empty() || s_history.back() != line) {
			s_history.push_back(line);
			if (s_history.size() > MAX_HISTORY) {
				s_history.erase(s_history.begin());
			}
		}
		std::cout << "> " << line << '\n';
		AddLogLine("> " + line, true);
		Execute(line);
	}

	static void HistoryUp() {
		if (s_history.empty()) {
			return;
		}
		if (s_historyIndex == -1) {
			s_draft = s_input;
			s_historyIndex = static_cast<int>(s_history.size()) - 1;
		} else if (s_historyIndex > 0) {
			--s_historyIndex;
		}
		SetInput(s_history[static_cast<size_t>(s_historyIndex)]);
	}

	static void HistoryDown() {
		if (s_historyIndex == -1) {
			return;
		}
		if (s_historyIndex + 1 < static_cast<int>(s_history.size())) {
			++s_historyIndex;
			SetInput(s_history[static_cast<size_t>(s_historyIndex)]);
		} else {
			s_historyIndex = -1;
			SetInput(s_draft);
		}
	}

	static int PageLines() {
		glm::ivec2 size = GetFramebufferSize();
		if (s_lineHeight <= 0.0f) {
			return 1;
		}
		return std::max(1, static_cast<int>(size.y * LARGE_PANEL_FRACTION / s_lineHeight) - 3);
	}

	static void ScrollLog(int lines) {
		s_scroll = std::clamp(s_scroll + lines, 0, std::max(0, static_cast<int>(s_log.size()) - 1));
	}

	static void HandleKey(int key, int mods) {
		bool control = (mods & GLFW_MOD_CONTROL) != 0;
		switch (key) {
			case GLFW_KEY_ENTER:
			case GLFW_KEY_KP_ENTER:
				Submit();
				break;
			case GLFW_KEY_ESCAPE:
				s_mode = Mode::CLOSED;
				break;
			case GLFW_KEY_BACKSPACE:
				if (s_cursor > 0) {
					size_t start = control ? PreviousWord(s_cursor) : s_cursor - 1;
					s_input.erase(start, s_cursor - start);
					s_cursor = start;
				}
				ResetCaret();
				break;
			case GLFW_KEY_DELETE:
				if (s_cursor < s_input.size()) {
					size_t end = control ? NextWord(s_cursor) : s_cursor + 1;
					s_input.erase(s_cursor, end - s_cursor);
				}
				ResetCaret();
				break;
			case GLFW_KEY_LEFT:
				if (s_cursor > 0) {
					s_cursor = control ? PreviousWord(s_cursor) : s_cursor - 1;
				}
				ResetCaret();
				break;
			case GLFW_KEY_RIGHT:
				if (s_cursor < s_input.size()) {
					s_cursor = control ? NextWord(s_cursor) : s_cursor + 1;
				}
				ResetCaret();
				break;
			case GLFW_KEY_HOME:
				s_cursor = 0;
				ResetCaret();
				break;
			case GLFW_KEY_END:
				s_cursor = s_input.size();
				ResetCaret();
				break;
			case GLFW_KEY_UP:
				HistoryUp();
				break;
			case GLFW_KEY_DOWN:
				HistoryDown();
				break;
			case GLFW_KEY_PAGE_UP:
				ScrollLog(PageLines());
				break;
			case GLFW_KEY_PAGE_DOWN:
				ScrollLog(-PageLines());
				break;
			case GLFW_KEY_V:
				if (control) {
					const char* clipboard = glfwGetClipboardString(nullptr);
					if (clipboard) {
						InsertText(clipboard);
					}
				}
				break;
			case GLFW_KEY_L:
				if (control) {
					s_log.clear();
					s_scroll = 0;
				}
				break;
			default:
				break;
		}
	}

	bool HandleEvent(Event& event) {
		if (!s_shader) {
			return false;
		}
		switch (event.type) {
			case KEY_USE_EVENT: {
				KeyUsePayload key;
				std::memcpy(&key, event.payload, sizeof(key));
				if (key.action == GLFW_RELEASE) {
					return false;
				}
				if (key.keyCode == GLFW_KEY_TAB) {
					if (key.action == GLFW_PRESS) {
						s_mode = s_mode == Mode::CLOSED ? Mode::SMALL : s_mode == Mode::SMALL ? Mode::LARGE : Mode::CLOSED;
						s_scroll = 0;
						ResetCaret();
					}
					return true;
				}
				if (s_mode == Mode::CLOSED) {
					return false;
				}
				HandleKey(key.keyCode, key.mods);
				return true;
			}
			case CHAR_EVENT: {
				if (s_mode == Mode::CLOSED) {
					return false;
				}
				CharPayload character;
				std::memcpy(&character, event.payload, sizeof(character));
				if (character.codepoint >= 32 && character.codepoint <= 126) {
					char c = static_cast<char>(character.codepoint);
					InsertText(std::string_view(&c, 1));
				}
				return true;
			}
			case MOUSE_SCROLL_EVENT: {
				if (s_mode != Mode::LARGE) {
					return false;
				}
				MouseScrollPayload scroll;
				std::memcpy(&scroll, event.payload, sizeof(scroll));
				if (scroll.scrollY > 0.0f) {
					ScrollLog(SCROLL_STEP);
				} else if (scroll.scrollY < 0.0f) {
					ScrollLog(-SCROLL_STEP);
				}
				return true;
			}
			default:
				return false;
		}
	}

	void Load(const std::filesystem::path& fontPath, const std::filesystem::path& shaderPath, float pixelHeight) {
		if (!(pixelHeight > 0.0f)) {
			throw std::invalid_argument("Console::Load: pixelHeight must be positive");
		}

		std::ifstream file(fontPath, std::ios::binary);
		if (!file) {
			throw std::runtime_error("Console::Load: failed to open font " + fontPath.string());
		}
		std::vector<unsigned char> font((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

		stbtt_fontinfo info;
		int offset = font.empty() ? -1 : stbtt_GetFontOffsetForIndex(font.data(), 0);
		if (offset < 0 || !stbtt_InitFont(&info, font.data(), offset)) {
			throw std::runtime_error("Console::Load: " + fontPath.string() + " is not a valid TrueType font");
		}

		std::vector<unsigned char> pixels(static_cast<size_t>(ATLAS_SIZE) * ATLAS_HEIGHT, 0);
		stbtt_pack_context pack;
		if (!stbtt_PackBegin(&pack, pixels.data(), ATLAS_SIZE, ATLAS_SIZE, ATLAS_SIZE, 1, nullptr)) {
			throw std::runtime_error("Console::Load: stbtt_PackBegin failed");
		}
		stbtt_packedchar glyphs[GLYPH_COUNT];
		int packed = stbtt_PackFontRange(&pack, font.data(), offset, pixelHeight, FIRST_GLYPH, GLYPH_COUNT, glyphs);
		stbtt_PackEnd(&pack);
		if (!packed) {
			throw std::runtime_error("Console::Load: the glyphs do not fit in the atlas; use a smaller pixelHeight");
		}
		std::fill(pixels.begin() + static_cast<std::ptrdiff_t>(ATLAS_SIZE) * ATLAS_SIZE, pixels.end(), static_cast<unsigned char>(255));

		int ascent = 0;
		int descent = 0;
		int lineGap = 0;
		stbtt_GetFontVMetrics(&info, &ascent, &descent, &lineGap);
		float scale = stbtt_ScaleForPixelHeight(&info, pixelHeight);

		auto atlas = std::make_unique<Texture>(TextureType::TEXTURE_2D, RenderTargetFormat::R_8, ATLAS_SIZE, ATLAS_HEIGHT);
		atlas->UploadData(ImageFormat::R, pixels.data(), pixels.size());
		auto shader = std::make_unique<Shader>(Shader::LoadShader(shaderPath));
		auto quads = std::make_unique<VertexContainer>(GeometryType::TRIANGLES);
		quads->Bind();
		quads->SetLayout({
			{ GL_FLOAT, 2, offsetof(Vertex, position) },
			{ GL_FLOAT, 2, offsetof(Vertex, uv) },
			{ GL_FLOAT, 4, offsetof(Vertex, color) },
		});

		s_atlas = std::move(atlas);
		s_shader = std::move(shader);
		s_quads = std::move(quads);
		std::memcpy(s_glyphs, glyphs, sizeof(glyphs));
		s_ascent = std::round(static_cast<float>(ascent) * scale);
		s_lineHeight = std::ceil(static_cast<float>(ascent - descent + lineGap) * scale);
		s_advance = glyphs['M' - FIRST_GLYPH].xadvance;
	}

	static void AddQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, const glm::vec4& color) {
		DWORD base = static_cast<DWORD>(s_vertices.size());
		s_vertices.push_back({ { x0, y0 }, { u0, v0 }, color });
		s_vertices.push_back({ { x1, y0 }, { u1, v0 }, color });
		s_vertices.push_back({ { x1, y1 }, { u1, v1 }, color });
		s_vertices.push_back({ { x0, y1 }, { u0, v1 }, color });
		s_indices.insert(s_indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
	}

	static void AddRect(float x0, float y0, float x1, float y1, const glm::vec4& color) {
		float u = 0.5f / ATLAS_SIZE;
		float v = (ATLAS_SIZE + 1.0f) / ATLAS_HEIGHT;
		AddQuad(x0, y0, x1, y1, u, v, u, v, color);
	}

	static void AddText(std::string_view text, float x, float top, const glm::vec4& color, float maxX) {
		float baseline = top + s_ascent;
		for (char c : text) {
			if (IsContinuationByte(c)) {
				continue;
			}
			if (x + s_advance > maxX + 0.5f) {
				return;
			}
			int glyph = static_cast<unsigned char>(c);
			if (glyph < FIRST_GLYPH) {
				glyph = ' ';
			} else if (glyph >= FIRST_GLYPH + GLYPH_COUNT) {
				glyph = '?';
			}
			if (glyph != ' ') {
				float quadX = x;
				float quadY = baseline;
				stbtt_aligned_quad quad;
				stbtt_GetPackedQuad(s_glyphs, ATLAS_SIZE, ATLAS_HEIGHT, glyph - FIRST_GLYPH, &quadX, &quadY, &quad, 1);
				AddQuad(quad.x0, quad.y0, quad.x1, quad.y1, quad.s0, quad.t0, quad.s1, quad.t1, color);
			}
			x += s_advance;
		}
	}

	static std::vector<std::string_view> Wrap(std::string_view text, size_t columns) {
		std::vector<std::string_view> chunks;
		size_t start = 0;
		size_t count = 0;
		for (size_t i = 0; i < text.size(); ++i) {
			if (IsContinuationByte(text[i])) {
				continue;
			}
			if (count == columns) {
				chunks.push_back(text.substr(start, i - start));
				start = i;
				count = 0;
			}
			++count;
		}
		chunks.push_back(text.substr(start));
		return chunks;
	}

	static void AddInputLine(float left, float top, float right) {
		AddText("> ", left, top, ECHO_COLOR, right);
		float textLeft = left + 2.0f * s_advance;
		size_t columns = static_cast<size_t>(std::max(1.0f, std::floor((right - textLeft) / s_advance)));
		s_inputScroll = std::min(s_inputScroll, s_cursor);
		if (s_cursor - s_inputScroll >= columns) {
			s_inputScroll = s_cursor - columns + 1;
		}
		std::string_view visible = std::string_view(s_input).substr(std::min(s_inputScroll, s_input.size()), columns);
		AddText(visible, textLeft, top, TEXT_COLOR, right);

		if (std::fmod(glfwGetTime() - s_caretTime, 1.0) < 0.5) {
			float caretX = std::round(textLeft + static_cast<float>(s_cursor - s_inputScroll) * s_advance);
			AddRect(caretX, top + 1.0f, caretX + 2.0f, top + s_lineHeight - 1.0f, TEXT_COLOR);
		}
	}

	static void BuildSmall(float width, float height, float padding) {
		float barTop = height - s_lineHeight - 2.0f * padding;
		double now = glfwGetTime();
		float top = barTop - s_lineHeight - padding * 0.5f;
		int shown = 0;
		for (auto it = s_log.rbegin(); it != s_log.rend() && shown < MAX_RECENT_LINES && top >= 0.0f; ++it, ++shown) {
			double age = now - it->time;
			if (age > RECENT_SECONDS) {
				break;
			}
			float alpha = static_cast<float>(std::clamp((RECENT_SECONDS - age) / RECENT_FADE_SECONDS, 0.0, 1.0));
			glm::vec4 color = it->echo ? ECHO_COLOR : TEXT_COLOR;
			color.a *= alpha;
			AddText(it->text, padding + 1.0f, top + 1.0f, glm::vec4(0.0f, 0.0f, 0.0f, 0.8f * alpha), width - padding);
			AddText(it->text, padding, top, color, width - padding);
			top -= s_lineHeight;
		}
		AddRect(0.0f, barTop, width, height, SMALL_BACKGROUND);
		AddInputLine(padding, barTop + padding, width - padding);
	}

	static void BuildLarge(float width, float height, float padding) {
		float panelHeight = std::floor(height * LARGE_PANEL_FRACTION);
		float inputTop = panelHeight - padding - s_lineHeight;
		float logTop = padding;
		float logBottom = inputTop - 2.0f * padding;
		float right = width - 2.0f * padding;

		AddRect(0.0f, 0.0f, width, panelHeight, LARGE_BACKGROUND);
		AddRect(0.0f, inputTop - padding, width, inputTop - padding + 1.0f, DIM_COLOR);
		AddInputLine(padding, inputTop, right);

		size_t columns = static_cast<size_t>(std::max(1.0f, std::floor((right - padding) / s_advance)));
		float bottom = logBottom;
		int drawn = 0;
		for (auto it = s_log.rbegin() + std::min<size_t>(static_cast<size_t>(s_scroll), s_log.size()); it != s_log.rend(); ++it) {
			std::vector<std::string_view> chunks = Wrap(it->text, columns);
			bool fits = true;
			for (auto chunk = chunks.rbegin(); chunk != chunks.rend(); ++chunk) {
				if (bottom - s_lineHeight < logTop) {
					fits = false;
					break;
				}
				bottom -= s_lineHeight;
				AddText(*chunk, padding, bottom, it->echo ? ECHO_COLOR : TEXT_COLOR, right);
			}
			if (!fits) {
				break;
			}
			++drawn;
		}

		if (drawn < static_cast<int>(s_log.size())) {
			float track = logBottom - logTop;
			float total = static_cast<float>(s_log.size());
			float thumbBottom = logBottom - track * static_cast<float>(s_scroll) / total;
			float thumbHeight = std::max(4.0f, track * static_cast<float>(std::max(drawn, 1)) / total);
			AddRect(width - padding - 3.0f, std::max(logTop, thumbBottom - thumbHeight), width - padding, thumbBottom, DIM_COLOR);
		}
	}

	void Render() {
		if (s_mode == Mode::CLOSED || !s_shader) {
			return;
		}
		glm::ivec2 size = GetFramebufferSize();
		if (size.x <= 0 || size.y <= 0) {
			return;
		}

		s_vertices.clear();
		s_indices.clear();
		float width = static_cast<float>(size.x);
		float height = static_cast<float>(size.y);
		float padding = std::round(s_lineHeight * 0.4f);
		if (s_mode == Mode::SMALL) {
			BuildSmall(width, height, padding);
		} else {
			BuildLarge(width, height, padding);
		}

		BindScreen(false, false, false, BlendMode::ALPHA);
		s_shader->Use();
		s_shader->SetUniform("screenSize", glm::vec2(width, height));
		s_atlas->Bind(0);
		s_quads->Bind();
		s_quads->UploadData(static_cast<DWORD>(s_vertices.size() * sizeof(Vertex)), s_vertices.data());
		s_quads->UploadIndices(static_cast<DWORD>(s_indices.size()), s_indices.data());
		s_quads->Draw();
		ApplyBlendMode(BlendMode::NONE);
	}

	bool QuitRequested() {
		return s_quitRequested;
	}

	void Stop() {
		s_registry.clear();
		s_quads.reset();
		s_shader.reset();
		s_atlas.reset();
		s_mode = Mode::CLOSED;
		s_input.clear();
		s_cursor = 0;
		s_inputScroll = 0;
		s_history.clear();
		s_historyIndex = -1;
		s_draft.clear();
		s_log.clear();
		s_scroll = 0;
		s_quitRequested = false;
	}
}
