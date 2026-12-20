////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////////
#pragma once

namespace Neshny {

#if defined(NESHNY_GL)
#elif defined(NESHNY_WEBGPU)

// TODO: move all appropriate code out of .h into here

////////////////////////////////////////////////////////////////////////////////
bool TextureSkybox::Init(std::string_view path, Params params, std::string& err) {
	std::vector<std::string> names = { "right", "left", "top", "bottom", "front", "back" };
	for (int i = 0; i < 6; i++) {

		std::string fullname = ReplaceAll(path, "*", names[i]);

		SDL_Surface* surface = IMG_Load(fullname.data());
		if (!surface) {
			err = std::format("Could not load image {}", path);
			return false;
		}

		if (surface->format->format != g_CorrectSDLFormat) {
			SDL_Surface* converted_surface = SDL_ConvertSurfaceFormat(surface, g_CorrectSDLFormat, 0);
			SDL_FreeSurface(surface);
			surface = converted_surface;
		}

		if (i == 0) {
			m_Texture.InitCubeMap(surface->w, surface->h);
		}
		auto sync_token = Core::Singleton().SyncWithMainThread();
		m_Texture.CopyDataLayer(i, (unsigned char*)surface->pixels, surface->format->BytesPerPixel, surface->pitch, false);
	}
	return true;
};

////////////////////////////////////////////////////////////////////////////////
void TextureSkybox::Render(WebGPURTT& rtt, const Matrix4& inverse_view_perspective) {
    WebGPUPipeline::RenderParams render_params;
    render_params.p_DepthWriteEnabled = false;
    render_params.p_DepthCompare = WGPUCompareFunction_Always;
    Neshny::EntityPipeline::RenderBuffer(SrcStr(), "SkyBox", Core::GetBuffer("Square"), render_params)
        .SetUniform(inverse_view_perspective.ToGPU())
        .AddTexture("SkyBox", &m_Texture)
        .AddSampler("Sampler", Core::GetSampler(WGPUAddressMode_Repeat))
        .Render(&rtt);
}

////////////////////////////////////////////////////////////////////////////////
bool TextureTileset::Init(std::string_view path, Params params, std::string& err) {
	m_Params = params;

	SDL_Surface* surface = IMG_Load(path.data());
	if (!surface) {
		err = std::format("Could not load image {}", path);
		return false;
	}

	if (surface->format->format != g_CorrectSDLFormat) {
		SDL_Surface* converted_surface = SDL_ConvertSurfaceFormat(surface, g_CorrectSDLFormat, 0);
		SDL_FreeSurface(surface);
		surface = converted_surface;
	}

	m_FullWidth = surface->w;
	m_FullHeight = surface->h;
	int depth = surface->format->BytesPerPixel;
	int num_wid = m_FullWidth / m_Params.p_TileWidth;
	int num_hei = m_FullHeight / m_Params.p_TileHeight;
	m_TileCount = num_wid * num_hei;

	m_Texture.Init2DArray(m_Params.p_TileWidth, m_Params.p_TileHeight, m_TileCount);
	std::vector<unsigned char> normal_data;
	if (params.p_GenerateNormalTexture) {
		m_NormalTexture = WebGPUTexture();
		m_NormalTexture->Init2DArray(m_Params.p_TileWidth, m_Params.p_TileHeight, m_TileCount);
		normal_data.resize(m_Params.p_TileWidth * m_Params.p_TileHeight * 4);
	}
	auto sync_token = Core::Singleton().SyncWithMainThread();
	for (int i = 0; i < m_TileCount; i++) {
		int x = (i % num_wid) * m_Params.p_TileWidth;
		int y = (i / num_hei) * m_Params.p_TileHeight;
		unsigned char* data = (unsigned char*)surface->pixels;
		m_Texture.CopyDataLayer(i, data + ((y * m_FullWidth + x) * depth), depth, surface->pitch, params.p_Mipmaps);

		if (params.p_GenerateNormalTexture) {
			for (int tx = 0; tx < m_Params.p_TileWidth; tx++) {
				for (int ty = 0; ty < m_Params.p_TileHeight; ty++) {

					int ind = 0;
					float intensities[9];
					for (int dy = -1; dy <= 1; dy++) {
						for (int dx = -1; dx <= 1; dx++) {
							int final_x = (tx + m_Params.p_TileWidth + dx) % m_Params.p_TileWidth;
							int final_y = (ty + m_Params.p_TileHeight + dy) % m_Params.p_TileHeight;
							unsigned char* pixel = data + (((y + final_y) * m_FullWidth + x + final_x) * depth);
							float intensity = pixel[0] * 0.299 + pixel[1] * 0.587 + pixel[2] * 0.114;
							intensities[ind++] = intensity;
						}
					}

					float dx = intensities[0] - intensities[2] + 2.0 * intensities[3] - 2.0 * intensities[5] + intensities[6] - intensities[8];
					float dy = -intensities[0] - 2.0 * intensities[1] - intensities[2] + intensities[6] + 2.0 * intensities[7] + intensities[8];
					fVec3 normal(-dx, dy, 64);
					normal.Normalize();

					unsigned char* output_pix = normal_data.data() + (ty * m_Params.p_TileWidth + tx) * 4;
					output_pix[0] = (unsigned char)std::max(0.0, std::min(255.0, normal.z * 255.0));
					output_pix[1] = (unsigned char)std::max(0.0, std::min(255.0, (normal.y + 0.5) * 255));
					output_pix[2] = (unsigned char)std::max(0.0, std::min(255.0, (normal.x + 0.5) * 255));
					output_pix[3] = 255;
				}
			}
			m_NormalTexture->CopyDataLayer(i, normal_data.data(), 4, m_Params.p_TileWidth * 4, params.p_Mipmaps);
		}
	}
	return true;
};

#endif

////////////////////////////////////////////////////////////////////////////////
bool ObjModelFile::FileInit(std::string_view path, unsigned char* data, int length, std::string& err) {
	DebugTiming debug_timing("ObjModelFile::Init");

	std::string_view directory = path;
	{
		auto last_forward = path.find_last_of('/');
		auto last_back = path.find_last_of('\\');
		if ((last_forward != std::string_view::npos) && (last_back != std::string_view::npos)) {
			directory = path.substr(0, std::max(last_forward, last_back) + 1);
		} else if (last_forward != std::string_view::npos) {
			directory = path.substr(0, last_forward + 1);
		} else if (last_back != std::string_view::npos) {
			directory = path.substr(0, last_back + 1);
		}
	}

	struct VertexInfo {
		int	p_PositionIndex = -1;
		int	p_TextureIndex = -1;
		int	p_NormalIndex = -1;

		inline bool operator<(const VertexInfo& other) const {
			if (p_PositionIndex == other.p_PositionIndex) {
				if (p_TextureIndex == other.p_TextureIndex) {
					return p_NormalIndex < other.p_NormalIndex;
				}
				return p_TextureIndex < other.p_TextureIndex;
			}
			return p_PositionIndex < other.p_PositionIndex;
		}
	};

	struct Triangle {
		VertexInfo p_Vertices[3];
		int p_MaterialIndex = -1;
	};

	struct Face {
		std::vector<VertexInfo> p_Vertices;
		int p_MaterialIndex = -1;
	};

	std::vector<Triangle> triangles;
	std::vector<Face> faces; // todo: not used yet

	fVec4 vertex_min;
	fVec4 vertex_max;
	std::vector<fVec4> vertex_positions;
	std::vector<fVec4> vertex_textures;
	std::vector<fVec3> vertex_normals;

	struct Material {
		std::string	p_Name;
		std::string	p_TexturePath;
		fVec3		p_Diffuse = fVec3(1.0, 1.0, 1.0);
	};
	std::vector<Material> materials;
	std::map<VertexInfo, int> vertex_info_set;
	if (path.ends_with(".obj")) {

		auto read_float = [] (std::string_view str) -> float {
			float result = 0;
			if (str.empty()) {
				return result;
			}
#ifdef __EMSCRIPTEN__
			return std::stof(std::string(str));
#else
			std::from_chars(str.data(), str.data() + str.size(), result);
#endif
			return result;
		};
		auto read_double = [] (std::string_view str) -> double {
			double result = 0;
			if (str.empty()) {
				return result;
			}
#ifdef __EMSCRIPTEN__
			return std::stod(std::string(str));
#else
			std::from_chars(str.data(), str.data() + str.size(), result);
#endif
			return result;
		};

		auto read_vertex_int = [] (std::string_view str) -> int {
			int result = -1;
			if (str.empty()) {
				return result;
			}
#ifdef __EMSCRIPTEN__
			return std::stoi(std::string(str)) - 1;
#else
			std::from_chars(str.data(), str.data() + str.size(), result);
			return result - 1;
#endif
		};
		auto is_whitespace = [] (char c) { return (c == ' ') || (c == '\t') || (c == '\r') || (c == '\n'); };
		auto get_trimmed = [&is_whitespace] (std::string_view input) -> std::string_view {
			while (!input.empty() && is_whitespace(input.front())) {
				input.remove_prefix(1);
			}
			while (!input.empty() && is_whitespace(input.back())) {
				input.remove_suffix(1);
			}
			return input;
		};
		auto get_vertex = [&read_vertex_int] (std::string_view str) -> VertexInfo {
			int first_slash = -1;
			int second_slash = -1;
			for (int i = 0; i < str.length(); i++) {
				bool is_slash = str.data()[i] == '/';
				if (is_slash && (first_slash >= 0)) {
					second_slash = i;
				} else if (is_slash) {
					first_slash = i;
				}
			}
			if (first_slash < 0) {
				return VertexInfo(read_vertex_int(str), -1, -1);
			} else if (second_slash < 0) {
				return VertexInfo(read_vertex_int(str.substr(0, first_slash)), read_vertex_int(str.substr(first_slash + 1)), -1);
			}
			return VertexInfo(read_vertex_int(str.substr(0, first_slash)), read_vertex_int(str.substr(first_slash + 1, second_slash - first_slash - 1)), read_vertex_int(str.substr(second_slash + 1)));
		};

		auto read_file = [&is_whitespace] (unsigned char* file_data, int file_length, std::function<void(const std::vector<std::string_view>& line_tokens, std::string_view full_line)> callback) {
			int start_token = 0;
			int start_line_token = 0;
			bool comment = false;
			std::vector<std::string_view> line_tokens;
			for (int i = 0; i < file_length; i++) {
				unsigned char c = file_data[i];
				if (c == '#') {
					comment = true;
				} else if (is_whitespace(c)) {
					int token_len = i - start_token;
					if (token_len && (!comment)) {
						line_tokens.push_back(std::string_view((char*)(file_data + start_token), token_len));
					}
					start_token = i + 1;
					if (c == '\n') {
						if (!line_tokens.empty()) { // flush line
							callback(line_tokens, std::string_view((char*)(file_data + start_line_token), i - start_line_token));
						}
						start_line_token = start_token;
						comment = false;
						line_tokens.clear();
					}
				}
			}
		};

		int material_index = -1;
		read_file(data, length, [&] (const std::vector<std::string_view>& line_tokens, std::string_view full_line) {
			auto tokens = line_tokens.size();
			if ((line_tokens[0] == "v") && (tokens >= 4)) {
				fVec4 pos(read_double(line_tokens[1]) * m_Scale.x, read_double(line_tokens[2]) * m_Scale.y, read_double(line_tokens[3]) * m_Scale.z, 1.0);
				if (tokens >= 5) {
					pos.w = read_float(line_tokens[4]);
				}
				if (vertex_positions.empty()) {
					vertex_min = pos;
					vertex_max = pos;
				} else {
					vertex_min = fVec4::Min(vertex_min, pos);
					vertex_max = fVec4::Max(vertex_max, pos);
				}
				vertex_positions.push_back(pos);
			} else if ((line_tokens[0] == "vn") && (tokens >= 4)) {
				vertex_normals.push_back(fVec3(read_float(line_tokens[1]), read_float(line_tokens[2]), read_float(line_tokens[3])));
			} else if ((line_tokens[0] == "vt") && (tokens >= 3)) {
				fVec4 uv(read_float(line_tokens[1]), read_float(line_tokens[2]), 0.0, -1);
				if (tokens >= 4) {
					uv.z = read_float(line_tokens[3]);
				}
				vertex_textures.push_back(uv);
			} else if ((line_tokens[0] == "f") && (tokens >= 4)) {

				std::vector<VertexInfo> face_vertices;
				face_vertices.reserve(line_tokens.size() - 1);
				for (std::size_t i = 1; i < line_tokens.size(); i++) {
					VertexInfo v = get_vertex(line_tokens[i]);
					vertex_info_set.insert_or_assign(v, -1);
					face_vertices.push_back(v);
				}
				if (face_vertices.size() == 4) {
					triangles.push_back({ face_vertices[0], face_vertices[1], face_vertices[2], material_index });
					triangles.push_back({ face_vertices[2], face_vertices[3], face_vertices[0], material_index });
				} else {
					int num_tri = face_vertices.size() - 2;
					for (int ind = 0; ind < num_tri; ind++) {
						triangles.push_back({ face_vertices[ind], face_vertices[ind + 1], face_vertices[ind + 2], material_index });
					}
				}
			} else if ((line_tokens[0] == "mtllib") && (tokens >= 2)) {
				std::ifstream file(std::format("{}{}", directory, get_trimmed(full_line.substr(7))), std::ios::in | std::ios::binary);
				if (file.is_open()) {
					std::ostringstream data_stream;
					data_stream << file.rdbuf();
					std::string sub_file_data = data_stream.str();

					read_file((unsigned char*)sub_file_data.data(), sub_file_data.length(), [&] (const std::vector<std::string_view>& sub_line_tokens, std::string_view sub_full_line) {
						if ((sub_line_tokens[0] == "newmtl") && (sub_line_tokens.size() >= 2)) {
							Material mat;
							mat.p_Name = std::string(get_trimmed(sub_full_line.substr(7)));
							materials.push_back(std::move(mat));
						} else if ((sub_line_tokens[0] == "Kd") && (sub_line_tokens.size() >= 4) && (!materials.empty())) {
							materials.back().p_Diffuse = fVec3(read_float(sub_line_tokens[1]), read_float(sub_line_tokens[2]), read_float(sub_line_tokens[3]));
						} else if ((sub_line_tokens[0] == "map_Kd") && (sub_line_tokens.size() >= 2) && (!materials.empty())) {
							materials.back().p_TexturePath = std::format("{}{}", directory, get_trimmed(sub_full_line.substr(7)));
						}
					});
				}
			} else if ((line_tokens[0] == "usemtl") && (tokens >= 2)) {
				std::string_view material_name = get_trimmed(full_line.substr(7));
				for (int i = 0; i < materials.size(); i++) {
					if (materials[i].p_Name == material_name) {
						material_index = i;
						break;
					}
				}
			}
		});
	} else {
		err = "Not supported yet";
		return false;
	}

#ifdef SDL_h_
	if (!materials.empty()) {
		std::vector<SDL_Surface*> surfaces(materials.size(), nullptr);

		int tex_width = 0;
		int tex_height = 0;
		auto init_surfaces = [&] () -> bool {
			for (size_t layer = 0; layer < materials.size(); layer++) {
				const auto& mat = materials[layer];
				if (mat.p_TexturePath.empty()) {
					continue; // no map_Kd, generate a fake texture below
				}
				SDL_Surface* surface = IMG_Load(mat.p_TexturePath.data());
				if (!surface) {
					err = std::format("Could not load image at {}", mat.p_TexturePath);
					return false;
				}
				if (surface->format->format != g_CorrectSDLFormat) {
					SDL_Surface* converted_surface = SDL_ConvertSurfaceFormat(surface, g_CorrectSDLFormat, 0);
					SDL_FreeSurface(surface);
					surface = converted_surface;
				}
				if (!surface) {
					err = std::format("Could not convert image at {}", mat.p_TexturePath);
					return false;
				}
				if (tex_width == 0) {
					tex_width = surface->w;
					tex_height = surface->h;
				} else if ((surface->w != tex_width) || (surface->h != tex_height)) {
					err = "Textures are not all the same resolution";
					SDL_FreeSurface(surface);
					return false;
				}
				surfaces[layer] = surface;
			}

			if (tex_width == 0) {
				tex_width = 1;
				tex_height = 1;
			}

			auto to_byte = [] (float value) -> Uint8 {
				return (Uint8)std::clamp(value * 255.0f, 0.0f, 255.0f);
			};
			for (size_t layer = 0; layer < materials.size(); layer++) {
				if (surfaces[layer]) {
					continue;
				}
				const auto& mat = materials[layer];
				SDL_Surface* surface = SDL_CreateRGBSurfaceWithFormat(0, tex_width, tex_height, 32, g_CorrectSDLFormat);
				if (!surface) {
					err = "Could not create fake texture";
					return false;
				}
				Uint32 color = SDL_MapRGB(surface->format, to_byte(mat.p_Diffuse.x), to_byte(mat.p_Diffuse.y), to_byte(mat.p_Diffuse.z));
				SDL_FillRect(surface, nullptr, color);
				surfaces[layer] = surface;
			}
			return true;
		};
		bool valid = init_surfaces();


#if defined(NESHNY_GL)
		// todo
#elif defined(NESHNY_WEBGPU)
		if (valid) {
			m_Texture = std::make_unique<WebGPUTexture>();
			m_Texture->Init2DArray(tex_width, tex_height, (int)materials.size());
			m_GPUSize = tex_width * tex_height * materials.size() * 4;
			for (size_t layer = 0; layer < materials.size(); layer++) {
				SDL_Surface* surface = surfaces[layer];
				auto sync_token = Core::Singleton().SyncWithMainThread();
				m_Texture->CopyDataLayer((int)layer, (unsigned char*)surface->pixels, surface->format->BytesPerPixel, surface->pitch);
			}
		}
#endif
		for (SDL_Surface*& surface : surfaces) {
			if (surface) {
				SDL_FreeSurface(surface);
				surface = nullptr;
			}
		}
	}
#endif

	for (const auto& triangle : triangles) {
		for (int i = 0; i < 3; i++) {
			int tex_ind = triangle.p_Vertices[i].p_TextureIndex;
			if (tex_ind >= 0) {
				int existing = vertex_textures[tex_ind].w;
				if ((existing >= 0) && (existing != triangle.p_MaterialIndex)) {
					err = "UV points reused across different materials";
					return false;
				}
				vertex_textures[tex_ind].w = triangle.p_MaterialIndex;
			}
		}
	}

	fVec4 vertex_offset = (vertex_min + vertex_max) * 0.5f;
	vertex_offset.w = 0.0;
	for (fVec4& pos : vertex_positions) {
		pos -= vertex_offset;
	}

	m_Vertices.clear();
	int v_index = 0;
	for (auto& vertex_info : vertex_info_set) {
		vertex_info.second = v_index++;
		int pos_ind = vertex_info.first.p_PositionIndex;
		int tex_ind = vertex_info.first.p_TextureIndex;
		int norm_ind = vertex_info.first.p_NormalIndex;
		m_Vertices.push_back({
			pos_ind < 0 ? fVec4(0.0, 0.0, 0.0, 0.0) : vertex_positions[pos_ind],
			tex_ind < 0 ? fVec4(0.0, 0.0, 0.0, 0.0) : vertex_textures[tex_ind],
			norm_ind < 0 ? fVec3(1.0, 0.0, 0.0) : vertex_normals[norm_ind]
		});
	}

#if defined(NESHNY_GL)
	// todo
#elif defined(NESHNY_WEBGPU)
	m_RenderBuffer = std::make_unique<WebGPURenderBuffer>();

	m_Indices.clear();
	m_Indices.reserve(triangles.size() * 3);
	for (const auto& triangle : triangles) {
		for (int i = 0; i < 3; i++) {
			int index = vertex_info_set.find(triangle.p_Vertices[i])->second;
			m_Indices.push_back(index);
		}
	}
	int buff_size = (int)m_Vertices.size() * sizeof(Vertex);
	auto sync_token = Core::Singleton().SyncWithMainThread();
	m_RenderBuffer->Init({ WGPUVertexFormat_Float32x4, WGPUVertexFormat_Float32x4, WGPUVertexFormat_Float32x3 }, WGPUPrimitiveTopology_TriangleList, (unsigned char*)m_Vertices.data(), buff_size, m_Indices);
	m_GPUSize += buff_size;

#endif

	return true;
};

} // namespace Neshny
