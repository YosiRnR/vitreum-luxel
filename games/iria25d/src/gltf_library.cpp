#include "gltf_library.h"
#include "image_loading.h"
#include <algorithm>
#include <cstddef>
#include <exception>
#include <array>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>

namespace
{
	std::optional<std::vector<std::byte>> read_binary_file(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file) { return std::nullopt; }
		const std::vector<char> chars((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
		std::vector<std::byte> bytes(chars.size());
		std::copy(chars.begin(), chars.end(), reinterpret_cast<char*>(bytes.data()));
		return bytes;
	}

	// Las URI de glTF son UTF-8 (ya sin %XX): en Windows, la ruta se construye
	// desde u8string para que "árbol.png" no se lea con la página de códigos.
	std::filesystem::path utf8_path(std::string_view text)
	{
		return std::filesystem::path(std::u8string(text.begin(), text.end()));
	}

	luxel::SamplerFilter to_luxel(luxel::gltf::Filter filter)
	{
		return filter == luxel::gltf::Filter::Nearest ? luxel::SamplerFilter::Nearest : luxel::SamplerFilter::Linear;
	}

	// luxel no tiene MirroredRepeat: se repite normal (la textura sale sin
	// espejar en las repeticiones impares). Se avisa al cargar.
	luxel::SamplerAddressMode to_luxel(luxel::gltf::Wrap wrap)
	{
		return wrap == luxel::gltf::Wrap::ClampToEdge ? luxel::SamplerAddressMode::ClampToEdge : luxel::SamplerAddressMode::Repeat;
	}
}

GltfLibrary::GltfLibrary(luxel::Device& device, luxel::Renderer3D& renderer)
	: m_device(device)
	, m_renderer(renderer)
{
}

const GltfModel* GltfLibrary::load(const std::string& relative_path)
{
	if (const auto it = m_models.find(relative_path); it != m_models.end()) {
		return it->second.get();
	}
	m_models[relative_path] = nullptr;   // si algo falla, no se vuelve a intentar

	const std::filesystem::path path = utf8_path(std::string(LUXEL_TEST_ASSETS_DIR) + "/" + relative_path);
	const std::optional<std::vector<std::byte>> file = read_binary_file(path);
	if (!file) {
		std::cout << std::format("glTF: no se pudo leer {}\n", relative_path);
		return nullptr;
	}

	// El núcleo pide los .bin a la aplicación: relativos a la carpeta del .gltf.
	const std::filesystem::path folder = path.parent_path();
	const luxel::gltf::LoadExternal load_external = [&](std::string_view uri) {
		return read_binary_file(folder / utf8_path(uri));
	};

	luxel::gltf::Model gltf;
	try {
		gltf = luxel::gltf::load_gltf(*file, load_external);
	}
	catch (const std::exception& e) {
		std::cout << std::format("glTF: {}: {}\n", relative_path, e.what());
		return nullptr;
	}
	for (const std::string& warning : gltf.warnings) {
		std::cout << std::format("glTF: {}: aviso: {}\n", relative_path, warning);
	}

	auto model = std::make_unique<GltfModel>();
	model->name = relative_path;

	try
	{
		// --- Samplers: uno de luxel por cada uno del fichero (+ el de por defecto) ---
		// Lo que el fichero no dice (filtros sin poner, texturas sin sampler):
		// lineal, trilineal y con anisotropía, que es lo que mejor se ve.
		std::vector<luxel::Ref<luxel::Sampler>> samplers;
		for (const luxel::gltf::Sampler& s : gltf.samplers)
		{
			if (s.wrap_s == luxel::gltf::Wrap::MirroredRepeat || s.wrap_t == luxel::gltf::Wrap::MirroredRepeat) {
				std::cout << std::format("glTF: {}: MirroredRepeat se dibuja como Repeat\n", relative_path);
			}
			const bool mipmaps = s.mip_filter != luxel::gltf::MipFilter::None;
			samplers.push_back(m_device.create_sampler({
				.mag_filter     = to_luxel(s.mag_filter.value_or(luxel::gltf::Filter::Linear)),
				.min_filter     = to_luxel(s.min_filter.value_or(luxel::gltf::Filter::Linear)),
				.mip_filter     = s.mip_filter == luxel::gltf::MipFilter::Nearest ? luxel::SamplerFilter::Nearest : luxel::SamplerFilter::Linear,
				.max_anisotropy = mipmaps ? 8.0f : 1.0f,
				.address_mode_u = to_luxel(s.wrap_s),
				.address_mode_v = to_luxel(s.wrap_t)
			}));
		}
		const luxel::Ref<luxel::Sampler> default_sampler = m_device.create_sampler({
			.mag_filter     = luxel::SamplerFilter::Linear,
			.min_filter     = luxel::SamplerFilter::Linear,
			.mip_filter     = luxel::SamplerFilter::Linear,
			.max_anisotropy = 8.0f
		});

		// --- Texturas: solo las que usa algún material, cada una una vez ---
		// Una textura de glTF es imagen + sampler; con minFilter sin mipmaps
		// (NEAREST o LINEAR) la imagen se sube con un solo nivel.
		std::vector<std::optional<luxel::Ref<luxel::Texture>>> textures(gltf.textures.size());
		auto texture_for = [&](uint32_t index) -> luxel::Texture* {
			std::optional<luxel::Ref<luxel::Texture>>& slot = textures[index];
			if (!slot)
			{
				slot.emplace();
				const luxel::gltf::Texture& texture = gltf.textures[index];
				if (texture.image)
				{
					const luxel::gltf::Image& image = gltf.images[*texture.image];
					const bool mipmaps = !texture.sampler || gltf.samplers[*texture.sampler].mip_filter != luxel::gltf::MipFilter::None;
					const uint32_t levels = mipmaps ? luxel::k_full_mip_chain : 1;
					const std::string name = std::format("{} (imagen {})", relative_path, *texture.image);
					if (image.uri.empty()) {
						*slot = load_texture_from_memory(m_device, image.data, name, levels);
					}
					else if (const std::optional<std::vector<std::byte>> bytes = read_binary_file(folder / utf8_path(image.uri))) {
						*slot = load_texture_from_memory(m_device, *bytes, image.uri, levels);
					}
					else {
						std::cout << std::format("glTF: {}: no se pudo leer la imagen {}\n", relative_path, image.uri);
					}
					if (*slot) { m_textures.push_back(*slot); }
				}
			}
			return slot->get();   // nullptr si no hay imagen o no se pudo leer: sin textura
		};

		// --- Materiales: Lit, lo que encaja con MaterialDescriptor ---
		std::vector<luxel::MaterialHandle> materials;
		for (const luxel::gltf::Material& m : gltf.materials)
		{
			luxel::Texture* texture = m.base_texture ? texture_for(*m.base_texture) : nullptr;
			luxel::Sampler* sampler = default_sampler.get();
			if (m.base_texture && gltf.textures[*m.base_texture].sampler) {
				sampler = samplers[*gltf.textures[*m.base_texture].sampler].get();
			}
			const std::array<float, 4> color = luxel::gltf::srgb_base_color(m);
			materials.push_back(m_renderer.create_material({
				.type         = luxel::MaterialType::Lit,
				.base_color   = { color[0], color[1], color[2], color[3] },
				.base_texture = texture,
				.sampler      = sampler,
				// MASK: recorte. BLEND se dibuja opaco (ya avisado); Renderer3D
				// solo admite cortes de 0 a 1.
				.alpha_cutoff = m.alpha_mode == luxel::gltf::AlphaMode::Mask ? std::clamp(m.alpha_cutoff, 0.0f, 1.0f) : 0.0f,
				.two_sided    = m.double_sided
			}));
		}
		m_samplers.push_back(default_sampler);
		m_samplers.insert(m_samplers.end(), samplers.begin(), samplers.end());

		// --- Mallas: una luxel::Mesh por primitiva ---
		// Sin material, el de por defecto de glTF (blanco, con luz), que es el
		// material 0 del renderer.
		for (const luxel::gltf::Mesh& mesh : gltf.meshes)
		{
			std::vector<GltfPart> parts;
			for (const luxel::gltf::Primitive& primitive : mesh.primitives)
			{
				parts.push_back({ luxel::Mesh(m_device, primitive.mesh),
				                  primitive.material ? materials[*primitive.material] : luxel::MaterialHandle{} });
				model->vertex_count += static_cast<uint32_t>(primitive.mesh.vertices.size());
				++model->primitive_count;
			}
			model->meshes.push_back(std::move(parts));
		}

		// --- Escena aplanada y su caja ---
		model->instances = luxel::gltf::instances(gltf);
		bool first = true;
		for (const luxel::gltf::Instance& instance : model->instances)
		{
			for (const luxel::gltf::Primitive& primitive : gltf.meshes[instance.mesh].primitives)
			{
				for (const luxel::Vertex3D& v : primitive.mesh.vertices)
				{
					const luxel::math::Vector3f p = instance.world * luxel::math::Vector3f(v.position[0], v.position[1], v.position[2]);
					if (first) { model->min = p; model->max = p; first = false; }
					model->min = { (std::min)(model->min.x, p.x), (std::min)(model->min.y, p.y), (std::min)(model->min.z, p.z) };
					model->max = { (std::max)(model->max.x, p.x), (std::max)(model->max.y, p.y), (std::max)(model->max.z, p.z) };
				}
			}
		}
	}
	catch (const std::exception& e) {
		std::cout << std::format("glTF: {}: {}\n", relative_path, e.what());
		return nullptr;
	}

	std::cout << std::format("glTF: {}: {} mallas, {} primitivas, {} vertices, {} materiales, {} instancias\n", relative_path,
	                         model->meshes.size(), model->primitive_count, model->vertex_count, gltf.materials.size(),
	                         model->instances.size());
	GltfModel* result = model.get();
	m_models[relative_path] = std::move(model);
	return result;
}

void GltfLibrary::submit(luxel::Renderer3D& renderer, const GltfModel& model, const luxel::math::Matrix4x4& transform)
{
	for (const luxel::gltf::Instance& instance : model.instances)
	{
		const luxel::math::Matrix4x4 world = transform * instance.world;
		for (const GltfPart& part : model.meshes[instance.mesh]) {
			renderer.submit(part.mesh, world, part.material);
		}
	}
}

luxel::math::Matrix4x4 GltfLibrary::fit(const GltfModel& model, float size)
{
	using luxel::math::Matrix4x4;
	const luxel::math::Vector3f extent = { model.max.x - model.min.x, model.max.y - model.min.y, model.max.z - model.min.z };
	const float longest = (std::max)({ extent.x, extent.y, extent.z });
	const float scale = longest > 0.0f ? size / longest : 1.0f;
	// Primero se lleva el punto de apoyo (centro en X/Z, y mínima) al origen y
	// luego se escala: así la escala no lo desplaza.
	return Matrix4x4::scale({ scale, scale, scale })
	     * Matrix4x4::translate({ -0.5f * (model.min.x + model.max.x), -model.min.y, -0.5f * (model.min.z + model.max.z) });
}
